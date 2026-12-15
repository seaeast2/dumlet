"""Compare += with StringBuilder on identical x64 Release UTF-8 workloads."""
import argparse
import math
from pathlib import Path
import statistics
import subprocess
import time

from run import IMPORTS, ROOT, audit, capture, digest, save


def program(count, unit, builder, arc):
    prefix = "import refcnt;\n" if arc else ""
    flags = "-r" if arc else ""
    prefix += "import StringBuilder;\n" if builder else ""
    start = "local StringBuilder b = new StringBuilder();" if builder else 'string s = "";'
    append = "b.Append(unit);" if builder else "s += unit;"
    result = "b.ToString()" if builder else "s"
    return f"""{prefix}void printf(string fmt, string result);
int main() {{
    string unit = "{unit}";
    {start}
    for (int i = 0; i < {count}; i++) {append}
    printf("%s", {result});
    return 0;
}}
/* >>>{unit * count}<<<
@>> {IMPORTS} {flags} @<<
>>@ {flags} <<@ */
"""


def prepare(out, build, probe):
    cases = {}
    for arc in (False, True):
        for encoding, unit in (("ascii", "x"), ("korean", "한")):
            for count in (10, 100, 1000):
                for builder in (False, True):
                    name = f"{'arc' if arc else 'manual'}-{encoding}-{count}-{'builder' if builder else 'concat'}"
                    src = out / (name + ".dum")
                    src.write_text(program(count, unit, builder, arc), encoding="utf-8")
                    record = capture(build, out / name, src, "dvm", "2-linear")
                    if record["stage"] != "passed":
                        raise ValueError(f"{name}: {record['stage']}")
                    strings, heap, errors = audit(probe, out / name, record)
                    if errors or not strings["alloc"]:
                        raise ValueError((name, strings, errors))
                    n = len(unit.encode()) * count
                    copies = len(unit.encode()) * (count * (count + 1) // 2 - 1)
                    if not builder and strings["copiedBytes"] != copies:
                        raise ValueError(f"{name}: incorrect concatenation copy count")
                    if builder and strings["copiedBytes"] > 4 * n:
                        raise ValueError(f"{name}: geometric growth bound exceeded")
                    cases[name] = dict(argv=record["execute"]["argv"], output=unit * count, bytes=n,
                                       strings=strings, objects=heap, timesMs=[],
                                       source=digest(src), vm=digest(out / name / "out.vm"))
    return cases


def measure(args):
    out = args.out.resolve()
    out.mkdir(exist_ok=False, parents=True)
    build = ROOT / "x64Release"
    probe = ROOT / "test/tmp/arc-probe/x64Release/probe.exe"
    cases = prepare(out, build, probe)
    order = list(cases.values())
    for i in range(args.warmup + args.samples):
        start = i % len(order)
        for case in order[start:] + order[:start]:
            t0 = time.perf_counter()
            proc = subprocess.run(case["argv"], cwd=ROOT, capture_output=True, timeout=30)
            elapsed = (time.perf_counter() - t0) * 1000
            if proc.returncode or proc.stdout != case["output"].encode("utf-8"):
                raise ValueError((proc.args, proc.returncode, proc.stdout, proc.stderr))
            if i >= args.warmup:
                case["timesMs"].append(elapsed)
    for name, case in cases.items():
        times = sorted(case["timesMs"])
        case["medianMs"] = statistics.median(times)
        case["p95Ms"] = times[math.ceil(0.95 * args.samples)-1]
        s = case["strings"]
        print(name, s["alloc"], s["copiedBytes"], s["peakBytes"],
              f"{case['medianMs']:.3f}", f"{case['p95Ms']:.3f}")
    tools = [build / n for n in ("dl.exe", "dumlet.exe", "dvm.exe", "dvm_ffi.dll")] + [probe]
    save(out / "summary.json", dict(samples=args.samples, warmup=args.warmup, results=cases,
         tools={str(p): digest(p) for p in tools}, builder=digest(ROOT / "stdlib/text/StringBuilder.dum")))


if __name__ == "__main__":
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--out", required=True, type=Path)
    ap.add_argument("--samples", type=int, default=30)
    ap.add_argument("--warmup", type=int, default=3)
    args = ap.parse_args()
    if args.samples < 1 or args.warmup < 0:
        ap.error("expected samples >= 1 and warmup >= 0")
    measure(args)
