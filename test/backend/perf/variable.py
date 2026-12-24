"""Measure NC4 vs NC9 at alternate runtime inputs, outside the fixed-input score."""
import argparse
from hashlib import sha256
import json
import os
from pathlib import Path
import random

from compare import CASES, Commands, summarize
import python_bench


def verify(data):
    for case, (n, _) in CASES.items():
        for value in (n // 3 + 1, n - 3):
            expected = getattr(python_bench, case)(value)
            for side in ('baseline', 'candidate'):
                records = data['samples'][case][str(value)][side]
                if len(records) != 5 or any(len(r['times_ns']) != 9 or min(r['times_ns']) <= 0 or
                                            r['answers'] != [expected]*9 for r in records):
                    raise ValueError(f'Invalid runtime input samples for {case}({value}) on {side}')
                if data['summary'][case][str(value)][side] != summarize(records):
                    raise ValueError(f'Mismatched statistics for {case}({value}) on {side}')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('study', type=Path, help='Completed compare.py --native-only run with --baseline')
    parser.add_argument('--out', type=Path, required=True)
    opts = parser.parse_args()
    source = (opts.study/'results.json').read_bytes()
    study = json.loads(source)
    cpu, seed = (study['metadata'][k] for k in ('cpu', 'seed'))
    os.sched_setaffinity(0, {cpu})
    rng = random.Random(seed)
    opts.out.mkdir(parents=True, exist_ok=False)
    run = Commands(opts.out)
    samples, jobs = {}, []
    for case in CASES:
        samples[case] = {}
        for side in ('baseline', 'candidate'):
            row = study['builds'][side]['native']['sync']['checks'][case]
            exe = (opts.study/side/'native-sync'/'variable'/case).resolve()
            if sha256(exe.read_bytes()).hexdigest() != row['executable']['sha256']:
                raise ValueError(f'Executable changed since validation: {exe}')
            for value, expected in row['inputs']:
                samples[case].setdefault(str(value), {})[side] = []
                jobs.append((case, value, side, exe, expected))
    for _ in range(5):
        rng.shuffle(jobs)
        for case, value, side, exe, expected in jobs:
            result, _ = run(exe, value, 5, 9, expect=expected)
            times, answers = zip(*(map(int, line.split()) for line in result['stdout'].splitlines()))
            samples[case][str(value)][side].append(dict(times_ns=list(times), answers=list(answers)))
    summary = {case: {value: {side: summarize(rows) for side, rows in builds.items()}
                      for value, builds in results.items()} for case, results in samples.items()}
    data = dict(cpu=cpu, seed=seed, study_sha256=sha256(source).hexdigest(), summary=summary, samples=samples)
    verify(data)
    (opts.out/'results.json').write_text(json.dumps(data, indent=2))
    for case, results in summary.items():
        for value, pair in results.items():
            ratio = pair['candidate']['median_ns'] / pair['baseline']['median_ns']
            print(f'{case}({value})  NC9 / NC4 = {ratio:.4f}')


if __name__ == '__main__':
    main()
