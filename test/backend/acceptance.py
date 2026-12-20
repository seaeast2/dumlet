"""Separate current-language regression fixtures from roadmap acceptance tests."""

import argparse
import re
from pathlib import Path

from compare import capture, digest, mode_flags, run, save
from test_core import build_tools, compile_command, compiler, get_dl_option, get_dvm_option, split_options
from test_core import read_case, reject_reason

FIXTURES = Path(__file__).resolve().parent / "acceptance"
GROUPS = ("cross", "roadmap")
MODES = ("default", "0-stack", "0-linear", "ssa-stack", "ssa-linear",
         "1-stack", "1-linear", "2-stack", "2-linear")
QUICK_MODES = ("0-stack", "ssa-stack", "1-stack", "2-linear")


def check_reject(build, folder, source, mode, expectation):
    """For a semantic rejection, first require the parser to accept the input."""
    folder.mkdir(parents=True, exist_ok=False)
    vm = folder / "out.vm"
    dl_options = split_options(get_dl_option(source.read_text(encoding="utf-8-sig")))
    # The parser and full compiler use the same front-end flags; -c and -d
    # are irrelevant for the parse-only probe (and -c belongs to the driver).
    parse_options = [flag for flag in dl_options if flag not in ("-c", "-d")]
    parsed = run(folder, "parse", [compiler(build), *parse_options, "--parse-only", source])
    if expectation[0] == "parse":
        reason = reject_reason(parsed, vm, source, expectation)
    else:
        reason = ("parse-only-did-not-succeed" if parsed["error"] or parsed["exitCode"] != 0
                  else None)
    compiled = None
    if not reason:
        flags = mode_flags("dvm", mode) if mode != "default" else []
        compiled = run(folder, "compile",
                       compile_command(build, [*flags, *dl_options], source, vm.with_suffix("")))
        reason = reject_reason(compiled, vm, source, expectation)
    result = {"stage": "passed" if reason is None else reason,
              "expectedDiagnostic": [p.pattern for p in expectation[3]],
              "expectedLine": expectation[1], "parse": parsed, "compile": compiled}
    save(folder / "result.json", result)
    return result


def select_cases(groups, names):
    selected = []
    for group in groups:
        paths = sorted((FIXTURES / group).glob("*.dum"))
        if not paths:
            raise ValueError(f"{group}: no fixtures found")
        for path in paths:
            if not names or path.stem in names:
                selected.append((group, path, read_case(path)))
    missing = set(names) - {path.stem for _, path, _ in selected}
    if missing:
        raise ValueError("unknown cases: " + ", ".join(sorted(missing)))
    return selected


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--bin", type=Path, help="Linux out or Windows build directory")
    ap.add_argument("--out", type=Path, help="new report directory")
    ap.add_argument("--group", choices=(*GROUPS, "all"), default="cross")
    ap.add_argument("--case", action="append", default=[], help="fixture name without .dum; repeatable")
    mode_group = ap.add_mutually_exclusive_group()
    mode_group.add_argument("--mode", choices=MODES, action="append")
    mode_group.add_argument("--all-modes", action="store_true")
    ap.add_argument("--dump", action="store_true", help="keep IR snapshots for runnable fixtures")
    ap.add_argument("--arc-probe", type=Path, help="optional matching ARC heap probe for -r fixtures")
    ap.add_argument("--lint", action="store_true", help="check fixture metadata without running Windows binaries")
    args = ap.parse_args()

    groups = GROUPS if args.group == "all" else (args.group,)
    try:
        cases = select_cases(groups, args.case)
    except (OSError, ValueError, re.error) as exc:
        ap.error(str(exc))
    if args.lint:
        for group in groups:
            print(f"{group}: {sum(g == group for g, _, _ in cases)} fixture contracts checked")
        print("No .dum file compiled or executed.")
        return 0
    if not args.bin or not args.out:
        ap.error("--bin and --out are required unless --lint is used")

    build = args.bin.resolve()
    probe = args.arc_probe.resolve() if args.arc_probe else None
    binaries = build_tools(build)
    if probe:
        binaries.append(probe)
    for binary in binaries:
        if not binary.is_file():
            ap.error(f"tool not found: {binary}")
    modes = MODES if args.all_modes else tuple(dict.fromkeys(args.mode or QUICK_MODES))
    out = args.out.resolve()
    try:
        out.mkdir(parents=True, exist_ok=False)
    except OSError as exc:
        ap.error(str(exc))
    save(out / "manifest.json", {"tools": {str(p): digest(p) for p in binaries},
                                "fixtures": {f"{g}/{p.name}": digest(p) for g, p, _ in cases},
                                "groups": groups, "modes": modes})
    rows = []
    for group, source, expectation in cases:
        for mode in modes:
            folder = out / group / mode / source.stem
            result = (check_reject(build, folder, source, mode, expectation) if expectation
                      else capture(build, folder, source, "dvm", mode, args.dump))
            stage = result["stage"]
            heap = None
            if probe and not expectation and stage == "passed" and "-r" in result["compile"]["argv"]:
                from arc.run import audit
                heap, problems = audit(probe, folder, result)
                if problems:
                    stage = "arc-heap-audit-failed"
                    save(folder / "acceptance-heap.json", {"heap": heap, "errors": problems})
            rows.append({"group": group, "case": source.stem, "mode": mode,
                         "stage": stage, "heap": heap})
            if stage != "passed":
                print(f"{group}/{source.stem} {mode}: {stage}")
    totals = {g: {"passed": sum(r["group"] == g and r["stage"] == "passed" for r in rows),
                  "total": sum(r["group"] == g for r in rows)} for g in groups}
    save(out / "summary.json", {"totals": totals, "results": rows})
    for group, count in totals.items():
        print(f"{group}: {count['passed']}/{count['total']} passed")
    return 0 if all(r["stage"] == "passed" for r in rows) else 1


if __name__ == "__main__":
    raise SystemExit(main())
