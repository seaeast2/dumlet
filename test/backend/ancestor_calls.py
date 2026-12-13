"""Class-qualified ancestor calls: diagnostics, IR, VM, debugger and ARC."""
import argparse
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import re

from compare import ROOT, capture, run
from integration import MODES
from arc.run import audit


HERE = Path(__file__).with_suffix("")
BASE = """class A {
    int value;
    void f(int n) {}
    void mix(int i, float f) {}
    void mix(float f, int i) {}
}
class B extends A { void f(int n) {} }
"""
# The marker identifies the exact offending token, not part of the source.
INVALID = {
    "global": ("void test() { @A.f(1); }", "no instance receiver"),
    "initializer": ("int value = @A.f(1);", "no instance receiver"),
    "self": ("class C extends B { void run() { @C.f(1); } }", "not an ancestor"),
    "unrelated": ("class C { void run() { @A.f(1); } }", "not an ancestor"),
    "descendant": ("class C extends B { void run() { @D.f(1); } } class D extends C {}", "not an ancestor"),
    "interface": ("interface I { void f(int n); } class C extends B implements I { "
                  "void f(int n) { @I.f(1); } }", "cannot qualify with interface"),
    "absent": ("class C extends B { void run() { B.@missing(); } }", "no matching ancestor method B.missing"),
    "arity": ("class C extends B { void run() { B.@f(); } }", "B.f(int)"),
    "ambiguous": ("class C extends B { void run() { B.@mix(1, 2); } }", "ambiguous ancestor call B.mix"),
    "constructor": ("class C extends B { void run() { A.@A(); } }", "no matching ancestor method"),
    "operator": ("class C extends B { void run() { A.operator@+(1); } }", "cannot qualify operator"),
    "field": ("class C extends B { int run() { return @A.value; } }", "A"),
    "shadow": ("class Other {} class C extends B { void run(Other A) { A.@f(1); } }", "f"),
    "super_call": ("class C extends B { void run() { @super.f(1); } }", "super"),
    "super_ctor": ("class C extends B { void run() { @super(); } }", "super"),
}


def reject(build, folder, case):
    name, (marked, diagnostic) = case
    path = folder / name
    path.mkdir(parents=True)
    text = BASE + marked + "\nint main() { return 0; }\n"
    src = path / "bad.dum"
    src.write_text(text.replace("@", ""), encoding="utf-8")
    before = text.split("@")[0].splitlines()
    location = f"bad.dum : {len(before)}:{len(before[-1])} "
    vm = path / "bad.vm"
    proc = run(path, "error", [build / "dumlet.exe", "--verify-ir", src, "-o", vm])
    log = proc["stderr"] + proc["stdout"]
    message = log.partition(location)[2].split("\n", 1)[0]
    if (proc["exitCode"] != 1 or vm.exists() or diagnostic not in message
            or (name == "ambiguous" and not all(sig in message for sig in ("mix(int, float)", "mix(float, int)")))
            or (name == "shadow" and "ancestor" in message)):
        raise AssertionError((name, location, log, proc["exitCode"]))


def debug(build, folder, source):
    ir = (folder / "ir/lowered.txt").read_text(encoding="utf-8")
    for owner in ("A", "B"):
        if not re.search(rf"\bCall {owner}\.hello\.v v\d+ ", ir):
            raise AssertionError((folder, owner, ir))
    if "CallIndirect" not in ir:
        raise AssertionError(("missing virtual call", folder))
    lines = source.read_text(encoding="utf-8").splitlines()
    target = next(n for n, line in enumerate(lines, 1) if 'printf("A")' in line)
    commands = f"b {source.name} {target}\nr\nc\nexit\n".encode()
    result = run(folder, "debug", [build / "ddb.exe", folder / "out.vm"], stdin=commands)
    log = result["stdout"]
    if result["exitCode"] or not all(part in log for part in (
            f"{source.name} line : {target}", "main.i", "C.hello.v", "A.hello.v", "ABC")):
        raise AssertionError((folder, log))


def execute(build, out, source, mode):
    folder = out / mode / source.stem
    result = capture(build, folder, source, "dvm", mode, dump=True)
    if result["stage"] != "passed":
        raise AssertionError((source, mode, result["stage"], result["stdout"], result["stderr"]))
    if "-r" in result["compile"]["argv"]:
        probe = ROOT / "test/tmp/arc-probe" / build.name / "probe.exe"
        stats, errors = audit(probe, folder, result)
        if errors:
            raise AssertionError((folder, errors, stats))
    if source.stem == "dispatch" and not result["debugDisabled"]:
        debug(build, folder, source)


def check(build, out, modes, jobs):
    sources = sorted(HERE.glob("*.dum"))
    if not sources:
        raise AssertionError("missing ancestor call tests")
    with ThreadPoolExecutor(max_workers=jobs) as pool:
        invalid = [pool.submit(reject, build, out / "invalid", case) for case in INVALID.items()]
        runs = [pool.submit(execute, build, out, src, mode) for mode in modes for src in sources]
        for future in invalid + runs:
            future.result()
    print(build.name, len(invalid), "diagnostics,", len(runs), "ancestor calls passed", flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--bin", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--modes", nargs="+", choices=MODES, default=MODES)
    parser.add_argument("--jobs", type=int, default=4)
    args = parser.parse_args()
    check(args.bin.resolve(), args.out.resolve(), args.modes, args.jobs)
