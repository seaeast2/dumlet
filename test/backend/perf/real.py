"""Measure Linux embedded workloads with the baseline and candidate toolchains."""
import argparse
import hashlib
import json
import math
import os
import platform
import random
import shlex
import statistics
import subprocess
from itertools import accumulate
from pathlib import Path

HERE = Path(__file__).resolve().parent / "real"
SCORE = str(sum(accumulate(i & 7 for i in range(4096))))
# API selection, calls per instance, final output and task creations (including waits).
CASES = {
    "arc": (1, 1, f"{sum(range(1024))}/1024", 1),
    "string": (0, 1, "눈" * 512, 0),
    "method": (0, 1, SCORE, 0),
    "closure": (0, 1, SCORE, 0),
    "resume": (0, 65, str(sum((key+j) & 31 for key in range(1, 65) for j in range(127))), 0),
    "tick": (1, 17, "".join(f"{i+sum(range(16))} " for i in range(128)), 1+128+128*16),
}
MODES = {"default": [], "opt": ["--opt=2", "--regalloc=linear"]}
SEED = 20261224


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def run(folder, command):
    with (folder / "commands.log").open("ab") as f:
        f.write((shlex.join(map(str, command)) + "\n").encode())
        f.flush()
        return subprocess.run(command, stdout=subprocess.PIPE, stderr=f, timeout=120, check=True).stdout


def audit(folder, cmd, expected, case):
    log = folder / (case + ".probe")
    with (folder / "commands.log").open("a") as commands, log.open("wb") as f:
        print(shlex.join(map(str, cmd)), file=commands)
        output = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=f, timeout=30, check=True).stdout
    if output != expected.encode():
        raise ValueError((case, output, expected))
    stats = {}
    for line in log.read_text().splitlines():
        key, _, data = line.partition(" ")
        if key in ("ARC_HEAP", "STRING_HEAP", "DVM_COUNTS"):
            stats[key] = json.loads(data)
    for kind, live in (("ARC_HEAP", "live"), ("STRING_HEAP", "liveBytes")):
        row = stats[kind]
        if row["alloc"] != row["free"] or row[live] or row["invalid"]:
            raise RuntimeError((case, kind, row))
    if case == "arc" and stats["ARC_HEAP"]["alloc"] != 1024:
        raise RuntimeError("ARC fixture no longer exercises the expected heap allocations")
    if case == "string" and not stats["STRING_HEAP"]["alloc"]:
        raise RuntimeError("No dynamic strings allocated")
    if case in ("method", "closure") and stats["DVM_COUNTS"]["indirectCalls"] < 4096:
        raise RuntimeError(f"{case}: intended indirect call loop missing")
    return stats


def prepare(args, label, root, work):
    compiler = root / "out/dumletc"
    probe = root / "out/arc-probe"
    host = work / "host"
    build = ["make", "-s", "-C", root, "-f", HERE / "build.mk"]
    run(work, [*build, f"OUT={host}"])
    check = args.sanitize and label == "candidate"
    if check:
        run(work, [*build, f"OUT={work/'alignment'}", "check-alignment"])
        run(work, [*build, f"OUT={work/'asan'}",
                   "EXTRA=-O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -no-pie"])
    meta = {"root": str(root), "files": {p.name: sha(p) for p in [compiler, probe, host]}, "cases": {}}
    clock = work / "frames.clock"
    clock.write_text("".join(f"{i} {16*i}\n" for i in range(17)))
    for mode in args.modes:
        folder = work / mode
        folder.mkdir()
        for case, (tick, calls, expected, _) in CASES.items():
            vm = folder / f"{case}.vm"
            arc = ["-r"] if case == "arc" else []
            flags = MODES[mode].copy()
            if label == "candidate" and mode == "opt":
                flags += ["--disable-pass=" + name for name in args.disable_pass]
            run(folder, [compiler, "--backend=dvm", "--verify-ir", *flags, *arc, "-I", root / "test/lib",
                         "-o", vm, HERE / f"{case}.dum"])
            if vm.read_bytes().startswith(b"!async_v1\n") != bool(tick):
                raise ValueError(f"{vm}: unexpected entry point")
            artifact = {"sha256": sha(vm), "bytes": vm.stat().st_size}
            if case != "resume":  # Only the embedded host provides the suspending FFI.
                artifact["audit"] = audit(folder, [probe, "--counts", *arc, f"--async-clock={clock}", vm],
                                          expected, case)
            if check:
                run(folder, [work / "asan", vm, str(tick), str(calls), expected, "0", "2"])
            meta["cases"][mode + "/" + case] = artifact
    return meta


def measure(work, runtime, mode, case, warmup, trials):
    tick, calls, expected, tasks = CASES[case]
    out = run(work, [runtime / "host", work / mode / f"{case}.vm", str(tick), str(calls), expected,
                     str(warmup), str(trials)]).splitlines()
    if len(out) != trials + 1:
        raise ValueError(f"{case}: incomplete measurement")
    samples = []
    for line in out[:-1]:
        created, peak_tasks, peak_bytes, *values = map(int, line.split())
        if len(values) != 2*calls or min(values) < 1 or created != tasks:
            raise ValueError((case, line))
        samples.append(dict(ns=values[::2], steps=values[1::2], created=created,
                            peak_tasks=peak_tasks, peak_frame_bytes=peak_bytes))
    return dict(samples=samples, peak_rss_kib=int(out[-1]))


def p95(values):
    return sorted(values)[math.ceil(len(values)*0.95)-1]


def summarize(records):
    samples = [sample for row in records for sample in row["samples"]]
    calls = [v for sample in samples for v in sample["ns"]]
    totals = [sum(sample["ns"]) for sample in samples]
    steps = {tuple(sample["steps"]) for sample in samples}
    if len(steps) != 1:
        raise ValueError("Inconsistent step counts")
    blocks = [statistics.median(sum(s["ns"]) for s in r["samples"]) for r in records]
    return dict(median_ns=statistics.median(totals), p95_ns=p95(totals), call_p95_ns=p95(calls),
                block_medians_ns=blocks, calls_per_sec=len(calls)*1e9/sum(totals),
                runs_per_sec=len(totals)*1e9/sum(totals), steps=sum(steps.pop()),
                peak_rss_kib=max(row["peak_rss_kib"] for row in records),
                peak_tasks=max(s["peak_tasks"] for s in samples),
                peak_frame_bytes=max(s["peak_frame_bytes"] for s in samples))


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--base", type=Path, required=True)
    ap.add_argument("--candidate", type=Path, default=Path.cwd())
    ap.add_argument("--out", type=Path, required=True)
    ap.add_argument("--cpu", type=int, default=min(os.sched_getaffinity(0)))
    ap.add_argument("--modes", nargs="+", choices=MODES, default=list(MODES))
    ap.add_argument("--disable-pass", action="append", default=[], help="Candidate O2 only")
    ap.add_argument("--sanitize", action="store_true", help="Extra untimed candidate ASan/UBSan checks")
    ap.add_argument("--blocks", type=int, default=5)
    ap.add_argument("--trials", type=int, default=9)
    ap.add_argument("--warmup", type=int, default=5)
    args = ap.parse_args()
    if min(args.blocks, args.trials) < 1 or args.warmup < 0 or args.cpu not in os.sched_getaffinity(0):
        ap.error("Check CPU affinity and trial counts")
    if len(set(args.modes)) != len(args.modes) or (args.disable_pass and "opt" not in args.modes):
        ap.error("Use each mode once and include opt for --disable-pass")
    os.sched_setaffinity(0, {args.cpu})
    out = args.out.resolve()
    out.mkdir(parents=True)
    roots = {"base": args.base.resolve(), "candidate": args.candidate.resolve()}
    metadata = {"settings": vars(args), "platform": platform.platform(), "seed": SEED,
                "inputs": {p.name: sha(p) for p in [Path(__file__), *HERE.iterdir()] if p.is_file()}}
    for label, root in roots.items():
        (out / label).mkdir()
        metadata[label] = prepare(args, label, root, out / label)
    (out / "config.json").write_text(json.dumps(metadata, indent=2, default=str))
    randomizer = random.Random(SEED)
    jobs = [(mode, case) for mode in args.modes for case in CASES]
    records = {(mode, case, label): [] for mode, case in jobs for label in roots}
    with (out / "samples.jsonl").open("w") as log:
        for block in range(args.blocks):
            randomizer.shuffle(jobs)
            for n, (mode, case) in enumerate(jobs):
                order = ("base", "candidate") if (block+n) % 2 else ("candidate", "base")
                for label in order:
                    row = measure(out / label, out / label, mode, case, args.warmup, args.trials)
                    records[mode, case, label].append(row)
                    print(json.dumps(dict(block=block, mode=mode, case=case, label=label, **row)),
                          file=log, flush=True)
    report = {}
    print("workload          baseline -> candidate medians (us)    p95 (us)       delta")
    for mode, case in sorted(jobs):
        # Run each bytecode on the opposite runtime without adding it to the timings.
        for label, other in [("base", "candidate"), ("candidate", "base")]:
            cross = measure(out / label, out / other, mode, case, 0, 1)["samples"][0]
            original = records[mode, case, label][0]["samples"][0]
            if cross["steps"] != original["steps"]:
                raise RuntimeError(f"{mode}/{case}: instruction counts changed on {other} VM")
        row = {label: summarize(records[mode, case, label]) for label in roots}
        old, new = row["base"], row["candidate"]
        row["change_pct"] = (new["median_ns"]/old["median_ns"]-1)*100
        row["faster_blocks"] = sum(b < a for a, b in zip(old["block_medians_ns"], new["block_medians_ns"]))
        report[mode+"/"+case] = row
        print(f"{mode+'/'+case:17} {old['median_ns']/1e3:8.1f} -> {new['median_ns']/1e3:8.1f}     "
              f"{old['p95_ns']/1e3:8.1f} -> {new['p95_ns']/1e3:8.1f}    {row['change_pct']:+6.1f}%")
    (out / "results.json").write_text(json.dumps(report, indent=2))


if __name__ == "__main__":
    main()
