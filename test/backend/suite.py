"""Fail on any unaccounted change, absent test, launch error or missing result."""
import argparse
import json
import subprocess
import sys
import time
from pathlib import Path

import ancestor_calls
import generate
import expansion
import integration
from compare import TESTS, ROOT, collect, compare, run, save


def arc(build, out, jobs):
    """Run both ARC configurations and require the allocation monitor."""
    out.mkdir(parents=True)
    tests = TESTS / "backend/arc"
    probe = TESTS / "tmp/arc-probe" / build.name / "probe.exe"
    if not probe.is_file():
        raise FileNotFoundError(f"run test/backend/arc/build_probe.cmd {build.name} first")
    checks = [
        ("units", [probe, "--self-test"]),
        ("lifetime", [sys.executable, tests / "run.py", "--bin", build, "--probe",
                      "--modes", "default", "2-linear", "--out", out / "lifetime",
                      "--jobs", str(jobs)]),
        ("conditions", [sys.executable, tests / "conditions.py", "--bin", build,
                        "--out", out / "conditions"]),
        ("closure-compile", [build / "dumlet.exe", "--verify-ir", "-I", TESTS / "lib",
                             tests / "calls/call_closure_receiver.dum", "-o", out / "closure.vm"]),
        ("closure-off", [build / "dvm.exe", out / "closure.vm"]),
    ]
    for name, command in checks:
        result = run(out, name, command, timeout=900)
        save(out / (name + ".json"), result)
        if (result["error"] or result["exitCode"]
                or name == "units" and result["stdout"].strip() != "ARC_VM_OK"
                or name == "closure-off" and result["stdout"] != "V12E0"):
            raise RuntimeError(f"{build.name} ARC {name} failed, see {out}")
    print(build.name, "ARC lifetime, heap, VM and conditions OK", flush=True)


def frontend(build, out, snapshots):
    out.mkdir(parents=True)
    for name, count in [("lexer", 6), ("parser", 21), ("execution", 9), ("driver", 7),
                        ("snapshots", None)]:
        args = [sys.executable, TESTS / "frontend" / (f"{name}_test.py" if count else f"{name}.py"),
                build / "dumlet.exe"]
        if not count:
            args.extend([out / "snapshots", "--reference", snapshots, "--jobs", "2"])
        proc = subprocess.run(args, cwd=ROOT, capture_output=True, timeout=900)
        (out / f"{name}.stdout").write_bytes(proc.stdout)
        (out / f"{name}.stderr").write_bytes(proc.stderr)
        if proc.returncode or count and (f"Ran {count} tests".encode() not in proc.stderr
                                         or not proc.stderr.rstrip().endswith(b"OK")):
            print(proc.stdout, proc.stderr, flush=True)
            raise RuntimeError(subprocess.list2cmdline(args))
        print(build.name, name, "OK", flush=True)


def optimization_tests(build, out, jobs):
    """Require both the bytecode and runtime evidence for the new O2 passes."""
    expansion.exercise(build, out / "expansion")
    for script in ("semantics", "ssa_matrix"):
        command = [sys.executable, TESTS / "backend" / (script + ".py"),
                   "--bin", build, "--out", out / script]
        if script == "ssa_matrix":
            command.extend(["--jobs", str(jobs)])
        result = run(out, script, command, timeout=1200)
        if result["error"] or result["exitCode"]:
            raise RuntimeError(result)
        print(build.name, result["stdout"].strip().splitlines()[-1], flush=True)


def matrix(build, out, baseline, modes, jobs, snapshots=None):
    start = time.monotonic()
    ancestor_calls.check(build, out / "ancestor_calls", modes, jobs)
    arc(build, out / "arc", jobs)
    grammar = [sys.executable, TESTS / "grammar/run.py", build / "dumlet.exe"]
    proc = subprocess.run(grammar, cwd=ROOT, capture_output=True, timeout=900)
    (out / "grammar.stdout").write_bytes(proc.stdout)
    (out / "grammar.stderr").write_bytes(proc.stderr)
    if proc.returncode:
        print(proc.stderr.decode(errors="replace"), flush=True)
        raise RuntimeError(subprocess.list2cmdline(grammar))
    print(proc.stdout.decode(), flush=True)
    operators = [sys.executable, TESTS / "backend/operators.py", "--bin", build,
                 "--jobs", str(jobs), "--out", out / "operators", "--modes", *modes]
    proc = subprocess.run(operators, cwd=ROOT, capture_output=True, timeout=900)
    (out / "operators.stdout").write_bytes(proc.stdout)
    (out / "operators.stderr").write_bytes(proc.stderr)
    if proc.returncode:
        print(proc.stderr.decode(errors="replace"), flush=True)
        raise RuntimeError(subprocess.list2cmdline(operators))
    print(proc.stdout.decode(), flush=True)
    if snapshots:
        frontend(build, out / "frontend", snapshots)
    integration.debug(build, out / "debug")
    integration.options(build, out / "options")
    print(build.name, "debugger and options OK", flush=True)
    sources = sorted(TESTS.glob("*.dum"))
    if len(sources) != 159 or len(list(baseline.glob("*/result.json"))) != 159:
        raise ValueError("need all 159 sources and baseline results")
    generated = generate.fixtures(out / "generated", 704, 4, 8)
    extra = integration.fixtures(out / "abi") + list(generated)
    results = {}
    for mode in modes:
        folder = out / "dvm" / mode
        special = out / "extra" / mode
        collect(build, folder, sources, "dvm", mode, jobs)
        checks = {"baseline": compare(folder, baseline)}
        # Compare optimized modes against both the stack path and the
        # preceding transformation on the same allocation path when present.
        if mode != "default":
            level, allocator = mode.split("-")
            previous = {"ssa": "0", "1": "ssa", "2": "1"}.get(level)
            for candidate in dict.fromkeys(["0-stack", f"{previous}-{allocator}"]):
                ref = folder.parent / candidate
                if candidate != mode and ref.exists():
                    checks[candidate] = compare(folder, ref, summary=f"against-{candidate}.json")
        collect(build, special, extra, "dvm", mode, jobs, dump=True)
        checks["extra"] = compare(special)
        results[mode] = checks
        save(out / "matrix.json", results)
        print(build.name, mode, "elapsed seconds", round(time.monotonic() - start, 2), flush=True)
        for source, state in generated.items():
            if source.name in checks["extra"]["changed"]:
                result = json.loads((special / source.name / "result.json").read_bytes())
                generate.shrink(build, out / "reduced" / mode / source.name,
                                source, mode, result, *state)
    if any(mode.startswith("2-") for mode in modes):
        optimization_tests(build, out, jobs)
    return any(check["changed"] for row in results.values() for check in row.values())


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--bin", type=Path, required=True, nargs="+")
    parser.add_argument("--baseline", type=Path, required=True,
                        help="root containing <configuration>/<backend>/<mode> from compare.py")
    parser.add_argument("--reference", default="legacy/original",
                        help="relative backend/mode directory below each reference configuration")
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--snapshots", type=Path, help="also run 43 tests and compare syntax snapshots")
    parser.add_argument("--jobs", type=int, default=4)
    parser.add_argument("--modes", choices=integration.MODES, nargs="+", default=integration.MODES)
    args = parser.parse_args()
    error = False
    for binary in args.bin:
        build = binary.resolve()
        out = args.out.resolve() / build.name
        out.mkdir(parents=True)
        baseline = args.baseline.resolve() / build.name / args.reference
        error |= matrix(build, out, baseline, args.modes, args.jobs, args.snapshots)
    return int(error)


if __name__ == "__main__":
    raise SystemExit(main())
