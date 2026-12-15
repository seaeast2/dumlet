"""Check Reflection 1.0 output, diagnostics, null errors and both guest heaps."""
import argparse
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import sys

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / "backend"))
from acceptance import MODES, check_reject, read_case
from arc.heaps import audit
from compare import ROOT, capture, digest, save


def inputs(out, selection):
    cases = sorted(path for group in ("ok", "negative", "runtime")
                   for path in (HERE / group).glob("*.dum"))
    missing = set(selection) - {p.stem for p in cases}
    if not cases or missing:
        raise ValueError(f"missing reflection tests: {missing}")
    for path in cases:
        if selection and path.stem not in selection:
            continue
        rel = path.relative_to(HERE)
        for memory in ("manual", "arc"):
            body = path.read_text(encoding="utf-8-sig")
            flags = ["-I stdlib/core", "-I stdlib/collections"]
            vm = []
            if memory == "arc":
                body = "import refcnt;\n" + body
                flags.append("-r")
                vm.append("-r")
            if path.stem == "repeat_once":
                flags.append("-c")
                vm.append("-t")
            runtime = None
            if path.parent.name == "runtime":
                line, row = next((i, s) for i, s in enumerate(body.splitlines(), 1) if ".GetType(" in s)
                runtime = f"{path.name}:{line}:{row.index('GetType')}: DVM reflection error: GetType on null\n"
                body += "\n/* >>>expected null failure<<< */"
            source = out / "inputs" / memory / rel
            source.parent.mkdir(parents=True, exist_ok=True)
            source.write_text(body + f"\n/* @>> {' '.join(flags)} @<<\n>>@ {' '.join(vm)} <<@ */\n",
                              encoding="utf-8")
            negative = read_case(source)
            if bool(negative) != (path.parent.name == "negative"):
                raise ValueError(f"wrong rejection contract: {path}")
            yield rel, memory, source, negative, runtime


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--bin", type=Path, required=True)
    ap.add_argument("--probe", type=Path, required=True)
    ap.add_argument("--out", type=Path, required=True)
    ap.add_argument("--jobs", type=int, default=2)
    ap.add_argument("--case", action="append", default=[])
    ap.add_argument("--all-modes", action="store_true")
    args = ap.parse_args()
    build, probe, out = args.bin.resolve(), args.probe.resolve(), args.out.resolve()
    out.mkdir(parents=True, exist_ok=False)
    modes = MODES if args.all_modes else ("0-stack", "2-linear")
    cases = list(inputs(out, args.case))
    tools = [build / name for name in ("dl.exe", "dumlet.exe", "dvm.exe", "dvm_ffi.dll")] + [probe]
    save(out / "manifest.json", dict(modes=modes, tools={str(p): digest(p) for p in tools},
         modules={str(p.relative_to(ROOT)): digest(p) for p in (ROOT / "stdlib").rglob("*.dum")},
         inputs={str(p.relative_to(out)): digest(p) for _, _, p, _, _ in cases}))

    def check(task):
        mode, rel, memory, src, negative, runtime = task
        folder = out / memory / mode / rel.with_suffix("")
        result = (check_reject(build, folder, src, mode, negative) if negative else
                  capture(build, folder, src, "dvm", mode, dump=mode == "0-stack"))
        stage, strings, heap = result["stage"], None, None
        if runtime:
            proc = result["execute"]
            stage = "wrong-runtime-diagnostic"
            if (isinstance(proc, dict) and proc["exitCode"] == 73 and not proc["error"]
                    and not proc["stdout"] and proc["stderr"].replace("\r\n", "\n").endswith(runtime)):
                stage = "passed"
            save(folder / "runtime.json", dict(expected=runtime, stage=stage))
        elif not negative and stage == "passed":
            strings, heap, errors = audit(probe, folder, result)
            if rel.stem == "primitives" and heap and heap["alloc"]:
                errors.append("typeof-constructed-an-object")
            if rel.stem in ("temporary", "lifetime") and heap and heap["alloc"] != 2:
                errors.append("object-count")
            if errors:
                stage = ",".join(errors)
        if stage != "passed":
            print(memory, mode, rel, stage, flush=True)
        return dict(mode=mode, case=rel.as_posix(), memory=memory, stage=stage, strings=strings, heap=heap)

    with ThreadPoolExecutor(max_workers=args.jobs) as pool:
        rows = list(pool.map(check, [(mode, *case) for mode in modes for case in cases]))
    failures = sum(row["stage"] != "passed" for row in rows)
    save(out / "summary.json", dict(total=len(rows), failed=failures, results=rows))
    print(f"{build.name}: {len(rows)-failures}/{len(rows)} passed")
    return int(bool(failures))


if __name__ == "__main__":
    raise SystemExit(main())
