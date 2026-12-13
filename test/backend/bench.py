"""Interleaved Release measurements with untimed metadata and checksum checks."""
import argparse
import json
import math
import re
import subprocess
import time
from pathlib import Path
from statistics import median

from compare import ROOT, digest, mode_flags, save

TARGETS = {"direct": "inline", "fields": "load-cse", "self_assign": "arc-opt",
           "local_object": "stack-objects", "fixed_loop": "unroll", "partial_loop": "unroll"}
USES_MEMORY = {"load-cse", "arc-opt", "stack-objects"}
LOOP_CALLS = 32768
LOOP_TRIPS = {"fixed_loop": 7, "partial_loop": 9}


def optimization_workloads():
    """Use independent reference checksums and leave no manual heap blocks."""
    arc = ["-r", "-I", "test/lib"]
    output = "void printf(string fmt, int value);\n"
    pair = "class Pair { int left; int right; }\n"
    yield "direct", output + """
        int twice(int n) { return n + n; }
        int main() {
            int s = 0;
            for (int i = 0; i < 32768; i++) s += twice(i & 255);
            printf("%d", s);
            return 0;
        }""", str(32768 * 255), []
    yield "fields", output + pair + """
        int readFields(Pair p) {
            int first = p.left;
            p.right = 42;
            int second = p.left;
            return first + second;
        }
        int main() {
            Pair p = new Pair();
            p.left = 13;
            int s = 0;
            for (int i = 0; i < 32768; i++) s += readFields(p);
            delete p;
            printf("%d", s);
            return 0;
        }""", str(32768 * 26), []
    yield "self_assign", "import refcnt;\n" + output + pair + """
        int assign(int n) {
            Pair p = new Pair();
            p = p;
            p = p;
            p = p;
            p = p;
            return n + refcnt(p);
        }
        int main() {
            int s = 0;
            for (int i = 0; i < 128; i++) s += assign(i);
            printf("%d", s);
            return 0;
        }""", str(sum(range(1, 129))), arc
    yield "local_object", "import refcnt;\n" + output + pair + """
        int pair(int n) {
            Pair p = new Pair();
            p.left = n + p.right;
            p.right = n * 3;
            return p.left + p.right;
        }
        int main() {
            printf("%d", pair(5) + pair(17));
            return 0;
        }""", str((5 + 17) * 4), arc
    yield loop_workload("fixed_loop")


def loop_workload(name):
    trips = LOOP_TRIPS[name]
    source = f"""void printf(string fmt, int value);

        int accumulate(int n) {{
            int s = n;
            for (int i = 0; i < {trips}; i++) s += i;
            return s;
        }}
        int main() {{
            int s = 0;
            for (int i = 0; i < {LOOP_CALLS}; i++) s += accumulate(i & 7);
            printf("%d", s);
            return 0;
        }}"""
    expected = LOOP_CALLS * sum(range(trips)) + (LOOP_CALLS // 8) * sum(range(8))
    return name, source, str(expected), []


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
            for (int j = 0; j < n; j++) s += a[j & 15];
            delete a;""", 245760),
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
            for (int i = 0; i < n; i++) s += v.get();
            delete box;""", 557056),
        ("closure", """
            class Int { int v_; Int(int v) { v_ = v; } }""", """
            Int visits = new Int(0);
            ()->void tick = ()->void { visits.v_++; };
            for (int i = 0; i < n; i++) tick();
            s = visits.v_;
            delete tick;
            delete visits;""", 32768),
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
        void vmfree(int address);
        void printf(string fmt, int value);
        {helpers}
        int main() {{
            int address = vmalloc(4, 0);
            int lowBits = address & 3;
            {"vmfree(address);" if not flags else ""}
            int n = 32768 + lowBits;
            int s = 0;
            {body}
            printf("%d", s);
            return 0;
        }}
        """
        yield name, source, str(checksum), flags
    yield from optimization_workloads()
    yield loop_workload("partial_loop")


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
        info["maxFrameBytes"] = max(map(int, re.findall(r"^function .*?\bframeBytes=(\d+)",
                                                       allocated, re.M)), default=0)
        info["objectBytes"] = max(map(int, re.findall(r"\bobjectBytes=(\d+)", allocated)), default=0)
        info["machineInstructions"] = len(re.findall(
            r"^  \d+: ", (dump / "machine.txt").read_text(encoding="utf-8"), re.M))
        for key, stage in [("lowered", "lowered"), ("final", "optimized")]:
            ir = dump / f"{stage}.txt"
            if not ir.exists():
                ir = dump / ("ssa.txt" if (dump / "ssa.txt").exists() else "lowered.txt")
            body = ir.read_text(encoding="utf-8")
            ops = re.findall(r"^  (?:v\d+:\w+ = )?([A-Z]\w*)\b", body, re.M)
            info[key + "IR"] = dict(instructions=len(ops),
                                    indirectLoads=ops.count("Load"),
                                    frameObjects=list(map(int, re.findall(r"frameObject=(\d+)", body))),
                                    loads=sum(op.startswith("Load") for op in ops),
                                    stores=sum(op.startswith("Store") for op in ops))
        info["passChanges"] = {
            stage: {k: int(v) for k, v in re.findall(r"([\w.-]+)=(-?\d+)", stats)}
            for stage, stats in re.findall(r"^(\d+-[\w-]+) (.*)$",
                                           (dump / "stats.txt").read_text(encoding="utf-8"), re.M)
        }
        # Preserve pass order and repeated invocations such as simplify.
        info["passMs"] = [[k, float(v)] for k, v in
                          (line.split() for line in (dump / "timings.txt").read_text().splitlines())]
    else:
        info["frameBytes"] = sum(map(int, re.findall(r"subi \$(\d+), %esp", text)))
    return info


def profile(probe, execute, expected, trace=None):
    """Replay exactly once outside the timed samples, requiring both reports."""
    proc = subprocess.run([probe, "--counts", *(["--trace"] if trace else []), *execute[1:]], cwd=ROOT, timeout=120,
                          capture_output=True)
    if trace:
        trace.write_bytes(proc.stderr)
    if proc.returncode or proc.stdout != expected.encode():
        raise RuntimeError(f"probe mismatch for {execute[-1]}: {proc.stdout!r} {proc.stderr!r}")

    def counters(tag, keys):
        matches = re.findall(rf"^{tag} (\{{[^\r\n]+\}})\r?$", proc.stderr.decode(), re.M)
        report = json.loads(matches[0]) if len(matches) == 1 else {}
        if not all(type(report.get(k)) is int and report[k] >= 0 for k in keys.split()):
            raise ValueError(f"missing or invalid {tag} for {execute[-1]}: {proc.stderr!r}")
        return report

    counts = counters("DVM_COUNTS", "instructions calls directCalls indirectCalls externalCalls "
                      "branches backedges incref decref pin unpin")
    heap = counters("ARC_HEAP", "alloc free peak live invalid")
    calls = sum(counts[k] for k in ("directCalls", "indirectCalls", "externalCalls"))
    if not counts["instructions"] or counts["backedges"] > counts["branches"] or counts["calls"] != calls:
        raise ValueError(f"invalid instruction counters: {counts}")
    if (heap["live"] or heap["invalid"] or heap["alloc"] != heap["free"] or
            not (0 < heap["peak"] <= heap["alloc"] or heap["peak"] == heap["alloc"] == 0)):
        raise ValueError(f"unbalanced heap for {execute[-1]}: {heap}")
    return dict(dynamicInstructions=counts["instructions"], dynamic=counts, heap=heap)


def effect(name, baseline, changed, factor=None):
    """The five positive cases require evidence of their own transformation."""
    def metric(result):
        if name == "direct":
            return result["dynamic"]["directCalls"]
        if name == "fields":
            return result["finalIR"]["indirectLoads"]
        if name == "self_assign":
            return result["dynamic"]["incref"] + result["dynamic"]["decref"]
        if name == "local_object":
            return result["heap"]["alloc"]
        if name in LOOP_TRIPS:
            return result["dynamic"]["backedges"]

    if name == "partial_loop" and factor is None:
        return None
    before, after = metric(baseline), metric(changed)
    if before is None:
        return None
    passed = after < before
    if name in LOOP_TRIPS:
        # The outer loop still executes once per call. Verify the exact
        # number of inner backedges instead of crediting unrelated branches.
        trips = LOOP_TRIPS[name]
        groups = trips // int(factor) if factor else 0
        passed &= before == LOOP_CALLS * (1 + trips) and after == LOOP_CALLS * (1 + groups)
        return dict(before=before, after=after, passed=passed, outerBackedges=LOOP_CALLS,
                    innerBefore=before - LOOP_CALLS, innerAfter=after - LOOP_CALLS)
    if name == "self_assign":
        passed &= all(0 < changed["dynamic"][op] < baseline["dynamic"][op]
                      for op in ("incref", "decref"))
    if name == "local_object":
        passed &= after == 0 and changed["objectBytes"] == 8 and changed["finalIR"]["frameObjects"] == [8] and any(
            key.endswith("-stack-objects") and value.get("applied", 0) > 0
            for key, value in changed["passChanges"].items())
    return dict(before=before, after=after, passed=passed)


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
        ("체크섬과 정적·동적 계수만 검사했다." if report["checkOnly"] else
         f"각 입력과 모드를 {report['warmup']}회 예열한 뒤 {report['samples']}회 측정했다. "
         "첫 회의 프로세스 실행 시간은 중앙값, p95, MAD 순이며 단위는 ms다. "
         + ("증감률은 동일 할당기의 기준 O2 대비 중앙값 차이다." if report["paired"] else
            "증감률은 같은 입력의 첫 모드 대비 중앙값 차이다.")),
        "",
        "| 입력 | 모드 | 컴파일 | 증감 | VM 실행 | 증감 | 정적 VM | 실행 명령 | 파일 B | 프레임 합계 B | 최대 B | 스필 | 재적재 |",
        "| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |",
    ]
    for name, modes in report["workloads"].items():
        for mode, result in modes.items():
            fields = [name, mode]
            if "summary" not in result:
                fields.extend([""] * 4)
            for measurement in result.get("summary", {}).values():
                fields.append(" / ".join(f"{measurement[k]:.2f}" for k in ("median", "p95", "mad")))
                fields.append(f"{measurement['deltaPct']:+.1f}%")
            for key in ["staticInstructions", "dynamicInstructions", "codeBytes", "frameBytes",
                        "maxFrameBytes", "spills", "reloads"]:
                fields.append(str(result[key]) if result.get(key) is not None else "")
            lines.append("| " + " | ".join(fields) + " |")
    if report.get("probe"):
        lines.extend(["", "## 계측 실행", "",
                      "| 입력 | 모드 | IR 명령 | IR 읽기 | IR 쓰기 | 기계 명령 | 직접 호출 | 분기 | 역방향 분기 | 증가 | 감소 | 할당 | 반납 |",
                      "| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |"])
        for name, modes in report["workloads"].items():
            for mode, result in modes.items():
                if "dynamic" not in result:
                    continue
                ir, dyn, heap = result["finalIR"], result["dynamic"], result["heap"]
                fields = [name, mode, ir["instructions"], ir["loads"], ir["stores"],
                          result["machineInstructions"], dyn["directCalls"], dyn["branches"],
                          dyn["backedges"], dyn["incref"], dyn["decref"], heap["alloc"], heap["free"]]
                lines.append("| " + " | ".join(map(str, fields)) + " |")
    if report["paired"] and not report["checkOnly"]:
        lines.extend(["", "## 회귀 재측정", "",
                      "각 회의 컴파일 시간, VM 실행 시간, 파일 크기 증감률을 순서대로 표시한다."])
        for name, modes in report["workloads"].items():
            for mode, result in modes.items():
                if mode.startswith("base-") or len(result.get("rounds", [])) < 2:
                    continue
                deltas = [" / ".join(f"{v:+.1f}%" for v in run["deltaPct"].values())
                          for run in result["rounds"]]
                lines.append(f"- {name} {mode}  " + " → ".join(deltas))
        lines.extend(["", f"확인된 회귀 {len(report['regressions'])}건"])
    return "\n".join(lines) + "\n"


LIMITS = {"compileMs": 10, "executeMs": 5, "codeBytes": 10}


def time_round(group, commands, results, warmup, samples, number):
    """Fresh processes and warmups per round. Swap starting order on repeats."""
    runs = {label: dict(compileMs=[], executeMs=[]) for label in group}
    for i in range(warmup + samples):
        rotation = (number + i) % len(group)
        for label in group[rotation:] + group[:rotation]:
            compile_args, execute = commands[label]
            vm = execute[-1]
            vm.unlink(missing_ok=True)
            elapsed = invoke(compile_args)
            if not vm.stat().st_size:
                raise ValueError(f"empty output: {vm}")
            runtime = invoke(execute, results[label]["expected"])
            if i >= warmup:
                runs[label]["compileMs"].append(elapsed)
                runs[label]["executeMs"].append(runtime)
    for label, run in runs.items():
        run["summary"] = {key: distribution(run[key], runs[group[0]][key])
                          for key in ("compileMs", "executeMs")}
        run["codeBytes"] = commands[label][1][-1].stat().st_size
        run["deltaPct"] = {key: stats["deltaPct"] for key, stats in run["summary"].items()}
        run["deltaPct"]["codeBytes"] = (run["codeBytes"] / runs[group[0]]["codeBytes"] - 1) * 100
        run["flagged"] = [k for k, limit in LIMITS.items() if run["deltaPct"][k] >= limit - 1e-9]
        result = results[label]
        result.setdefault("rounds", []).append(run)
        if number == 0:
            for key in ("compileMs", "executeMs", "summary"):
                result[key] = run[key]
    return runs[group[-1]]["flagged"]


def measure(folder, name, source, expected, flags, builds, args):
    folder.mkdir(parents=True)
    path = folder / f"{name}.dum"
    path.write_text(source, encoding="utf-8")
    commands, results = {}, {}
    for label, (mode, build, extra) in builds.items():
        base = folder / label
        vm = base.with_suffix(".vm")
        opts = [] if mode == "legacy" else [f for f in mode_flags("dvm", mode) if f != "--verify-ir"]
        # The driver spawns the compiler. Compare compiler processes directly
        # on both sides of each pair to avoid a second process start.
        compiler = "dumlet.exe" if args.baseline else "dl.exe"
        compile_args = [build / compiler, *opts, *extra, *flags, path, "-o", vm if args.baseline else base]
        execute = [build / "dvm.exe", *(["-r"] if flags else []), vm]
        commands[label] = compile_args, execute
        dump = folder / (label + "-ir") if mode != "legacy" else None
        invoke(compile_args + (["--verify-ir", f"--dump-ir={dump}"] if dump else []))
        invoke(execute, expected)
        result = metadata(vm, dump)
        if args.probe and dump:
            result.update(profile(args.probe, execute, expected))
        result.update(expected=expected, compile=list(map(str, compile_args)),
                      execute=list(map(str, execute)), sourceHash=digest(path))
        results[label] = result
    groups = [[f"base-{mode}", mode] for mode in args.modes] if args.baseline else [list(builds)]
    for group in groups:
        candidate = results[group[-1]]
        if args.baseline:
            candidate["effect"] = effect(name, results[group[0]], candidate, args.unroll_factor)
        if not args.check_only:
            for number in range(3):
                flagged = time_round(group, commands, results, args.warmup, args.samples, number)
                save(folder / "samples.json", results)
                if not args.baseline or (not number and not flagged):
                    break
            if args.baseline:
                candidate["regressions"] = [
                    key for key in LIMITS
                    if sum(key in run["flagged"] for run in candidate["rounds"]) >= 2
                ]
        for label in group:
            result = results[label]
            print(name, label, *(round(x["median"], 3) for x in result.get("summary", {}).values()),
                  result.get("effect", ""), result.get("regressions", ""), flush=True)
    save(folder / "samples.json", results)
    return results


def machine(path):
    """Read the PE machine field. Folder names may differ in a saved baseline."""
    with path.open("rb") as stream:
        stream.seek(0x3c)
        stream.seek(int.from_bytes(stream.read(4), "little"))
        if stream.read(4) != b"PE\0\0":
            raise ValueError(f"not a PE executable: {path}")
        return int.from_bytes(stream.read(2), "little")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--bin", type=Path, required=True)
    reference = parser.add_mutually_exclusive_group()
    reference.add_argument("--legacy", type=Path)
    reference.add_argument("--baseline", type=Path,
                           help="paired O2 builds; same folder disables the new passes for the baseline")
    parser.add_argument("--probe", type=Path, help="probe.exe with --counts support")
    parser.add_argument("--check-only", action="store_true", help="verify outputs and metadata without timing")
    parser.add_argument("--disable-pass", action="append", default=[], help="disable a pass in the candidate")
    parser.add_argument("--unroll-factor", choices=["2", "4"])
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--warmup", type=int, default=3)
    parser.add_argument("--samples", type=int, default=30)
    parser.add_argument("--modes", nargs="+",
                        choices=[f"{n}-{a}" for n in ("0", "1", "2", "ssa") for a in ("stack", "linear")])
    parser.add_argument("--cases", nargs="+", choices=[w[0] for w in workloads()])
    args = parser.parse_args()
    if args.samples <= 0 or args.warmup < 0:
        parser.error("need samples > 0 and warmup >= 0")
    args.modes = args.modes or (["2-stack", "2-linear"] if args.baseline else
                                 ["0-stack", "0-linear", "1-linear", "2-linear"])
    if len(set(args.modes)) != len(args.modes):
        parser.error("duplicate mode")
    build = args.bin.resolve()
    extra = [f"--disable-pass={p}" for p in args.disable_pass]
    if args.unroll_factor:
        extra.append(f"--unroll-factor={args.unroll_factor}")
    if args.baseline:
        if not args.check_only and (args.warmup < 3 or args.samples < 30):
            parser.error("paired measurements require at least 3 warmups and 30 samples")
        if not all(mode.startswith("2-") for mode in args.modes):
            parser.error("pair only matching O2 allocators")
        baseline = args.baseline.resolve()
        args.probe = args.probe or ROOT / "test/tmp/arc-probe" / build.name / "probe.exe"
        executables = [b / exe for b in (build, baseline) for exe in ("dumlet.exe", "dvm.exe")]
        if len({machine(p) for p in executables + [args.probe]}) != 1:
            parser.error("paired tools and probe must target the same architecture")
    elif extra:
        parser.error("candidate pass options require --baseline")
    if args.probe:
        args.probe = args.probe.resolve(strict=True)
        invoke([args.probe, "--self-test"], "ARC_VM_OK\r\n")
    builds = {"legacy": ("legacy", args.legacy.resolve(), [])} if args.legacy else {}
    for mode in args.modes:
        if args.baseline:
            disable = ["--disable-pass=ssa-opt"] if build == baseline else []
            builds["base-" + mode] = (mode, baseline, disable)
        builds[mode] = (mode, build, extra)
    out = args.out.resolve()
    out.mkdir(parents=True)
    report = dict(warmup=args.warmup, samples=args.samples, checkOnly=args.check_only,
                  paired=bool(args.baseline), regressions=[], missedEffects=[], limitsPct=LIMITS,
                  checksums={
                      str(b): {p.name: digest(p) for p in b.iterdir() if p.suffix in (".exe", ".dll")}
                      for b in {entry[1] for entry in builds.values()}
                  }, workloads={})
    if args.probe:
        report["probe"] = {"file": str(args.probe), "sha256": digest(args.probe)}
    disabled = set(args.disable_pass)
    if "memory-ssa" in disabled:
        disabled.update(USES_MEMORY)
    for name, source, expected, flags in workloads():
        if (args.cases and name not in args.cases) or (name == "partial_loop" and not args.cases):
            continue
        results = measure(out / name, name, source, expected, flags, builds, args)
        report["workloads"][name] = results
        for label, result in results.items():
            for key in result.get("regressions", []):
                report["regressions"].append([name, label, key])
            if (result.get("effect") and not result["effect"]["passed"] and
                    TARGETS[name] not in disabled and "ssa-opt" not in disabled):
                report["missedEffects"].append([name, label])
        save(out / "performance.json", report)
    (out / "performance.md").write_text(report_table(report), encoding="utf-8")
    return int(bool(report["regressions"] or report["missedEffects"]))


if __name__ == "__main__":
    raise SystemExit(main())
