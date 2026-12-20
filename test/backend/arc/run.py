"""Check ARC output, then optionally audit the same bytecode with an allocation monitor."""
import argparse
from concurrent.futures import ThreadPoolExecutor
import json
from pathlib import Path
import re
import sys

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
from compare import ROOT, mode_flags, run, save
from integration import MODES
from test_core import compiler as build_compiler, player, fixture_flags, get_dl_option, get_dvm_option, split_options

GROUPS = ("basics", "flow", "owners", "calls")


def verify_reports(out, build, modes, sources):
    """Require a complete, successful probe run, including on-disk evidence."""
    matrix = json.loads((out / "matrix.json").read_bytes())[build.name]
    expected = {source.relative_to(HERE).as_posix() for source in sources}
    for mode in modes:
        folder = out / build.name / mode
        results = json.loads((folder / "summary.json").read_bytes())
        if (not expected or set(results) != expected
                or matrix[mode] != dict(count=len(expected), failed={})):
            raise ValueError(f"incomplete or failed ARC run: {folder}")
        for name, row in results.items():
            case = folder / Path(name).with_suffix("")
            record = json.loads((case / "result.json").read_bytes())
            report = json.loads((case / "heap.json").read_bytes())
            stats = report["counters"]
            if (row["errors"] or record["stage"] != "passed" or not stats
                    or stats != row["heap"] or stats["alloc"] <= 0
                    or stats["alloc"] != stats["free"] or stats["invalid"] or stats["live"]
                    or not 0 < stats["peak"] <= stats["alloc"]
                    or report["process"]["error"] or report["process"]["exitCode"]
                    or record["expected"] != record["execute"]["stdout"]
                    or report["process"]["stdout"] != record["expected"]):
                raise ValueError(f"invalid ARC result: {case}")
            if name == "basics/heap_reuse.dum" and (stats["alloc"], stats["peak"]) != (1024, 1):
                raise ValueError(f"heap reuse regression: {case}")


def audit(exe, folder, result, *, vm_flags=("-r",), require_alloc=True):
    """Replay only successful compilations and keep the normal VM result separate."""
    proc = run(folder, "heap", [exe, *vm_flags, folder / "out.vm"])
    reports = re.findall(r"^ARC_HEAP (\{[^\r\n]+\})\r?$", proc["stderr"], re.M)
    stats = json.loads(reports[0]) if len(reports) == 1 else None
    save(folder / "heap.json", dict(process=proc, counters=stats))
    errors = []
    if proc["error"] or proc["exitCode"] or not stats:
        errors.append("probe")
    if stats:
        if stats["invalid"]:
            errors.append("invalid-free-or-allocation")
        if stats["live"] or stats["alloc"] != stats["free"]:
            errors.append("unreleased")
        if require_alloc and stats["alloc"] == 0:
            errors.append("no-allocation")
    if proc["stdout"] != result["stdout"]:
        errors.append("probe-output")
    return stats, errors


def check(build, out, mode, source, probe, compiler):
    rel = source.relative_to(HERE)
    folder = out / build.name / mode / rel.with_suffix("")
    text = source.read_text(encoding="utf-8-sig")
    options = fixture_flags(build, split_options(get_dl_option(text)))
    expected = re.search(r">>>\s*(.*?)\s*<<<", text, re.S)
    if ("-r" not in options or split_options(get_dvm_option(text)) != ["-r"]
            or not expected or not expected.group(1)):
        raise ValueError(f"{source} must enable ARC in compiler and VM and specify expected output")
    # Invoke the compiler directly. A timed-out driver can leave its compiler
    # child running and holding the capture pipes open on Windows.
    folder.mkdir(parents=True)
    vm = folder / "out.vm"
    flags = mode_flags("dvm", mode) if mode != "default" else ["--verify-ir"]
    compiled = run(folder, "compile", [compiler, *options, *flags,
                                      f"--dump-ir={folder / 'ir'}", source, "-o", vm], timeout=15)
    result = compiled
    if compiled["error"] or compiled["exitCode"]:
        stage = "compile-" + (compiled["error"] or "failed")
    elif not vm.is_file() or not vm.stat().st_size:
        stage = "missing-vm"
    else:
        result = run(folder, "execute", [player(build), "-r", vm])
        if result["error"] or result["exitCode"]:
            stage = "execute-" + (result["error"] or "failed")
        else:
            stage = "passed" if result["stdout"] == expected.group(1) else "output"
    save(folder / "result.json", dict(compile=compiled, execute=None if result is compiled else result,
                                      stage=stage, expected=expected.group(1)))
    errors = [] if stage == "passed" else [stage]
    stats = None
    if probe and stage in ("passed", "output"):
        stats, issues = audit(probe, folder, result)
        errors.extend(issues)
    return rel.as_posix(), dict(errors=errors, expected=expected.group(1), actual=result["stdout"],
                                exitCode=result["exitCode"], heap=stats)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--bin", type=Path, nargs="+", required=True)
    parser.add_argument("--out", type=Path, required=True)
    modes = parser.add_mutually_exclusive_group()
    modes.add_argument("--modes", choices=MODES, nargs="+", default=["default"])
    modes.add_argument("--all-modes", action="store_const", const=MODES, dest="modes")
    parser.add_argument("--groups", choices=GROUPS, nargs="+", default=GROUPS)
    parser.add_argument("--jobs", type=int, default=3)
    parser.add_argument("--probe", action="store_true", help="audit allocations with the matching instrumented VM")
    parser.add_argument("--candidate", type=Path, help="use an experimental compiler with the selected VM")
    args = parser.parse_args()
    sources = []
    for group in args.groups:
        files = sorted((HERE / group).glob("*.dum"))
        if not files:
            parser.error(f"no fixtures in {group}")
        sources.extend(files)
    out = args.out.resolve()
    out.mkdir(parents=True)
    failed = False
    matrix = {}
    with ThreadPoolExecutor(args.jobs) as pool:
        for binary in args.bin:
            build = binary.resolve(strict=True)
            compiler = (args.candidate or build_compiler(build)).resolve(strict=True)
            probe = None
            if args.probe:
                probe = (build / "arc-probe" if build_compiler(build).name == "dumletc" else
                         ROOT / "test/tmp/arc-probe" / build.name / "probe.exe")
            if probe and not probe.is_file():
                parser.error(f"missing probe: {probe}")
            for mode in args.modes:
                tasks = [pool.submit(check, build, out, mode, src, probe, compiler) for src in sources]
                results = dict(task.result() for task in tasks)
                if len(results) != len(sources):
                    raise ValueError("duplicate ARC fixture")
                failures = {name: r["errors"] for name, r in results.items() if r["errors"]}
                failed |= bool(failures)
                matrix.setdefault(build.name, {})[mode] = dict(count=len(results), failed=failures)
                save(out / build.name / mode / "summary.json", results)
                save(out / "matrix.json", matrix)
                print(build.name, mode, len(results) - len(failures), "passed,",
                      len(failures), "failed", flush=True)
                for name, errors in failures.items():
                    print(" ", name, ", ".join(errors), flush=True)
            if args.probe and not failed:
                verify_reports(out, build, args.modes, sources)
    return int(failed)


if __name__ == "__main__":
    raise SystemExit(main())
