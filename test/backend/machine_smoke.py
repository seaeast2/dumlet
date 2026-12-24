"""Execute hand-built machine IR fixtures with a matching DVM build."""

import argparse
import json
from pathlib import Path
import re
import subprocess
import tempfile


def run(exe, arg):
    command = [str(exe), str(arg)]
    result = subprocess.run(command, capture_output=True, timeout=30, check=False)
    if result.returncode:
        raise RuntimeError(f"{command} exited {result.returncode}, "
                           f"stdout={result.stdout!r}, stderr={result.stderr!r}")
    return result.stdout


def heap_boundary(compiler, probe, directory):
    """Exercise both sides of the 128-block DVM pool with and without stacking."""
    # Six scalar fields + the object header select the larger pool. The
    # loop calls an otherwise promotable leaf, with no intermediate sweep.
    body = """import refcnt;
void printf(string s, int n);
class Wide { int a; int b; int c; int d; int e; int f; }
int leaf(int n) { Wide w = new Wide(); w.a = n + w.f; return w.a; }
int main() {
    int total = 0;
    for (int i = 0; i < COUNT; i++) total += leaf(i);
    printf("%d", total);
    return 0;
}
"""
    lib = Path(__file__).resolve().parents[1] / "lib"
    for count in (128, 129):
        source = directory / f"pool-{count}.dum"
        source.write_text(body.replace("COUNT", str(count)), encoding="utf-8")
        for mode in ("stack", "linear"):
            for enabled in (False, True):
                vm = directory / f"pool-{count}-{mode}-{enabled}.vm"
                flags = [] if enabled else ["--disable-pass=stack-objects"]
                subprocess.run([compiler, "-r", "-I", lib, "--opt=2", "--verify-ir",
                                f"--regalloc={mode}", *flags, source, "-o", vm],
                               check=True, timeout=15)
                error = ["--expect-error", "VM heap exhausted"] if count == 129 else []
                result = subprocess.run([probe, *error, "-r", vm], capture_output=True, timeout=30)
                heaps = re.findall(rb"^ARC_HEAP (\{[^\r\n]+\})\r?$", result.stderr, re.M)
                expected = dict(alloc=128, free=0 if error else 128, peak=128,
                                live=128 if error else 0, invalid=0)
                if (result.returncode != (71 if error else 0) or
                        result.stdout != (b"" if error else b"8128") or
                        (error and b"DVM_EXPECTED_ERROR VM heap exhausted" not in result.stderr) or
                        len(heaps) != 1 or json.loads(heaps[0]) != expected):
                    raise AssertionError(f"{vm.name}: {result}")
        print("heap boundary", count, "passed")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--bin", type=Path, required=True, help="directory containing dvm or dvm.exe")
    parser.add_argument("--tests", type=Path, required=True, help="path to matching machine_tests.exe")
    parser.add_argument("--heap-boundary", type=Path, metavar="PROBE",
                        help="run the explicit exhaustion check with the x64Release ARC probe")
    args = parser.parse_args()
    vm = args.bin.resolve() / "dvm.exe"
    if not vm.exists():
        vm = vm.with_suffix("")
    tests = args.tests.resolve()
    fixtures = {"stack": b"14 3.750000 42 -1 2 1", "linear": b"14 3.750000 42 -1 2 1",
                "labels": b"ok", "object-stack": b"103", "object-linear": b"103"}
    for mode in ("reference", "stack", "linear"):
        fixtures["branch-" + mode] = b"011100010011100101010011011100"
    with tempfile.TemporaryDirectory(prefix="machine ", dir=tests.parent) as directory:
        prefix = Path(directory) / "sample-"
        run(tests, prefix)
        for name, expected in fixtures.items():
            source = Path(f"{prefix}{name}.vm")
            if not source.stat().st_size:
                raise RuntimeError(f"empty fixture {source}")
            actual = run(vm, source)
            if actual != expected:
                raise AssertionError(f"{name}: expected {expected!r}, got {actual!r}")
            print(args.bin, name, actual.decode("ascii"))
        if args.heap_boundary:
            compiler = vm.with_name("dumlet.exe" if vm.suffix else "dumletc")
            heap_boundary(compiler, args.heap_boundary.resolve(), Path(directory))


if __name__ == "__main__":
    main()
