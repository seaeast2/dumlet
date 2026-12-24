"""Measure DVM, the optional JIT and synchronous Native C on the same five programs.

Run after building out/dumletc and out/dumlet-jit. Each --out must be a new path.
Each --seed selects one shuffled round. By default both planned rounds run.
Run report.py on the resulting directory to publish an offline report.
"""
import argparse
from datetime import datetime
from itertools import accumulate
import json
import math
import os
from pathlib import Path
import platform
import random
import re
import shutil
from statistics import geometric_mean, median
import sys
from types import SimpleNamespace

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / 'test/backend/perf'))
import compare
import python_bench
sys.path.pop(0)

CASES = compare.CASES
SEEDS = (20261224, 20261225)
POINTS = (1, 2, 5, 10, 30, 100, 300, 1000)
J6 = ('integer', 'primes', 'motion')
JIT = ('off', 'profile', 'auto', 'eager', 'limited')
# Compile and enter at least once before counting the five warmup calls.
PREP = {'auto': 2, 'eager': 1, 'limited': 2}
REFERENCES = ('C++', 'Rust', 'JavaScript', 'Python')


def require(condition, message):
    if not condition:
        raise ValueError(message)


def signature(path):
    return {k: v for k, v in compare.file_info(path).items() if k != 'path'}


def executable(run, path):
    deps = {}
    for line in run('ldd', path)[0]['stdout'].splitlines():
        require('not found' not in line, f'Missing dependency {line}')
        match = re.search(r'(/.+?)\s+\(0x', line)
        if match:
            lib = Path(match[1]).resolve()
            deps[lib.name] = lib.stat().st_size
    return dict(**signature(path), dependencies=deps)


def alternatives(case):
    n = CASES[case][0]
    return [n // 3 + 1, n - 3]


def prepare(opts, run):
    work = opts.out / 'candidate'
    work.mkdir()
    for name in ('dumletc', 'dumlet-jit'):
        shutil.copy2(opts.bin / name, work / name)
    src = compare.source_info(run, ROOT)
    build = dict(**src, cases={})
    run('make', '-f', compare.HERE / 'bench.mk', 'host', f'VM={ROOT}', f'HOST={work / "host"}',
        'RUNTIME_FLAGS=-fwrapv')
    tools = [sys.executable, 'gcc'] + (['g++', 'rustc', 'node'] if opts.references else [])
    versions = {Path(t).name: run(t, '--version')[0]['stdout'].splitlines()[0] for t in tools}
    binaries = {k: executable(run, work / k) for k in ('dumlet-jit', 'host')}
    require(not any('LLVM' in lib for lib in binaries['host']['dependencies']), 'LLVM in ordinary DVM')
    jobs = {}
    if opts.references:
        compare.references(run, opts, jobs, build)
        for name, (n, _) in CASES.items():
            jobs[name, 'Python'] = [sys.executable, compare.HERE / 'python_bench.py', name, n]
            compare.check_inputs(run, name, jobs[name, 'C++'][:-1])
    cfg = SimpleNamespace(out=opts.out, candidate_native_disable_pass=[],
                          candidate_native_opt='2', candidate_native_c_opt='3')
    native = compare.native_build(run, cfg, 'candidate', build, 'sync')
    inputs = {}
    for name, (n, expected) in CASES.items():
        require(getattr(python_bench, name)(n) == expected, f'{name} reference changed')
        original = compare.HERE / (name + '.dum')
        vm = work / (name + '.vm')
        run(work / 'dumletc', '--backend=dvm', *compare.OPT, '--verify-ir', original, '-o', vm)
        jobs[name, 'DVM'] = [work / 'host', vm]
        jobs[name, 'Native C'] = [native[name]['executable']['path'], n]
        inputs[name] = dict(n=n, answer=expected, original=signature(original), vm=signature(vm),
                            native=signature(jobs[name, 'Native C'][0]))
        # The original calc body stays intact. Only the unscored caller changes.
        a, b = alternatives(name)
        variant = work / (name + '-alternate.dum')
        variant.write_text('int toggle=0;\n' + compare.kernel(name) + f'''int main() {{
    toggle=1-toggle;
    int n={b};
    if(toggle==1) n={a};
    return calc(n);
}}
''')
        alternate = variant.with_suffix('.vm')
        run(work / 'dumletc', '--backend=dvm', *compare.OPT, '--verify-ir', '-init_once',
            variant, '-o', alternate)
        result, _ = run(work / 'host', alternate, 0, 6)
        answers = [int(s.split()[1]) for s in result['stdout'].splitlines()]
        inputs[name]['alternate'] = dict(source=signature(variant), values=[a, b], answers=answers)
    compare.save(opts.out / 'builds.json', build)
    cpu = next(row for row in Path('/proc/cpuinfo').read_text().split('\n\n')
               if row and int(row.splitlines()[0].split(':')[1]) == opts.cpu)
    meta = dict(date=datetime.now().astimezone().isoformat(), cpu=opts.cpu, platform=platform.platform(),
                model=re.search(r'^model name\s+: (.+)$', cpu, re.M)[1], tools=versions,
                commit=src['commit'], changed=bool(src['changed']), inputs=inputs,
                binaries=binaries, compiler=signature(work / 'dumletc'), flags=compare.RELEASE + ['-fwrapv'],
                scripts={p.name: signature(p) for p in (Path(__file__), Path(compare.__file__),
                         compare.HERE / 'run.c', compare.HERE / 'bench.mk', compare.HERE / 'node_bench.js',
                         compare.HERE / 'rust_bench.rs', Path(python_bench.__file__))},
                references=opts.references, quick=opts.quick, passes=opts.passes,
                warmup=opts.warmup, samples=opts.samples, js_warmup=opts.js_warmup,
                points=list(POINTS[:4] if opts.quick else POINTS), seeds=opts.seed)
    return jobs, meta


def jit_trial(run, opts, case, lang, count, path, *, alternate=False):
    mode = 'auto' if lang == 'limited' else lang
    flags = ['--jit-budget=10000000'] if lang == 'limited' else []
    work = opts.out / 'candidate'
    source = compare.HERE / (case + '.dum')
    if alternate:
        source = work / (case + '-alternate.dum')
        flags.append('-init_once')
    record, start = run(work / 'dumlet-jit', f'--jit={mode}', f'--repeat={count}',
                        f'--jit-stats={path}', *flags, source)
    stats = json.loads(path.read_text())
    require(not record['stdout'].strip(), f'{path} unexpected output')
    require(stats['mode'] == mode and stats['entry_ns'] >= start, f'{path} launcher mismatch')
    runs = stats['runs']
    funcs = [f for f in stats['functions'] if f['name'] == 'calc.ii']
    require(len(funcs) <= 1, f'{path} duplicate calc')
    row = dict(case=case, language=lang, mode=mode, wall_ns=record['wall_ns'],
               startup_ns=stats['entry_ns']-start, first_ns=stats['first_result_ns']-start,
               answers=[r['answer'] for r in runs], times_ns=[r['ns'] for r in runs],
               hits=[r['hits'] for r in runs], calc=funcs[0] if funcs else None)
    for key in ('frontend_ns', 'capture_ns', 'load_ns', 'init_ns', 'compile_ns', 'code_bytes',
                'compiler_cpu_ns', 'background_pending_ns', 'background_join_ns',
                'ir_bytes', 'first_kib', 'peak_kib', 'errors', 'live_modules', 'close_ns',
                'allocations', 'frees', 'budget', 'depth', 'calls_threshold', 'backedge_threshold'):
        row[key] = stats[key]
    expected = ([getattr(python_bench, case)(v) for v in alternatives(case)] * 3
                if alternate else [CASES[case][1]] * count)
    verify_jit(row, count, expected, lang, opts.quick)
    return row


def verify_jit(row, count, expected, lang, quick):
    tag = f"{row['case']} / {lang}"
    require(row['language'] == lang and row['mode'] == ('auto' if lang == 'limited' else lang), tag)
    require(len(row['times_ns']) == count and min(row['times_ns']) > 0 and
            len(row['hits']) == count and row['answers'] == expected, f'{tag} wrong answers or timing')
    require(not row['errors'] and not row['live_modules'], f'{tag} execution error or unreleased code')
    require(row['budget'] == (10000000 if lang == 'limited' else 0), f'{tag} wrong budget')
    require(row['allocations'] == row['frees'] == (sum(row['hits']) if row['case'] == 'array' else 0),
            f'{tag} expected one allocation and release per compiled array call')
    require(row['times_ns'][0] <= row['first_ns'] <= row['wall_ns'] and row['startup_ns'] >= 0,
            f'{tag} invalid first result timestamp')
    calc = row['calc']
    if lang in ('off', 'profile') or (count == 1 and lang == 'auto'):
        if lang == 'profile':
            require(calc and calc['eligible'] and calc['completed'] >= count, f'{tag} missing observations')
        require(not any(row['hits']) and not row['compile_ns'] and not row['code_bytes']
                and not (calc and (calc['hits'] or calc['attempts'])), f'{tag} unexpected JIT')
        return
    if lang == 'background' and quick and not any(row['hits']):
        return  # A short smoke run may exit before the background job finishes.
    require(calc and calc['eligible'] and calc['attempts'] == 1 and calc['code_bytes'] > 0 and
            calc['compile_ns'] > 0 and row['compile_ns'] > 0, f'{tag} missing compile evidence')
    first = calc['first_use'] if lang == 'background' else 1 if lang == 'eager' else 2
    require(1 <= first <= count and calc['first_use'] == first and
            row['hits'] == [0]*(first-1) + [1]*(count-first+1) and calc['hits'] == sum(row['hits']),
            f"{tag} expected continuous JIT use from {first}, got {calc}")


def baseline(run, opts, case, lang, args, index, *, cold=False):
    cfg = SimpleNamespace(warmup=0, samples=1, js_warmup=0) if cold else opts
    row = compare.trial(run, cfg, index, case, lang, args)
    if lang in ('DVM', 'Native C'):
        require(row['instances'] == 1, f'{case} {lang} instance not reused')
        if cold:
            row['first_ns'] = row['startup_ns'] + row['init_ns'] + row['load_ns'] + row['times_ns'][0]
    return row


def measure(opts, run, jobs, meta, seed):
    rng = random.Random(seed)
    folder = opts.out / str(seed)
    folder.mkdir()

    def shuffled(items):
        order = list(items)
        rng.shuffle(order)
        return order

    data = dict(seed=seed, aa=[], cold=[], alternate={}, transition={}, warm=[])
    for block in range(opts.passes):
        for case, label in shuffled((c, s) for c in CASES for s in ('A', 'B')):
            row = baseline(run, opts, case, 'DVM', jobs[case, 'DVM'], block)
            data['aa'].append(dict(**row, label=label))
    print(f'{seed} A/A complete', flush=True)
    for case in shuffled(CASES):
        row = jit_trial(run, opts, case, 'eager', 6, folder / f'{case}-alternate.json', alternate=True)
        data['alternate'][case] = row
    for case, lang in shuffled((c, l) for c in CASES for l in ('DVM', 'Native C', 'auto')):
        if lang == 'auto':
            row = jit_trial(run, opts, case, lang, 1, folder / f'{case}-once.json')
        else:
            row = baseline(run, opts, case, lang, jobs[case, lang], 0, cold=True)
        data['cold'].append(row)
    for block in range(opts.passes):
        for case, lang in shuffled(list(jobs) + [(c, l) for c in CASES for l in JIT]):
            if lang in JIT:
                warm = PREP.get(lang, 0) + opts.warmup
                row = jit_trial(run, opts, case, lang, warm + opts.samples,
                                folder / f'{case}-{lang}-{block}.json')
                row.update(block=block, warm=warm)
            else:
                row = baseline(run, opts, case, lang, jobs[case, lang], block)
            data['warm'].append(row)
        print(f'{seed} warm block {block+1}/{opts.passes}', flush=True)
    for case, mode in shuffled((c, m) for c in CASES for m in ('off', 'profile', 'auto', 'eager', 'background')):
        row = jit_trial(run, opts, case, mode, meta['points'][-1], folder / f'{case}-{mode}-timeline.json')
        data['transition'].setdefault(case, {})[mode] = row
        print(f'{seed} {case}/{mode} timeline complete', flush=True)
    return data


def percentiles(times):
    return dict(median_ns=median(times), p95_ns=sorted(times)[math.ceil(len(times)*.95)-1], max_ns=max(times))


def summarize_warm(meta, records, case, lang):
    require([r['block'] for r in records] == list(range(meta['passes'])), f'{case}/{lang} missing block')
    groups = []
    for row in records:
        warm = 0
        if lang in JIT:
            warm = PREP.get(lang, 0) + meta['warmup']
            require(row['warm'] == warm, 'Wrong warmup')
        count = warm + meta['samples']
        answers = [CASES[case][1]] * count
        if lang in JIT:
            verify_jit(row, count, answers, lang, meta['quick'])
        else:
            require(list(row['answers']) == answers and len(row['times_ns']) == count and
                    min(row['times_ns']) > 0, f'{case} {lang} invalid samples')
        groups.append(row['times_ns'][warm:])
    times = [t for group in groups for t in group]
    result = dict(**percentiles(times), blocks_ns=[median(g) for g in groups])
    if lang in JIT:
        result['hits'] = sum(sum(r['hits'][r['warm']:]) for r in records)
        result['first_ns'] = median(r['first_ns'] for r in records)
    if 'peak_kib' in records[0]:
        result['peak_kib'] = max(r['peak_kib'] for r in records)
    return result


def timeline(row, points):
    times = row['times_ns']
    # Exclude the observer's inter-call RSS and bookkeeping work, never omit a
    # call (in particular the synchronous promotion). The first value is the
    # absolute first result minus the parent's process launch timestamp.
    totals = list(accumulate(times, initial=row['first_ns'] - times[0]))[1:]
    first = (row['calc'] or {}).get('first_use', 0)
    return dict(**percentiles(times), first=first, hits=sum(row['hits']),
                transition_ns=times[first-1] if first else None,
                points_ns=[totals[i-1] for i in points], total=totals)


def analyze(meta, data):
    """Derive publication numbers from the observations, never a cached speedup."""
    passes = meta['passes']
    langs = ('DVM', 'Native C', *JIT) + (REFERENCES if meta['references'] else ())
    require(len(data['warm']) == len(CASES)*len(langs)*passes and
            len(data['aa']) == len(CASES)*2*passes and len(data['cold']) == len(CASES)*3,
            'Incomplete trial matrix')
    result = {}
    for case, (n, expected) in CASES.items():
        inputs = meta['inputs'][case]
        require((inputs['n'], inputs['answer']) == (n, expected), f'{case} input changed')
        alternate = inputs['alternate']
        expect = [getattr(python_bench, case)(v) for v in alternatives(case)] * 3
        require(alternate['values'] == alternatives(case) and alternate['answers'] == expect,
                f'{case} DVM failed the variable-input check')
        verify_jit(data['alternate'][case], 6, expect, 'eager', meta['quick'])
        aa = [summarize_warm(meta, [r for r in data['aa'] if r['case'] == case and r['label'] == label],
                             case, 'DVM')['median_ns'] for label in ('A', 'B')]
        warm = {lang: summarize_warm(meta, [r for r in data['warm']
                                            if r['case'] == case and r['language'] == lang], case, lang)
                for lang in langs}
        cold = {r['language']: r for r in data['cold'] if r['case'] == case}
        verify_jit(cold['auto'], 1, [expected], 'auto', meta['quick'])
        for key in ('DVM', 'Native C'):
            require(list(cold[key]['answers']) == [expected] and cold[key]['first_ns'] > 0,
                    f'{case} invalid first result for {key}')
        timelines = {}
        for lang in ('off', 'auto', 'eager', 'profile', 'background'):
            row = data['transition'][case][lang]
            length = meta['points'][-1]
            verify_jit(row, length, [expected]*length, lang, meta['quick'])
            timelines[lang] = timeline(row, meta['points'])
        off, auto = (timelines[lang]['total'] for lang in ('off', 'auto'))
        # A single 1000-call session gives *every* prefix. Require sustained
        # improvement at every subsequent count, including between checkpoints.
        last_loss = max((i for i, (a, b) in enumerate(zip(auto, off), 1) if a >= b), default=0)
        crossover = last_loss + 1 if last_loss < len(auto) else None
        for t in timelines.values():
            del t['total']
        dvm = warm['DVM']['median_ns']
        compiled = warm['auto']['median_ns']
        result[case] = dict(warm=warm, timelines=timelines, aa=aa, aa_ratio=aa[1]/aa[0],
                            off_ratio=warm['off']['median_ns']/dvm, speedup=dvm/compiled,
                            native_ratio=compiled/warm['Native C']['median_ns'], crossover=crossover)
    geo = lambda key, names: geometric_mean(result[c][key] for c in names)
    off_ratio = geo('off_ratio', CASES)
    j6_speedup = geo('speedup', J6)
    criteria = dict(off=off_ratio <= 1.03, speedup=j6_speedup >= 2,
                    no_slowdown=all(result[c]['speedup'] >= 1 for c in J6),
                    payback=all((result[c]['crossover'] or math.inf) <= 100 for c in J6))
    return dict(seed=data['seed'], cases=result, criteria=criteria, off_ratio=off_ratio,
                j6_speedup=j6_speedup, speedup=geo('speedup', CASES), aa_ratio=geo('aa_ratio', CASES),
                native_ratio=geo('native_ratio', CASES))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--bin', type=Path, default=ROOT / 'out')
    parser.add_argument('--cpu', type=int, default=min(os.sched_getaffinity(0)))
    parser.add_argument('--seed', action='append', type=int, help='Repeat for multiple shuffled rounds')
    parser.add_argument('--out', type=Path, required=True)
    parser.add_argument('--quick', action='store_true', help='Smoke test only, not an acceptance run')
    parser.add_argument('--no-references', dest='references', action='store_false',
                        help='Skip optional C++, Rust, Node.js and Python timings')
    opts = parser.parse_args()
    opts.seed = opts.seed or list(SEEDS)
    if len(opts.seed) != len(set(opts.seed)):
        parser.error('Use distinct seeds')
    if opts.cpu not in os.sched_getaffinity(0):
        parser.error('Requested CPU unavailable')
    if opts.references and not all(shutil.which(t) for t in ('g++', 'rustc', 'node')):
        parser.error('Install g++, rustc and node or explicitly request --no-references')
    opts.passes, opts.samples, opts.warmup, opts.js_warmup = (1, 2, 1, 2) if opts.quick else (5, 9, 5, 50)
    opts.out = opts.out.resolve()
    opts.out.mkdir(parents=True, exist_ok=False)
    run = compare.Commands(opts.out)
    os.sched_setaffinity(0, {opts.cpu})
    jobs, meta = prepare(opts, run)
    compare.save(opts.out / 'metadata.json', meta)
    rounds, summaries = [], []
    for seed in opts.seed:
        data = measure(opts, run, jobs, meta, seed)
        rounds.append(data)
        summary = analyze(meta, data)
        summaries.append(summary)
        compare.save(opts.out / str(seed) / 'summary.json', summary)
        print(f"{seed} DVM / auto   J6 {summary['j6_speedup']:.4f}x   all {summary['speedup']:.4f}x"
              f"   off / DVM {summary['off_ratio']:.4f}   A/A {summary['aa_ratio']:.4f}", flush=True)
        for name, item in summary['cases'].items():
            print(f"{name:10} {item['speedup']:.3f}x   sustained crossover {item['crossover']}")
    (opts.out / 'results.json').write_text(json.dumps(dict(metadata=meta, rounds=rounds, summary=summaries),
                                                       separators=(',', ':')) + '\n')


if __name__ == '__main__':
    main()
