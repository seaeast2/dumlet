"""Exercise primitive string operations, stdlib text, diagnostics and VM ownership."""
import argparse
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import random
import re
import sys

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / "backend"))
from acceptance import MODES, check_reject, read_case
from compare import ROOT, capture, digest, save
from arc.heaps import audit

GROUPS = ("core", "integration", "text", "negative", "runtime")
IMPORTS = "-I stdlib/core -I stdlib/collections -I stdlib/text"
RUNTIME = re.compile(r"^// EXPECT_RUNTIME: (.+)$", re.M)


def oracle(seed):
    rng = random.Random(seed)
    rows = ["// 테스트 목적: UTF-8 부분 문자열을 Python 스칼라 연산과 대조한다.",
            "void printf(string fmt, string value);", "int main() {"]
    output = []
    for i in range(12):
        s = "".join(rng.choices("ABa한글가é\u0301😀猫☆", k=rng.randrange(1, 21)))
        start = rng.randrange(len(s) + 1)
        count = rng.randrange(len(s) - start + 1)
        key = rng.choice(["한", "😀", "AB", "猫", ""])
        rows += [f'    string s{i} = "{s}";',
                 f'    printf("%s|", s{i}.Substring({start}, {count}) + "," + s{i}.Length',
                 f'        + "," + s{i}.ByteLength + "," + s{i}.IndexOf("{key}"));']
        output.append(f"{s[start:start+count]},{len(s)},{len(s.encode())},{s.find(key)}|")
    return "\n".join(rows + ["    return 0;", "}", "/* >>>" + "".join(output) + "<<< */"])


def inputs(out, seed):
    cases = {Path("oracle/unicode.dum"): oracle(seed)}
    for group in GROUPS:
        paths = sorted((HERE / group).glob("*.dum"))
        if not paths:
            raise ValueError(f"no inputs in {group}")
        for path in paths:
            cases[path.relative_to(HERE)] = path.read_text(encoding="utf-8-sig")
    for name, source in cases.items():
        runtime = RUNTIME.search(source)
        if (name.parts[0] == "runtime") != bool(runtime):
            raise ValueError(f"missing or misplaced runtime diagnostic in {name}")
        for memory in ("manual", "arc"):
            dl, vm = [IMPORTS], []
            body = source
            if memory == "arc":
                body = "import refcnt;\n" + body
                dl.append("-r")
                vm.append("-r")
            if name.stem == "repeat_once":
                dl.append("-c")
            if name.stem.startswith("repeat_"):
                vm.append("-t")
            if runtime:
                body += "\n/* >>>runtime error expected<<< */"
            path = out / "inputs" / memory / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(body + f"\n/* @>> {' '.join(dl)} @<<\n>>@ {' '.join(vm)} <<@ */\n",
                            encoding="utf-8")
            reject = read_case(path)
            if (name.parts[0] == "negative") != bool(reject):
                raise ValueError(f"wrong rejection contract in {name}")
            yield name, memory, path, reject, runtime[1] if runtime else None


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--bin", required=True, type=Path)
    ap.add_argument("--probe", required=True, type=Path)
    ap.add_argument("--out", required=True, type=Path)
    ap.add_argument("--seed", type=int, default=704)
    ap.add_argument("--case", action="append", default=[])
    ap.add_argument("--all-modes", action="store_true")
    ap.add_argument("--jobs", type=int, default=3)
    args = ap.parse_args()
    build, probe, out = args.bin.resolve(), args.probe.resolve(), args.out.resolve()
    modes = MODES if args.all_modes else ("0-stack", "2-linear")
    out.mkdir(parents=True, exist_ok=False)
    cases = list(inputs(out, args.seed))
    if args.case:
        missing = set(args.case) - {case[0].stem for case in cases}
        if missing:
            ap.error(f"unknown cases: {sorted(missing)}")
        cases = [case for case in cases if case[0].stem in args.case]
    tools = [build / f for f in ("dumlet.exe", "dl.exe", "dvm.exe", "dvm_ffi.dll")] + [probe]
    save(out / "manifest.json", dict(seed=args.seed, modes=modes,
         tools={str(p): digest(p) for p in tools},
         modules={str(p.relative_to(ROOT)): digest(p) for p in (ROOT / "stdlib").rglob("*.dum")},
         inputs={str(row[2].relative_to(out)): digest(row[2]) for row in cases}))

    def check(task):
        mode, name, memory, src, reject, runtime = task
        folder = out / memory / mode / name.with_suffix("")
        result = (check_reject(build, folder, src, mode, reject) if reject
                  else capture(build, folder, src, "dvm", mode, dump=mode == "0-stack"))
        stage, text, heap = result["stage"], None, None
        if runtime:
            proc = result["execute"]
            expected = f"DVM string error: {runtime}\n"
            stage = "runtime-mismatch"
            if (isinstance(proc, dict) and proc["exitCode"] == 72 and not proc["error"]
                    and not proc["stdout"] and proc["stderr"].replace("\r\n", "\n") == expected):
                stage = "passed"
            save(folder / "runtime.json", dict(expected=expected, stage=stage))
        elif not reject and stage == "passed":
            text, heap, errors = audit(probe, folder, result)
            if errors:
                stage = ",".join(errors)
            elif name.stem in ("greet", "lifetime", "builder", "closure") and not text["alloc"]:
                stage = "missing-allocations"
            elif name.stem == "fold" and text["alloc"]:
                stage = "literal-not-folded"
        if stage != "passed":
            if not reject and mode != "0-stack":
                capture(build, folder / "diagnostic", src, "dvm", mode, dump=True)
            print(memory, mode, name, stage, flush=True)
        return dict(mode=mode, case=name.as_posix(), memory=memory, stage=stage, strings=text, heap=heap)

    tasks = [(mode, *row) for mode in modes for row in cases]
    with ThreadPoolExecutor(max_workers=args.jobs) as pool:
        results = list(pool.map(check, tasks))
    failed = sum(r["stage"] != "passed" for r in results)
    save(out / "summary.json", dict(total=len(tasks), failed=failed, results=results))
    print(f"{build.name}: {len(tasks)-failed}/{len(tasks)} passed, seed {args.seed}")
    return int(bool(failed))


if __name__ == "__main__":
    raise SystemExit(main())
