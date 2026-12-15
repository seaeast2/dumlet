"""Measure compilation, DVM load and two runs in the same native host process."""
import argparse
import subprocess
from pathlib import Path

from acceptance import FIXTURES
from bench import distribution, invoke, metadata, profile, workloads
from compare import ROOT, digest, mode_flags, save


def run_host(host, vm, arc, expected):
    result = subprocess.run([host, vm, "--bench-arc" if arc else "--bench"],
                            capture_output=True, timeout=60, check=True, text=True)
    if result.stdout != expected * 2 + "\n":
        raise ValueError((vm, result.stdout, result.stderr))
    events = [line.split() for line in result.stderr.splitlines()]
    if [e[:-1] for e in events] != [["load", "1"], ["run", "1", "1"], ["run", "1", "2"]]:
        raise ValueError(result.stderr)
    return [float(e[-1]) for e in events]


def cases():
    for name, source, expected, flags in workloads():
        if name in ("integer", "self_assign"):
            yield name, source, expected, flags
    path = FIXTURES / "cross/loop_checksum_zero_even_odd.dum"
    yield "checksum", path.read_text(encoding="utf-8"), "0;-10000;10000;", []


def measure(folder, source, expected, flags, samples, warmup, build, host, probe):
    folder.mkdir()
    path = folder / "input.dum"
    path.write_bytes(source.encode())
    modes = ["0-stack", "2-linear"]
    commands, results = {}, {}
    for mode in modes:
        base = folder / mode
        vm = base.with_suffix(".vm")
        dump = folder / (mode + "-ir")
        opts = [x for x in mode_flags("dvm", mode) if x != "--verify-ir"]
        cmd = [build / "dl.exe", *opts, *flags, path, "-o", base]
        commands[mode] = cmd, vm
        invoke([*cmd, "--verify-ir", f"--dump-ir={dump}"])
        execute = [build / "dvm.exe", *(["-r"] if "-r" in flags else []), vm]
        invoke(execute, expected)
        result = metadata(vm, dump)
        result.update(profile(probe, execute, expected))
        result.update(sourceHash=digest(path), vmHash=digest(vm), expected=expected,
                      command=list(map(str, cmd)), timesMs=[])
        results[mode] = result
    for i in range(warmup + samples):
        for mode in modes[::1 if i % 2 == 0 else -1]:
            cmd, vm = commands[mode]
            vm.unlink()
            elapsed = invoke(cmd)
            if digest(vm) != results[mode]["vmHash"]:
                raise ValueError(f"timed bytecode differs from verified file: {vm}")
            times = [elapsed, *run_host(host, vm, "-r" in flags, expected)]
            if i >= warmup:
                results[mode]["timesMs"].append(times)
    for mode, result in results.items():
        result["summaryMs"] = {}
        for i, key in enumerate(("compile", "load", "first", "repeat")):
            values = [row[i] for row in result["timesMs"]]
            baseline = [row[i] for row in results[modes[0]]["timesMs"]]
            result["summaryMs"][key] = distribution(values, baseline)
        print(folder.name, mode, {k: (round(v["median"], 4), round(v["p95"], 4))
                                  for k, v in result["summaryMs"].items()}, flush=True)
    return results


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--samples", type=int, default=30)
    parser.add_argument("--warmup", type=int, default=3)
    args = parser.parse_args()
    if args.samples < 1 or args.warmup < 0:
        parser.error("need positive sample count and non-negative warmup")
    out = args.out.resolve()
    out.mkdir(parents=True)
    build = ROOT / "x64Release"
    host = ROOT / "test/tmp/host/x64Release/host.exe"
    probe = ROOT / "test/tmp/arc-probe/x64Release/probe.exe"
    tools = [host, probe, build / "dl.exe", build / "dumlet.exe", build / "dvm.exe",
             build / "dvm_ffi.dll"]
    for exe in (host, probe):
        if digest(exe.with_name("dvm_ffi.dll")) != digest(build / "dvm_ffi.dll"):
            raise ValueError(f"stale DLL next to {exe}")
    report = dict(samples=args.samples, warmup=args.warmup, cases={},
                  tools={p.name: digest(p) for p in tools})
    for name, source, expected, flags in cases():
        report["cases"][name] = measure(out / name, source, expected, flags, args.samples,
                                        args.warmup, build, host, probe)
        save(out / "report.json", report)
