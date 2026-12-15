"""Measure two List<int> growth policies with the same x64 Release driver and VM."""
import argparse
import math
from pathlib import Path
import statistics
import subprocess
import sys
import time

from run import IMPORTS
from arc.run import audit
from compare import ROOT, capture, digest, save


def program(size, fixed, arc):
    flags = "-r" if arc else ""
    body = ("import refcnt;\n" if arc else "") + """
import List;
void printf(string fmt, int n);
int main() {
    local List<int> xs = new List<int>();
    int growths = 0;
    int copied = 0;
    for (int i = 0; i < SIZE; i++) {
        int before = xs.GetAllocSize();
        if (i == before) {
            RESERVE
        }
        if (!xs.Add(i)) return 1;
        if (before != xs.GetAllocSize()) {
            growths++;
            copied += i;
        }
    }
    for (int i = 0; i < SIZE; i++) {
        if (xs.GetOr(i, -1) != i) return 2;
    }
    printf("%d ", growths);
    printf("%d ", copied);
    printf("%d", xs.GetAllocSize());
    return 0;
}
"""
    reserve = "if (!xs.Reserve(before + 8)) return 3;" if fixed else "// Automatic doubling in Add."
    body = body.replace("SIZE", str(size)).replace("RESERVE", reserve)
    capacity, count, copied = 8, 0, 0
    while capacity < size:
        copied += capacity
        count += 1
        capacity = capacity + 8 if fixed else capacity * 2
    return (body + f"/* >>>{count} {copied} {capacity}<<<\n"
            f"@>> {IMPORTS} {flags} @<<\n>>@ {flags} <<@ */\n")


def measure(out, probe, samples, warmup):
    cases = {}
    for arc in (False, True):
        for size in (20, 1024):
            for fixed in (True, False):
                name = f"{'arc' if arc else 'manual'}-{size}-{'fixed' if fixed else 'double'}"
                src, folder = out / (name + ".dum"), out / name
                src.write_text(program(size, fixed, arc), encoding="utf-8")
                result = capture(ROOT / "x64Release", folder, src, "dvm", "2-linear")
                if result["stage"] != "passed":
                    raise ValueError(f"{name}: {result['stage']} (see {folder})")
                stats, errors = audit(probe, folder, result, vm_flags=["-r"] if arc else [])
                if errors:
                    raise ValueError((name, errors))
                growths, copied, capacity = map(int, result["stdout"].split())
                cases[name] = dict(argv=result["execute"]["argv"], output=result["stdout"],
                                   growths=growths, copied=copied, capacity=capacity,
                                   heap=stats, vmHash=digest(folder / "out.vm"), timesMs=[])
    order = list(cases.values())
    for i in range(warmup + samples):
        # Rotate the starting case to spread startup and scheduler effects.
        start = i % len(order)
        for case in order[start:] + order[:start]:
            t0 = time.perf_counter()
            proc = subprocess.run(case["argv"], cwd=ROOT, capture_output=True, timeout=30)
            ms = 1000 * (time.perf_counter() - t0)
            if proc.returncode or proc.stdout != case["output"].encode():
                raise ValueError((proc.args, proc.returncode, proc.stdout, proc.stderr))
            if i >= warmup:
                case["timesMs"].append(ms)
    for name, case in cases.items():
        times = sorted(case["timesMs"])
        case["medianMs"] = statistics.median(times)
        case["p95Ms"] = times[math.ceil(0.95 * samples) - 1]
        print(name, case["output"], case["heap"]["peak"],
              f"{case['medianMs']:.3f}", f"{case['p95Ms']:.3f}")
    tools = [ROOT / "x64Release" / name for name in ("dl.exe", "dumlet.exe", "dvm.exe")]
    save(out / "summary.json", dict(samples=samples, warmup=warmup, results=cases,
         tools={str(p): digest(p) for p in tools + [probe]},
         modules={p.name: digest(p) for p in (ROOT / "stdlib/collections").glob("*.dum")}))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--probe", type=Path, default=ROOT / "test/tmp/arc-probe/x64Release/probe.exe")
    parser.add_argument("--samples", type=int, default=30)
    parser.add_argument("--warmup", type=int, default=3)
    args = parser.parse_args()
    if args.samples < 1 or args.warmup < 0:
        parser.error("samples must be positive and warmup non-negative")
    args.out.mkdir(parents=True, exist_ok=False)
    measure(args.out.resolve(), args.probe.resolve(), args.samples, args.warmup)
