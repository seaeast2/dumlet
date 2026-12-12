"""Interleaved Release measurements with untimed metadata and checksum checks."""
import argparse
import math
import re
import subprocess
import time
from pathlib import Path
from statistics import median

from compare import ROOT, digest, mode_flags, save


def workloads():
    yield "startup", "int main() { return 0; }", "", []
    for name, helpers, body, checksum in [
        ("integer", "", """
            for (int i = 0; i < n; i++) {
                int bit = i & 1;
                if (bit == 0) s += i & 255;
                else s += i & 31;
            }""", sum(i & (31 if i & 1 else 255) for i in range(32768))),
        ("float", "", """
            float x = 0.0f;
            for (int i = 0; i < n; i++) {
                int low = i & 7;
                x += (float)low * 0.25f;
            }
            s = (int)x;""", 28672),
        ("array", "", """
            int[] a = new int[16];
            for (int i = 0; i < 16; i++) a[i] = i;
            for (int j = 0; j < n; j++) s += a[j & 15];""", 245760),
        ("recursion", """
            int nest(int level) {
                if (level == 0) return 1;
                return nest(level - 1) + 1;
            }""", """
            for (int i = 0; i < n / 32; i++) s += nest(31);""", 32768),
        ("interface", """
            interface Value { int get(); }
            class Box implements Value {
                int value;
                Box(int x) { value = x; }
                int get() { return value; }
            }""", """
            Box box = new Box(17);
            Value v = box;
            for (int i = 0; i < n; i++) s += v.get();""", 557056),
        ("closure", """
            class Int { int v_; Int(int v) { v_ = v; } }""", """
            int visits = 0;
            ()->void tick = ()->void { visits++; };
            for (int i = 0; i < n; i++) tick();
            s = visits;""", 32768),
        ("arc", """
            class Obj { int value; Obj(int x) { value = x; } }
            int box(int x) { Obj obj = new Obj(x); return obj.value; }""", """
            for (int i = 0; i < n / 256; i++) s += box(i);""", 8128),
        ("large", "\n".join(f"int method{i}(int x) {{ return x * 7 + {i}; }}" for i in range(200)),
         "s = method199(n);", 229575),
    ]:
        # Obtain an opaque aligned address at runtime. The low two bits are
        # zero under both DVM allocators, independently of pointer width.
        flags = ["-r", "-I", "test/lib"] if name == "arc" else []
        source = ("import refcnt;\n" if flags else "") + f"""
        int vmalloc(int size, int vt);
        void printf(string fmt, int value);
        {helpers}
        int main() {{
            int lowBits = vmalloc(4, 0) & 3;
            int n = 32768 + lowBits;
            int s = 0;
            {body}
            printf("%d", s);
            return 0;
        }}
        """
        yield name, source, str(checksum), flags


def invoke(argv, expected=None):
    start = time.perf_counter()
    proc = subprocess.run(argv, cwd=ROOT, capture_output=True, timeout=120)
    elapsed = (time.perf_counter() - start) * 1000
    if proc.returncode or expected is not None and proc.stdout != expected.encode():
        raise RuntimeError(f"{subprocess.list2cmdline(argv)}: expected {expected}, "
                           f"got {proc.returncode} {proc.stdout!r} {proc.stderr!r}")
    return elapsed


def metadata(vm, dump):
    text = vm.read_text(encoding="utf-8")
    opcodes = re.findall(r"^[ \t]*([a-z][a-z0-9]*)(?=[ \t]|$)", text, re.M)
    info = dict(staticInstructions=len(opcodes), dynamicInstructions=None,
                codeBytes=vm.stat().st_size, frameBytes=None, spills=None, reloads=None, passMs=None)
    if dump:
        allocated = (dump / "allocated.txt").read_text(encoding="utf-8")
        total = re.search(r"^total (.+)$", allocated, re.M)
        if not total:
            raise ValueError(f"missing allocation statistics in {dump}")
        info.update({k: int(v) for k, v in re.findall(r"(\w+)=(\d+)", total[1])})
        # Preserve pass order and repeated invocations such as simplify.
        info["passMs"] = [[k, float(v)] for k, v in
                          (line.split() for line in (dump / "timings.txt").read_text().splitlines())]
    else:
        info["frameBytes"] = sum(map(int, re.findall(r"subi \$(\d+), %esp", text)))
    return info


def distribution(values, baseline):
    center = median(values)
    base = median(baseline)
    mad = median(abs(v - center) for v in values)
    variation = median(abs(v - base) for v in baseline)
    return dict(median=center, p95=sorted(values)[math.ceil(.95 * len(values))-1],
                mad=mad, deltaPct=(center / base - 1) * 100,
                review=center - base > max(base * .05, variation, mad))


def report_table(report):
    lines = [
        "# 백엔드 성능 측정",
        "",
        f"각 입력과 모드를 {report['warmup']}회 예열한 뒤 {report['samples']}회 측정했다. "
        "시간은 프로세스 시작부터 종료까지의 중앙값, p95, MAD 순이며 단위는 ms다. "
        "증감률은 같은 입력의 첫 모드 대비 중앙값 차이다. "
        "명령은 정적 개수, 프레임은 함수별 예약 바이트 합계다. "
        "기존 도구에서 측정할 수 없는 스필과 재적재는 빈칸으로 두었다.",
        "",
        "| 입력 | 모드 | 컴파일 | 증감 | VM 실행 | 증감 | 명령 | 파일 B | 프레임 B | 스필 | 재적재 |",
        "| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |",
    ]
    for name, modes in report["workloads"].items():
        for mode, result in modes.items():
            fields = [name, mode]
            for measurement in result["summary"].values():
                fields.append(" / ".join(f"{measurement[k]:.2f}" for k in ("median", "p95", "mad")))
                fields.append(f"{measurement['deltaPct']:+.1f}%")
            for key in ["staticInstructions", "codeBytes", "frameBytes", "spills", "reloads"]:
                fields.append(str(result[key]) if result[key] is not None else "")
            lines.append("| " + " | ".join(fields) + " |")
    return "\n".join(lines) + "\n"


def measure(folder, name, source, expected, flags, builds, warmup, samples):
    folder.mkdir(parents=True)
    path = folder / f"{name}.dum"
    path.write_text(source, encoding="utf-8")
    commands, results = {}, {}
    for mode, build in builds.items():
        base = folder / mode
        vm = base.with_suffix(".vm")
        opts = [] if mode == "legacy" else [f for f in mode_flags("dvm", mode) if f != "--verify-ir"]
        compile_args = [build / "dl.exe", *opts, *flags, path, "-o", base]
        execute = [build / "dvm.exe", *(["-r"] if flags else []), vm]
        commands[mode] = compile_args, execute
        dump = folder / (mode + "-ir") if mode != "legacy" else None
        invoke(compile_args + ([f"--dump-ir={dump}"] if dump else []))
        invoke(execute, expected)
        results[mode] = dict(**metadata(vm, dump), expected=expected,
                             compile=list(map(str, compile_args)), execute=list(map(str, execute)),
                             compileMs=[], executeMs=[])
    modes = list(builds)
    for i in range(warmup + samples):
        rotation = i % len(modes)
        for mode in modes[rotation:] + modes[:rotation]:
            compile_args, execute = commands[mode]
            vm = execute[-1]
            vm.unlink(missing_ok=True)
            elapsed = invoke(compile_args)
            if not vm.stat().st_size:
                raise ValueError(f"empty output: {vm}")
            runtime = invoke(execute, expected)
            if i >= warmup:
                results[mode]["compileMs"].append(elapsed)
                results[mode]["executeMs"].append(runtime)
        save(folder / "samples.json", results)
    for mode, result in results.items():
        result["summary"] = {key: distribution(result[key], results[modes[0]][key])
                             for key in ["compileMs", "executeMs"]}
        print(name, mode, *(round(x["median"], 3) for x in result["summary"].values()), flush=True)
    save(folder / "samples.json", results)
    return results


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--bin", type=Path, required=True)
    parser.add_argument("--legacy", type=Path)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--warmup", type=int, default=3)
    parser.add_argument("--samples", type=int, default=30)
    parser.add_argument("--modes", nargs="+", default=["0-stack", "0-linear", "1-linear", "2-linear"],
                        choices=[f"{n}-{a}" for n in ("0", "1", "2", "ssa") for a in ("stack", "linear")])
    parser.add_argument("--cases", nargs="+", choices=[w[0] for w in workloads()])
    args = parser.parse_args()
    if args.samples <= 0 or args.warmup < 0:
        parser.error("need samples > 0 and warmup >= 0")
    out = args.out.resolve()
    out.mkdir(parents=True)
    builds = {"legacy": args.legacy.resolve()} if args.legacy else {}
    builds.update({mode: args.bin.resolve() for mode in args.modes})
    report = dict(warmup=args.warmup, samples=args.samples, checksums={
        str(build): {p.name: digest(p) for p in build.iterdir() if p.suffix in (".exe", ".dll")}
        for build in set(builds.values())
    }, workloads={})
    for name, source, expected, flags in workloads():
        if args.cases and name not in args.cases:
            continue
        report["workloads"][name] = measure(out / name, name, source, expected, flags,
                                             builds, args.warmup, args.samples)
        save(out / "performance.json", report)
    (out / "performance.md").write_text(report_table(report), encoding="utf-8")


if __name__ == "__main__":
    main()
