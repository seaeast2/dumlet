"""Validate raw JIT benchmark rounds, then render a portable Korean HTML file.

Example:
  python3 test/jit/report.py out/jit/bench --out out/jit/report.html --extras out/jit/checks.json

Optional --extras JSON, kept separate from automatic JIT acceptance criteria:
  {"checks":[{"name":"...", "status":"pass", "detail":"..."}],
   "async":[{"name":"...", "metric":"...", "value":"...", "detail":"..."}],
   "notes":["..."]}
"""
import argparse
from hashlib import sha256
import json
from pathlib import Path

from bench import CASES, POINTS, SEEDS, analyze, compare, require, signature

TEMPLATE = Path(__file__).with_name('report.html.in')


def extras(path):
    if not path:
        return {}
    data = json.loads(path.read_text())
    require(set(data) <= {'checks', 'async', 'notes'}, 'Unknown extras sections')
    for item in data.get('checks', []):
        require(item.get('name') and item.get('status') in ('pass', 'skip', 'fail') and 'detail' in item,
                'Each check needs a name, status (pass, skip or fail), and detail')
    for item in data.get('async', []):
        require(all(k in item for k in ('name', 'metric', 'value', 'detail')), 'Invalid async measurement')
    require(all(isinstance(s, str) for s in data.get('notes', [])), 'Notes must be strings')
    return data


def aggregate(paths):
    meta, hashes, rounds = None, [], []
    for folder in paths:
        raw = (folder / 'results.json').read_bytes()
        study = json.loads(raw)
        cfg = study['metadata']
        hashes.append(dict(seeds=cfg['seeds'], date=cfg['date'], sha256=sha256(raw).hexdigest()))
        require([r['seed'] for r in study['rounds']] == cfg['seeds'], 'Unexpected round order')
        require(len(study['rounds']) == len(study['summary']), 'Missing summary')
        for case in CASES:
            require(cfg['inputs'][case]['original'] == signature(compare.HERE / (case+'.dum')),
                    f'{case}.dum changed since the run')
        if not cfg['quick']:
            require((cfg['passes'], cfg['warmup'], cfg['samples'], cfg['js_warmup']) == (5, 5, 9, 50)
                    and cfg['points'] == list(POINTS), 'Incomplete benchmark schedule')
        for key in ('seeds', 'date'):
            del cfg[key]
        require(meta is None or cfg == meta, 'Runs must share inputs, binaries, tools and CPU')
        meta = cfg
        for row, saved in zip(study['rounds'], study['summary']):
            summary = analyze(cfg, row)
            require(saved == summary, f"Changed summary for seed {row['seed']}")
            rounds.append(dict(**row, summary=summary))
    seeds = [row['seed'] for row in rounds]
    require(len(seeds) == len(set(seeds)), 'Duplicate benchmark seed')
    full = not meta['quick'] and set(seeds) == set(SEEDS)
    return dict(metadata=meta, provenance=hashes, rounds=rounds, full=full)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('runs', type=Path, nargs='+', help='Folders created by bench.py')
    parser.add_argument('--extras', type=Path, action='append', default=[],
                        help='Additional checks or measurements. Repeat to merge multiple files.')
    parser.add_argument('--out', type=Path, required=True)
    opts = parser.parse_args()
    data = aggregate(opts.runs)
    data['extras'] = {}
    for path in opts.extras:
        for key, rows in extras(path).items():
            data['extras'].setdefault(key, []).extend(rows)
    # No local paths, environment variables or command logs are part of the
    # public data set. A literal closing script tag inside a note must be inert.
    payload = json.dumps(data, ensure_ascii=False, separators=(',', ':'), allow_nan=False)
    template = TEMPLATE.read_text()
    require(template.count('@@DATA@@') == 1, 'Missing report data placeholder')
    opts.out.parent.mkdir(parents=True, exist_ok=True)
    opts.out.write_text(template.replace('@@DATA@@', payload.replace('<', r'\u003c')))
    print(f"Validated {len(data['rounds'])} round(s). Wrote {opts.out} ({opts.out.stat().st_size:,} bytes)")


if __name__ == '__main__':
    main()
