"""Capture a corpus in an empty directory and compare against a saved run."""
import argparse
import hashlib
import json
import re
import subprocess
import sys
import time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from test_core import TESTS, build_tools, compile_command, compiler, get_dl_option, get_dvm_option, player, split_options
from test_core import OUTPUT, REJECT, fixture_flags, read_case, reject_reason


def suite_tools(parser, build, probe, *, dll=False):
    tools = build_tools(build)
    if compiler(build).suffix == ".exe":
        if not probe:
            parser.error("--probe is required for Windows builds")
        if dll:
            tools.append(build / "dvm_ffi.dll")
    if probe:
        probe = probe.resolve()
        tools.append(probe)
    else:
        print("Linux functional tests only. ARC heap probe skipped.", flush=True)
    return probe, tools


def digest(file):
    return hashlib.sha256(file.read_bytes()).hexdigest()


def save(path, data):
    path.write_text(json.dumps(data, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")


def run(folder, stage, args, *, stdin=None, timeout=30):
    """Store raw streams even for a timeout or a process which cannot start."""
    args = list(map(str, args))
    start = time.perf_counter()
    error = None
    try:
        proc = subprocess.run(args, cwd=ROOT, input=stdin, capture_output=True, timeout=timeout)
        output, diagnostic, code = proc.stdout, proc.stderr, proc.returncode
    except subprocess.TimeoutExpired as exc:
        output, diagnostic, code = exc.stdout or b"", exc.stderr or b"", None
        error = "timeout"
    except OSError as exc:
        output, diagnostic, code = b"", str(exc).encode(), None
        error = "launch"
    elapsed = (time.perf_counter() - start) * 1000
    result = dict(argv=args, cwd=str(ROOT), exitCode=code, elapsedMs=elapsed, error=error)
    for stream, raw in (("stdout", output), ("stderr", diagnostic)):
        (folder / f"{stage}.{stream}").write_bytes(raw)
        try:
            result[stream] = raw.decode()
        except UnicodeDecodeError:
            result[stream] = raw.decode("cp949", errors="backslashreplace")
    if stdin is not None:
        (folder / f"{stage}.stdin").write_bytes(stdin)
    return result


def mode_flags(backend, mode):
    if backend == "legacy":
        return []
    if backend != "dvm":
        raise ValueError(f"unknown toolchain {backend}")
    flags = ["--backend=dvm", "--verify-ir"]
    opt, allocator = mode.split("-")
    if opt == "ssa":
        flags.append("--ssa-roundtrip")
        opt = "0"
    flags.extend([f"--opt={opt}", f"--regalloc={allocator}"])
    return flags


def capture(build, folder, source, backend, mode, dump=False):
    folder.mkdir(parents=True, exist_ok=False)
    base = folder / "out"
    flags = mode_flags(backend, mode) if mode != "default" else []
    code = source.read_text(encoding="utf-8-sig")
    match = OUTPUT.search(code)
    reject = read_case(source) if REJECT.search(code) else None
    fixture = split_options(get_dl_option(code))
    # -d only supports the unoptimized stack path. Exercise the same program
    # without debug metadata on optimized paths, and record that distinction.
    release = "-d" in fixture and backend == "dvm" and mode not in ("0-stack", "default")
    if release:
        fixture.remove("-d")
    if dump and backend != "legacy":
        flags.append(f"--dump-ir={folder / 'ir'}")
    result = dict(input=source.name, sourceHash=digest(source), target=build.name,
                  backend=backend, mode=mode, debugDisabled=release,
                  expected=match.group(1) if match else None, artifacts={},
                  compile="not-run", execute="not-run")

    def finish(stage, proc=None):
        result["stage"] = stage
        for key in ("argv", "exitCode", "stdout", "stderr", "elapsedMs"):
            result[key] = proc[key] if proc else None
        save(folder / "result.json", result)
        return result

    if reject:
        options = [f for f in fixture_flags(build, fixture) if f not in ("-c", "-d")]
        parsed = run(folder, "parse", [compiler(build), *options, "--parse-only", source])
        result["parse"] = parsed
        if reject[0] == "parse":
            reason = reject_reason(parsed, base.with_suffix(".vm"), source, reject)
            if reason:
                return finish(reason)
        elif parsed["error"] or parsed["exitCode"]:
            return finish("parse-only-did-not-succeed")
    elif not match:
        return finish("expectation")
    comp = run(folder, "compile", compile_command(build, [*flags, *fixture], source, base))
    result["compile"] = comp
    required = [".vm"]
    if backend != "dvm":
        required.append(".ssa")
    if "-d" in fixture:
        required.append(".obj.json")
    for suffix in (".vm", ".obj.json", ".ssa"):
        path = base.with_suffix(suffix)
        result["artifacts"][suffix] = path.stat().st_size if path.is_file() else None
    if comp["error"]:
        return finish(comp["error"], comp)
    if reject:
        reason = reject_reason(comp, base.with_suffix(".vm"), source, reject)
        if result["artifacts"][".obj.json"] is not None:
            return finish("unexpected-artifact", comp)
        return finish(reason or "passed", comp)
    if comp["exitCode"]:
        if result["artifacts"][".vm"] is not None:
            return finish("partial-vm", comp)
        if backend != "dvm" and result["artifacts"][".ssa"]:
            return finish("external", comp)
        return finish("compile", comp)
    if any(not result["artifacts"][suffix] for suffix in required):
        return finish("artifacts", comp)
    if backend == "dvm" and result["artifacts"][".ssa"] is not None:
        return finish("unexpected-artifact", comp)
    proc = run(folder, "execute", [player(build), *split_options(get_dvm_option(code)), base.with_suffix(".vm")])
    result["execute"] = proc
    if proc["error"] or proc["exitCode"]:
        return finish(proc["error"] or "execute", proc)
    return finish("passed" if proc["stdout"].replace("\r\n", "\n") == result["expected"] else "output", proc)


def normalized(result, key):
    value = result[key]
    if key not in ("stdout", "stderr") or value is None:
        return value
    value = value.replace("\r\n", "\n")
    # Only paths controlled by this runner vary between repeats/builds.
    command = result["compile"]["argv"]
    return value.replace(command[-1], "<out>").replace(str(Path(command[0]).parent),
                                                       "<bin>").replace(result["compile"]["cwd"], "<root>")


def difference(before, after):
    """Successful compilation is compared by runtime behavior, not bytecode text."""
    if after["stage"] in {"timeout", "launch", "artifacts", "partial-vm", "unexpected-artifact"}:
        return after["stage"]
    if before is None:
        return None if after["stage"] == "passed" else after["stage"]
    for key in ("input", "sourceHash", "target", "expected", "stage", "exitCode", "stdout", "stderr"):
        if normalized(before, key) != normalized(after, key):
            return key
    return None


def compare(folder, reference=None, *, summary="summary.json"):
    def load(path, archived=False):
        records = {}
        for f in path.glob("*/result.json"):
            name = f.parent.name
            record = json.loads(f.read_bytes())
            if archived and name.endswith(".cs") and record["input"] == name:
                # Only the old filename and diagnostic locations changed.
                # Keep expected values, source hashes and VM output exact.
                name = name[:-3] + ".dum"
                record["input"] = name
                if record["stage"] in ("compile", "external"):
                    for key in ("stdout", "stderr"):
                        if record[key]:
                            record[key] = re.sub(r"\.cs(?=\s*:\s*\d+:)", ".dum", record[key])
            if name in records:
                raise ValueError(f"duplicate result for {name}")
            records[name] = record
        return records
    current = load(folder)
    baseline = load(reference, archived=True) if reference else {}
    if not current or reference and not baseline:
        raise ValueError("no results discovered")
    changed, intentional, failed = {}, {}, {}
    for name in sorted(current.keys() | baseline.keys()):
        new, old = current.get(name), baseline.get(name)
        if new is None or reference and not old:
            changed[name] = "missing"
            print(name, "missing case in", folder if new is None else reference)
            continue
        if new["stage"] != "passed":
            failed[name] = new["stage"]
        key = difference(old, new)
        if key:
            # ARC now releases the five array elements at main's exit.
            # Only accept the original empty output becoming exactly 01234.
            if (name == "refcnt_08.dum" and key == "stage" and old
                    and old["stage"] == "output" and old["stdout"] == ""
                    and new["stage"] == "passed" and new["stdout"] == "01234"
                    and old["exitCode"] == new["exitCode"] == 0
                    and old["stderr"] == new["stderr"] == ""
                    and old["sourceHash"] == new["sourceHash"] and old["target"] == new["target"]):
                intentional[name] = "release ARC array elements"
                continue
            # The invalid float return used to reach the external backend.
            # Require a normal compiler rejection at the original expression.
            if (name == "return_01.dum" and old and old["stage"] == "external"
                    and new["stage"] == "compile" and new["exitCode"] in range(1, 256)
                    and old["sourceHash"] == new["sourceHash"] and old["target"] == new["target"]
                    and re.search(r"return_01\.dum\s*:\s*10:", new["stderr"] + new["stdout"])):
                intentional[name] = "earlier invalid return diagnostic"
                continue
            changed[name] = key
            print(name, new["stage"], key, repr(new[key])[:250] if key in new else "",
                  subprocess.list2cmdline(new["argv"] or []), flush=True)
    report = dict(count=len(current), passed=len(current) - len(failed), failed=failed,
                  changed=changed, intentional=intentional, reference=str(reference) if reference else None)
    save(folder / summary, report)
    print(folder, report["passed"], "passed,", len(failed), "failed,",
          len(changed), "unexpected,", len(intentional), "intentional changes", flush=True)
    return report


def collect(build, out, sources, backend, mode, jobs, dump=False):
    if not sources or jobs <= 0:
        raise ValueError("expected input files and a positive job count")
    out.mkdir(parents=True, exist_ok=False)
    tools = {p.name: digest(p) for p in build.iterdir() if p.name in ("dumletc", "dvm", "dl") or p.suffix in (".dll", ".exe")}
    manifest = dict(build=str(build), tools=tools, cwd=str(ROOT), command=sys.argv,
                    sources={p.name: digest(p) for p in sources})
    manifest["libraries"] = {
        str(p.relative_to(TESTS)): digest(p) for directory in TESTS.iterdir()
        if directory.is_dir() and directory.name not in ("tmp", "backend", "frontend", "grammar", "stdlib", "string", "reflection")
        for p in directory.rglob("*.dum")
    }
    save(out / "manifest.json", manifest)
    with ThreadPoolExecutor(jobs) as pool:
        list(pool.map(lambda path: capture(build, out / path.name, path, backend, mode, dump), sources))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--bin", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--baseline", type=Path)
    parser.add_argument("--backend", choices=["legacy", "dvm"], default="dvm",
                        help="use legacy only with an archived pre-cutover build")
    parser.add_argument("--opt", choices=["0", "1", "2", "ssa"], default="0")
    parser.add_argument("--regalloc", choices=["stack", "linear"], default="stack")
    parser.add_argument("--repeat", type=int, default=1)
    parser.add_argument("--jobs", type=int, default=4)
    parser.add_argument("--dump", action="store_true")
    parser.add_argument("--fixtures", type=Path, default=TESTS)
    args = parser.parse_args()
    if args.repeat < 1:
        parser.error("expected a positive repeat count")
    build = args.bin.resolve()
    mode = f"{args.opt}-{args.regalloc}" if args.backend == "dvm" else "original"
    sources = sorted(args.fixtures.resolve().glob("*.dum"))
    error = False
    reference = args.baseline
    if reference and (reference / "legacy" / "original").is_dir():
        reference = reference / "legacy" / "original"
    for number in range(args.repeat):
        run_dir = args.out.resolve()
        if args.repeat > 1:
            run_dir /= str(number)
        folder = run_dir / build.name / args.backend / mode
        collect(build, folder, sources, args.backend, mode, args.jobs, args.dump)
        error |= bool(compare(folder, reference)["changed"])
        reference = reference or folder
    return int(error)


if __name__ == "__main__":
    raise SystemExit(main())
