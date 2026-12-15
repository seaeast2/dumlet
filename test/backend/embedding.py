"""Compile and exercise ffi_repeat on a native client of dvm.lib."""
import argparse
import subprocess
import sys
from pathlib import Path

from acceptance import FIXTURES
from compare import ROOT, digest, mode_flags, save


def check(build, host, folder, mode):
    folder.mkdir(parents=True)
    source = FIXTURES / "host/ffi_repeat.dum"
    vm = folder / "ffi_repeat.vm"
    subprocess.run([build / "dl.exe", *mode_flags("dvm", mode), "-c", source,
                    "-o", vm.with_suffix("")], cwd=ROOT, check=True, timeout=60)
    result = subprocess.run([host, vm], cwd=ROOT, capture_output=True, timeout=60)
    (folder / "stdout").write_bytes(result.stdout)
    (folder / "events").write_bytes(result.stderr)
    result.check_returncode()
    trials = {}
    for line in result.stderr.decode().splitlines():
        event, instance, *data = line.split()
        trial = trials.setdefault(instance, dict(instance=instance, loads=0, runs=0, callbacks=[]))
        if event == "load":
            trial["loads"] += 1
        elif event == "run":
            trial["runs"] += 1
            if int(data[0]) != trial["runs"]:
                raise ValueError(line)
        elif event == "callback":
            run, name, argument, returned = data
            trial["callbacks"].append(dict(run=int(run), name=name, argument=argument,
                                           returned=int(returned)))
        else:
            raise ValueError(line)
    for trial, line in zip(trials.values(), result.stdout.decode().splitlines(), strict=True):
        trial["stdout"] = line
    tools = [host, host.parent / "dvm_ffi.dll", build / "dl.exe", build / "dumlet.exe"]
    report = dict(host=f"Dumlet C embedding sample {build.name} {digest(host)}",
                  vm_sha256=digest(vm), trials=list(trials.values()), mode=mode,
                  source=digest(source), tools={p.name: digest(p) for p in tools})
    save(folder / "report.json", report)
    subprocess.run([sys.executable, FIXTURES / "verify_host.py", "--vm", vm,
                    "--report", folder / "report.json"], check=True, timeout=30)
    print(build.name, mode, [t["stdout"] for t in trials.values()])


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--bin", type=Path, required=True, nargs="+")
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    for build in args.bin:
        host = ROOT / "test/tmp/host" / build.name / "host.exe"
        for mode in ("0-stack", "2-linear"):
            check(build.resolve(), host, args.out.resolve() / build.name / mode, mode)
