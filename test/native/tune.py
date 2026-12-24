"""Ablate Native C code generation passes with the release benchmarking host."""
import argparse
import json
import os
import random
import shutil
import statistics
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT/"test/backend/perf"))
from compare import CASES, Commands, file_info, native_build, summarize, trial

VARIANTS = {
    "before": ("native-index", "native-frame"),
    "frame": ("native-index",),
    "index": ("native-frame",),
    "both": (),
    "without-inline": ("inline",),
}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", required=True, type=Path)
    parser.add_argument("--bin", type=Path, default=ROOT/"out")
    parser.add_argument("--cpu", type=int, required=True)
    parser.add_argument("--seed", type=int, default=20261224)
    opts = parser.parse_args()
    opts.out = opts.out.resolve()
    opts.out.mkdir(parents=True, exist_ok=False)
    opts.samples, opts.warmup = 9, 5
    os.sched_setaffinity(0, {opts.cpu})
    rng = random.Random(opts.seed)
    run = Commands(opts.out)
    jobs, results, builds = [], {}, {}
    for variant, disabled in VARIANTS.items():
        folder = opts.out/variant
        folder.mkdir()
        compiler = folder/"dumletc"
        shutil.copy2(opts.bin/"dumletc", compiler)

        setattr(opts, variant+"_native_disable_pass", disabled)
        setattr(opts, variant+"_native_opt", "2")
        setattr(opts, variant+"_native_c_opt", "3")
        info = builds[variant] = dict(root=ROOT, disabled=disabled, compiler=file_info(compiler))
        rows = native_build(run, opts, variant, info, "sync")
        for case, row in rows.items():
            jobs.append((case, variant, [row["executable"]["path"], CASES[case][0]]))
            results[case, variant] = []
    samples = []
    for block in range(5):
        rng.shuffle(jobs)
        for case, variant, cmd in jobs:
            record = trial(run, opts, block, case, "native:sync/"+variant, cmd)
            results[case, variant].append(record)
            samples.append(record)
    summary = {case: {v: summarize(results[case, v]) for v in VARIANTS} for case in CASES}
    for case, variants in summary.items():
        baseline = variants["before"]
        print(case)
        for name, row in variants.items():
            row["time_ratio"] = row["median_ns"] / baseline["median_ns"]
            row["wins"] = sum(a < b for a, b in zip(row["blocks_ns"], baseline["blocks_ns"]))
            print(f'  {name}: {row["median_ns"]/1000:.3f} us, {row["time_ratio"]:.4f}, {row["wins"]}/5')
    for name in VARIANTS:
        print(name, statistics.geometric_mean(rows[name]["time_ratio"] for rows in summary.values()))
    data = dict(cpu=opts.cpu, seed=opts.seed, summary=summary, trials=samples, builds=builds)
    (opts.out/"results.json").write_text(json.dumps(data,indent=2,default=str)+"\n")


if __name__ == "__main__":
    main()
