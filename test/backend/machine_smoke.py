"""Execute hand-built machine IR fixtures with a matching DVM build."""

import argparse
from pathlib import Path
import subprocess
import tempfile


def run(exe, arg):
    command = [str(exe), str(arg)]
    result = subprocess.run(command, capture_output=True, timeout=30, check=False)
    if result.returncode:
        raise RuntimeError(f"{command} exited {result.returncode}, "
                           f"stdout={result.stdout!r}, stderr={result.stderr!r}")
    return result.stdout


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--bin", type=Path, required=True, help="directory containing dvm.exe")
    parser.add_argument("--tests", type=Path, required=True, help="path to matching machine_tests.exe")
    args = parser.parse_args()
    vm = args.bin.resolve() / "dvm.exe"
    tests = args.tests.resolve()
    fixtures = {"stack": b"14 3.750000 42 -1 2 1", "linear": b"14 3.750000 42 -1 2 1", "labels": b"ok"}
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


if __name__ == "__main__":
    main()
