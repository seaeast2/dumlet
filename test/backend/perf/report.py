"""Validate both complete --history runs and publish one offline Korean report."""
import argparse
from collections import Counter, defaultdict
from hashlib import sha256
import json
from pathlib import Path
import re

from compare import CASES, RELEASE, summarize
import real
import variable

TEMPLATE = Path(__file__).with_name('report.html.in')
SEEDS = (20261224, 20261225)
NAMES = {
    'native:sync/new': 'Native C 동기',
    'native:async/new': 'Native C 비동기',
    'opt:new/new': '현재 DVM O2',
    'default:new/new': '현재 DVM 기본',
    'C++': 'C++',
    'Rust': 'Rust',
    'JavaScript': 'JavaScript',
    'Python': 'Python',
    'opt:base/base': '최적화 후 DVM O2',
    'default:base/base': '최적화 후 DVM 기본',
    'opt:old/old': '최적화 전 DVM O2',
    'default:old/old': '최적화 전 DVM 기본',
    'native:async/base': '이전 Native C 비동기',
}


def require(ok, message):
    if not ok:
        raise ValueError(message)


def checks(library, wine):
    # These observations are separate from the timed Linux builds. Never
    # copy an earlier run's status into a new report without reading its logs.
    raw = library.read_bytes()
    data = json.loads(raw)
    counts = Counter(r['expected'] for r in data['results'] if r['stage'] == 'passed')
    rejected = sorted(r['case'] for r in data['results'] if r['expected'] == 'native-reject')
    require(not data['failed'] and data['opt'] == '2' and data['c_opt'] == 2 and not data['sanitize']
            and sum(counts.values()) == data['total'] and
            rejected == ['import_01', 'lib_engine_01', 'new_01', 'new_02'], 'Check library matrix')
    commands = (wine / 'commands.jsonl').read_bytes()
    records = [json.loads(line) for line in commands.splitlines()]
    require(all(r['rc'] == 0 for r in records), 'Wine smoke failed')
    programs = {Path(r['cmd'][1]).stem: r for r in records if Path(r['cmd'][0]).name == 'wine'}
    for case, (_, expected) in CASES.items():
        result = json.loads(programs[case]['err'].split('DN_REPORT ')[1].splitlines()[0])
        require(result['result'] == expected and not result['live'], f'Wine mismatch: {case}')
    summary = json.loads((wine/'summary.json').read_text())
    require(summary['passed'] == 9 and programs['array CLI']['out'] == '100' and
            programs['attack']['out'] == '220' and len(programs['attack']['err'].splitlines()) == 31 and
            programs['managed']['out'] == '18' and
            programs['cpp']['cmd'][-1] == 'init_once', 'Missing cross-platform cases')
    return dict(total=data['total'], counts=counts, rejected=rejected, library_sha256=sha256(raw).hexdigest(),
                compiler=data['compiler'], reference=data['reference'],
                wine_sha256=sha256(commands).hexdigest(),
                wine_passed=summary['passed'], wine_files={Path(k).name: v for k, v in summary['sha256'].items()})


def pool_results(folder):
    config = json.loads((folder / 'config.json').read_text())
    raw = (folder / 'results.jsonl').read_bytes()
    rows = [json.loads(line) for line in raw.splitlines()]
    expected = {(a, fixed, m, n) for a in ('host', 'arm', 'arm926') for fixed in (False, True)
                for m in ('waiting', 'burst', 'frames', 'depth', 'overflow')
                for n in ([1001] if m == 'overflow' else [10, 100, 1000])}
    require(len(rows) == len(expected) and config['trials'] == 21, 'Incomplete pool matrix')
    for row in rows:
        expected.remove((row['arch'], row['fixed'], row['mode'], row['jobs']))
        if row['mode'] == 'overflow':
            require(row['result'] == -1, 'Missing task limit error')
        else:
            require(row['result'] == 1 and row['created'] == row['completed'] and
                    not row['live_tasks'] and not row['live_bytes'], 'Unexpected unfinished tasks')
    return dict(rows=rows, cpu=config['cpu'], trials=config['trials'], results_sha256=sha256(raw).hexdigest(),
                sources=config['sha256'], compiler=config['compiler'])


def variants(folder, core):
    raw = (folder / 'results.json').read_bytes()
    data = json.loads(raw)
    compiler = data['builds']['both']['compiler']['sha256']
    require(data['seed'] == core['seed'] and all(
        b['compiler']['sha256'] == compiler for b in data['builds'].values()),
        'Pass comparison used different compilers or seed')
    for case, (_, expected) in CASES.items():
        default = data['builds']['both']['native']['sync']['cases'][case]
        actual = core['native']['native:sync/new'][case]
        require(default['generated']['sha256'] == actual['source_sha256'] and
                default['executable']['sha256'] == actual['sha256'], f'Pass control changed for {case}')
        for name, stats in data['summary'][case].items():
            samples = [r for r in data['trials']
                       if r['case'] == case and r['language'] == 'native:sync/' + name]
            require(len(samples) == 5 and all(r['answers'] == [expected]*9 for r in samples) and
                    summarize(samples)['median_ns'] == stats['median_ns'], 'Invalid pass samples')
    return dict(cpu=data['cpu'], compiler=compiler, summary=data['summary'], results_sha256=sha256(raw).hexdigest(),
                disabled={k: v['disabled'] for k, v in data['builds'].items()})


def alternate(folder, study):
    raw = (folder / 'results.json').read_bytes()
    data = json.loads(raw)
    require(data['study_sha256'] == study['results_sha256'] and data['cpu'] == study['cpu'] and
            data['seed'] == study['seed'], 'Runtime input samples do not belong to the paired study')
    variable.verify(data)
    data['results_sha256'] = sha256(raw).hexdigest()
    data['samples_ns'] = {case: {value: {k: [r['times_ns'] for r in rows] for k, rows in builds.items()}
                                 for value, builds in results.items()}
                          for case, results in data.pop('samples').items()}
    return data


def real_results(folder, core):
    config = json.loads((folder / 'config.json').read_text())
    settings = config['settings']
    require(config['seed'] == core['seed'] and settings['cpu'] == core['machine']['core']
            and settings['blocks'] == 5 and settings['trials'] == 9 and settings['warmup'] == 5,
            'Real workloads require the same CPU, seed and repetition counts')
    for side in ('candidate', 'native'):
        require(config[side]['files']['dumletc'] == core['builds']['candidate']['compiler'],
                'Real workloads used a different candidate compiler')
    require(config['base']['files']['dumletc'] == core['builds']['baseline']['compiler']
            and not settings['disable_pass'], 'Different baseline or optimized passes')
    summary = json.loads((folder / 'results.json').read_text())
    samples = defaultdict(list)
    for line in (folder / 'samples.jsonl').read_text().splitlines():
        row = json.loads(line)
        if row['mode'] == 'opt':
            samples[row['case'], row['label']].append(row)
    result = {}
    for case, (_, calls, _, expected_tasks) in real.CASES.items():
        result[case] = {}
        for label in ('base', 'candidate', 'native'):
            if case == 'resume' and label == 'native':
                continue
            rows = samples[case, label]
            require([r['block'] for r in rows] == list(range(5)) and all(
                len(r['samples']) == 9 and all(len(s['ns']) == calls and s['created'] == expected_tasks
                                              for s in r['samples']) for r in rows),
                    f'Incomplete real workload {case}/{label}')
            stats = real.summarize(rows)
            if label == 'native':
                stats['blocks'] = stats.pop('steps')
            require(stats == summary['opt/' + case][label], 'Real summary mismatch')
            stats['samples_ns'] = [s['ns'] for r in rows for s in r['samples']]
            result[case][label] = stats
    return result


def verify_samples(data, folder, study=False):
    samples = {}
    for case, (_, expected) in CASES.items():
        rows = data['summary'][case]
        required = ({'native:sync/base', 'native:sync/new'} if study else
                    set(NAMES) - ({'native:async/base'} if case == 'array' else set()))
        require(set(rows) == required, f'{folder}: missing {case} combinations')
        samples[case] = {}
        for lang, row in rows.items():
            records = [r for r in data['trials'] if r['case'] == case and r['language'] == lang]
            require([r['block'] for r in records] == list(range(5)) and all(
                r['answers'] == [expected]*9 and len(r['times_ns']) == 9 and min(r['times_ns']) > 0
                for r in records), f'{case} {lang}: incomplete or incorrect samples')
            require(row == summarize(records), f'{case} {lang}: statistics do not match samples')
            samples[case][lang] = [r['times_ns'] for r in records]
    return samples


def native_study(folder, core=None):
    raw = (folder / 'results.json').read_bytes()
    data = json.loads(raw)
    meta = data['metadata']
    require(meta['passes'] == 5 and meta['samples'] == 9 and meta['warmup'] == 5
            and len(data['trials']) == 50, f'{folder}: wrong number of trials')
    samples = verify_samples(data, folder, study=True)
    build = {}
    for side, entry in data['builds'].items():
        compiler = entry['compiler']['sha256']
        cases = entry['native']['sync']['cases']
        build[side] = dict(compiler=compiler, cases={case: dict(
            bytes=v['executable']['bytes'], sha256=v['executable']['sha256'],
            source_bytes=v['generated']['bytes'], generate_ns=v['generate_ns'],
            compile_ns=v['compile_ns'], link_ns=v['link_ns']) for case, v in cases.items()})
    if core:
        require(core['seed'] == meta['seed'] and all(
            build['candidate']['cases'][k]['sha256'] == core['native']['native:sync/new'][k]['sha256']
            for k in CASES), 'NC9 data must use the same executables as the main study')
    else:
        require(all(build['candidate']['cases'][k]['sha256'] == build['baseline']['cases'][k]['sha256']
                    for k in CASES), 'Noise run requires identical executables')
    return dict(cpu=meta['cpu'], seed=meta['seed'], results_sha256=sha256(raw).hexdigest(),
                summary=data['summary'], samples_ns=samples, builds=build,
                ratios=data['ratios']['native:sync/base']['native:sync/new'])


def public_run(folder, seed):
    raw = (folder / 'results.json').read_bytes()
    data = json.loads(raw)
    meta, builds = data['metadata'], data['builds']
    require(meta['seed'] == seed and meta['passes'] == 5 and meta['samples'] == 9
            and meta['warmup'] == 5 and meta['js_warmup'] == 50, f'{folder}: wrong protocol')
    require(data['cases'] == {k: list(v) for k, v in CASES.items()}, f'{folder}: unknown inputs')
    for side, commit in [('history', '5ea9af3'), ('baseline', 'e455cbf')]:
        require(builds[side]['commit'].startswith(commit), f'{folder}: unexpected {side} commit')
    require(len(data['trials']) == 5 * 64, f'{folder}: incomplete measurement')
    samples = verify_samples(data, folder)
    checks = data['reference_checks']
    for case, (n, _) in CASES.items():
        require(len({i for i, _ in checks[case]} - {n}) >= 2, f'{case}: variable inputs missing')
    native = {}
    for side, mode in [('baseline', 'async'), ('candidate', 'async'), ('candidate', 'sync')]:
        program = builds[side]['native'][mode]
        name = 'native:' + mode + ('/base' if side == 'baseline' else '/new')
        require(program['opt'] == '2' and program['c_opt'] == '3' and not program['disabled'],
                'Native C results must use Dumlet O2 and GCC -O3')
        native[name] = {}
        for case in CASES:
            if case == 'array' and side == 'baseline':
                require('vmalloc' in program['unsupported']['array'], 'Expected legacy array rejection')
                continue
            record = program['cases'][case]
            require(program['checks'][case]['inputs'] == checks[case], f'{case}: inconsistent input checks')
            native[name][case] = {
                **{k: record[k] for k in ('generate_ns', 'compile_ns', 'link_ns')},
                'source_bytes': record['generated']['bytes'], 'bytes': record['executable']['bytes'],
                'source_sha256': record['generated']['sha256'],
                'sha256': record['executable']['sha256'],
            }
    model = re.search(r'model name\s*:\s*(.*)', meta['cpuinfo'])
    machine = dict(cpu=model.group(1) if model else 'CPU', core=meta['cpu'], platform=meta['platform'],
                   tools={Path(k).name: v['version'] for k, v in meta['tools'].items()},
                   tool_hashes={Path(k).name: v['sha256'] for k, v in meta['tools'].items()})
    provenance = {side: dict(commit=b['commit'], dirty=bool(b['changed']),
                             compiler=b['compiler']['sha256'], host=b['host']['sha256'])
                  for side, b in builds.items()}
    dvm = {}
    for side, b in builds.items():
        require(not b['disabled'] and not b['runtime_flags'], 'Unexpected DVM pass or runtime flags')
        dvm[side] = {name: dict(instructions=c['dynamic']['instructions'], bytes=c['bytes'],
                                sha256=c['sha256'], compile_ns=c['compile_median_ns'])
                     for name, c in b['cases'].items()}
        if 'native' in b:
            provenance[side]['runtime'] = {Path(f['path']).name: f['sha256']
                                           for m in b['native'].values() for f in m['dependencies']}
    inputs = {Path(i['path']).name: i['sha256'] for i in meta['inputs']}
    return dict(date=meta['date'][:10], seed=seed, machine=machine, inputs=inputs, dvm=dvm,
                builds=provenance, results_sha256=sha256(raw).hexdigest(), checks=checks,
                summary=data['summary'], native=native, samples_ns=samples)


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument('runs', type=Path, nargs=2, metavar='RUN_DIRECTORY')
    cli.add_argument('--real', type=Path, nargs=2, metavar='REAL_DIRECTORY',
                     help='Matching real.py --native --modes opt measurements')
    cli.add_argument('--native-study', type=Path, nargs=3, metavar='DIRECTORY',
                     help='Native-only NC4 A/A, then paired NC4 vs NC9 runs for each seed')
    cli.add_argument('--validation', type=Path, nargs=2, metavar=('LIBRARY_JSON', 'WINE_DIR'))
    cli.add_argument('--pool', type=Path, help='Directory from test/async/native/benchmark.py')
    cli.add_argument('--variants', type=Path, nargs=2, help='Paired test/native/tune.py runs')
    cli.add_argument('--variable', type=Path, nargs=2, help='Variable-input runs for the paired native study')
    cli.add_argument('--out', type=Path, required=True, help='Standalone HTML file')
    options = cli.parse_args()
    runs = [public_run(path, seed) for path, seed in zip(options.runs, SEEDS)]
    for key in ('inputs', 'machine', 'builds', 'checks'):
        require(runs[0][key] == runs[1][key], f'Mismatched {key}, repeat with identical builds')
    if options.real:
        for core, folder in zip(runs, options.real):
            core['real'] = real_results(folder, core)
    payload = dict(runs=runs, cases=CASES, names=NAMES, flags=RELEASE)
    if options.validation:
        payload['validation'] = checks(*options.validation)
    if options.pool:
        payload['pool'] = pool_results(options.pool)
    if options.variants:
        for core, folder in zip(runs, options.variants):
            core['variants'] = variants(folder, core)
    if options.native_study:
        aa = payload['noise'] = native_study(options.native_study[0])
        for core, folder in zip(runs, options.native_study[1:]):
            study = core['study'] = native_study(folder, core)
            require(study['cpu'] == aa['cpu'] and all(
                study['builds']['baseline']['cases'][k]['sha256'] ==
                aa['builds']['baseline']['cases'][k]['sha256'] for k in CASES),
                'NC4 data must use the same CPU and initial executables')
    if options.variable:
        require(options.native_study, '--variable needs matching --native-study measurements')
        for core, folder in zip(runs, options.variable):
            core['variable'] = alternate(folder, core['study'])
    text = json.dumps(payload, separators=(',', ':'), ensure_ascii=False).replace('<', '\\u003c')
    page = TEMPLATE.read_text(encoding='utf8').replace('/* REPORT_DATA */', text)
    options.out.parent.mkdir(parents=True, exist_ok=True)
    options.out.write_text(page, encoding='utf8')
    print(f'{options.out}: {len(runs) * 64 * 45:,} verified answers')


if __name__ == '__main__':
    main()
