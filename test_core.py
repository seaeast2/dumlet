"""Run dumlet fixtures against one build, with a separate directory per comparison."""
import argparse
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import re
import subprocess

ROOT = Path(__file__).resolve().parent
TESTS = ROOT / "test"


def get_dl_option(contents):
    match = re.search(r"@>>\s*(.*?)\s*@<<", contents, re.DOTALL)
    return match.group(1) if match else ""


def get_dvm_option(contents):
    match = re.search(r">>@\s*(.*?)\s*<<@", contents, re.DOTALL)
    return match.group(1) if match else ""


def invoke(command):
    result = subprocess.run(command, cwd=ROOT, capture_output=True, timeout=60)
    if result.returncode:
        message = (result.stderr or result.stdout).strip()
        try:
            detail = message.decode("utf-8")
        except UnicodeDecodeError:
            detail = message.decode("cp949", errors="replace")
        raise RuntimeError(f"{command[0].name} exited {result.returncode}\n{detail}")
    return result.stdout.decode("utf-8", errors="replace")


def run_test(build, source, output):
    """Return the failure reason, or None for a successful VM run."""
    try:
        contents = source.read_text(encoding="utf-8-sig")
        expected = re.search(r">>>\s*(.*?)\s*<<<", contents, re.DOTALL)
        if not expected:
            return "missing >>> ... <<< expectation"
        base = output / source.name
        ssa, vm, obj = (output / (source.name + suffix) for suffix in (".ssa", ".vm", ".obj.json"))
        for path in (ssa, vm, obj):
            path.unlink(missing_ok=True)
        flags = get_dl_option(contents).split()
        invoke([build / "dl.exe", *flags, source, "-o", base])
        for path in ([ssa, vm, obj] if "-d" in flags else [ssa, vm]):
            if not path.is_file() or not path.stat().st_size:
                return f"missing or empty output {path.name}"
        actual = invoke([build / "dvm.exe", *get_dvm_option(contents).split(), vm])
        if actual != expected.group(1):
            return f"expected {expected.group(1)!r}, got {actual!r}"
    except (OSError, RuntimeError, subprocess.TimeoutExpired, UnicodeError) as error:
        return str(error)
    return None


def main(single=False):
    parser = argparse.ArgumentParser()
    parser.add_argument("build", type=Path, help="directory containing dl.exe and dvm.exe")
    if single:
        parser.add_argument("filename", help="one file in test/")
    else:
        parser.add_argument("--jobs", type=int, default=1)
    parser.add_argument("--output-dir", type=Path, help="directory for SSA, VM, debug files and test_log.txt")
    args = parser.parse_args()
    build = args.build.resolve()
    for name in ("dl.exe", "dumlet.exe", "qbe.exe", "dvm.exe", "dvm_ffi.dll"):
        if not (build / name).is_file():
            parser.error(f"cannot find {build / name}")
    output = (args.output_dir or TESTS / "tmp").resolve()
    output.mkdir(parents=True, exist_ok=True)
    if single:
        sources = [TESTS / args.filename]
        if not sources[0].is_file():
            parser.error(f"cannot find {sources[0]}")
    else:
        sources = sorted(TESTS.glob("*.cs"))
        if not sources or args.jobs < 1:
            parser.error("need at least one test and a positive job count")

    failed = []
    with ThreadPoolExecutor(max_workers=1 if single else args.jobs) as pool:
        for source, error in zip(sources, pool.map(lambda p: run_test(build, p, output), sources)):
            if error is None:
                print("[SUCCESS]", source.name)
            else:
                failed.append(source.name)
                print("[FAIL]", source.name, error)
    print(f"{len(sources) - len(failed)} passed, {len(failed)} failed")
    if not single:
        log = (output if args.output_dir else ROOT) / "test_log.txt"
        log.write_text("Failed tests\n" + "".join(name + "\n" for name in failed), encoding="utf-8")
    return int(bool(failed))
