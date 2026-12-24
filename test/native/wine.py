"""Run PE64 Dumlet tools under Wine, cross-link their C output with MinGW, then execute the generated PE64 tests."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import subprocess
import tempfile

from cases import ARRAY, INIT, SYNC

ROOT = Path(__file__).resolve().parents[2]


def win(path):
    # Run Wine from ROOT. Use the same drive mapping it uses for that directory.
    return os.path.relpath(path, ROOT).replace("/", "\\")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--bin", type=Path, default=ROOT/"out/native-c/mingw")
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--wine", default=os.getenv("WINELOADER", "wine"))
    parser.add_argument("--cc", default="x86_64-w64-mingw32-gcc-posix")
    parser.add_argument("--cxx", default="x86_64-w64-mingw32-g++-posix")
    args = parser.parse_args()
    args.out.mkdir(parents=True, exist_ok=True)
    work = Path(tempfile.mkdtemp(prefix="wine-", dir=args.out.resolve()))
    print(work, flush=True)
    dl = args.bin.resolve()/"dl.exe"
    compiler = args.bin.resolve()/"dumlet.exe"

    def run(*cmd):
        result = subprocess.run(list(map(str,cmd)), cwd=ROOT, timeout=90, capture_output=True)
        record = dict(cmd=cmd, rc=result.returncode, out=result.stdout.decode(errors="replace"),
                      err=result.stderr.decode(errors="replace"))
        with (work/"commands.jsonl").open("a") as f:
            print(json.dumps(record, default=str), file=f)
        result.check_returncode()
        return result

    def build(name, source, host, *, flags=(), asynchronous=False):
        target = work/name
        obj, exe = target.with_suffix(".obj"), target.with_suffix(".exe")
        run(args.wine, dl, "--backend=native-c", "--opt=2", "--verify-ir", *flags,
            win(source), "-o", win(target))
        run(args.cc, "-std=c11", "-O2", "-ffp-contract=off", "-Idvm", "-c", target.with_suffix(".c"), "-o", obj)
        cpp = host.endswith(".cpp")
        run(args.cxx if cpp else args.cc, "-std=c++17" if cpp else "-std=c11",
            "-O2", "-ffp-contract=off", "-static", "-Idvm", obj, host,
            *(["dvm/dvm_task.c"] if asynchronous else []), "-lm", "-o", exe)
        return exe

    run(args.wine, "--version")
    run(args.cc, "--version")
    run(args.cxx, "--version")
    run(args.wine, compiler, "--help")
    for name in ("integer", "motion", "primes", "fib", "array"):
        source, answer, _, _ = (ARRAY if name == "array" else SYNC)[name]
        exe = build(name, source, "test/native/host.c")
        result = run(args.wine, exe, "once")
        stats = json.loads(result.stderr.split(b"DN_REPORT ", 1)[1])
        if stats["result"] != answer or stats["live"]:
            raise AssertionError((name, stats))
        print(name, answer, flush=True)
    exe = build("array CLI", "test/arr_01.dum", "dvm/native/cli.c")
    if run(args.wine, exe).stdout != b"100":
        raise AssertionError("CLI output")
    exe = build("attack", "test/async/ok/attack_pair.dum", "test/async/native/host.c", asynchronous=True)
    result = run(args.wine, exe, win("test/async/traces/attack_pair.clock"), "ok")
    if result.stdout != b"220" or len(result.stderr.splitlines()) != 31:
        raise AssertionError("async output or trace")
    exe = build("managed", "test/async/extended/array.dum", "test/async/native/host.c",
                flags=["-r", "-I", win("test/lib")], asynchronous=True)
    if run(args.wine, exe, win("test/async/traces/default.clock"), "ok").stdout != b"18":
        raise AssertionError("managed array")
    init = work/"init.dum"
    init.write_text(INIT)
    exe = build("cpp", init, "test/native/instance.cpp", flags=["-c"])
    run(args.wine, exe, "init_once")
    hashes = {str(p): hashlib.sha256(p.read_bytes()).hexdigest()
              for p in [*work.glob("*.exe"), *work.glob("*.c"), compiler, dl]}
    (work/"summary.json").write_text(json.dumps(dict(passed=9, sha256=hashes), indent=2))
    print("Wine PE64: 9 passed")


if __name__ == "__main__":
    main()
