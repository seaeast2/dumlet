"""Measure five fixed CPU workloads, optionally crossing two compilers and VMs."""
import argparse
import hashlib
import json
import os
import platform
import random
import re
import shutil
import statistics
import subprocess
import sys
import time
from datetime import datetime
from pathlib import Path
from statistics import median

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
# Preserve input order for the seeded shuffle and keep an oracle independent of every runner.
CASES = {
    'integer': (120000, 15354269),
    'motion': (80000, 6080752),
    'primes': (8192, 3908641),
    'fib': (24, 46368),
    'array': (100000, 12822969),
}
# Dynamic instruction counts from the 5ea9af3 baseline, never a gate for new passes.
BASELINE_COUNTS = {
    'integer': (6480062, 2520049),
    'motion': (6487099, 3679706),
    'primes': (3813358, 1846003),
    'fib': (4651523, 3976304),
    'array': (9100729, 3100364),
}
OPT = ['--opt=2', '--regalloc=linear']
RELEASE = ['-O3', '-DNDEBUG', '-ffp-contract=off']


def file_info(path):
    path = Path(path)
    return dict(path=str(path), bytes=path.stat().st_size,
                sha256=hashlib.sha256(path.read_bytes()).hexdigest())


def save(path, obj):
    path.write_text(json.dumps(obj, indent=2, ensure_ascii=False, default=str) + '\n')


class Commands:
    """Keep diagnostics even when a tool fails or emits a wrong checksum."""
    def __init__(self, folder):
        self.log = folder / 'commands.jsonl'

    def __call__(self, *args, expect=None, allow_missing_array=False):
        argv = list(map(str, args))
        env = os.environ.copy()
        if expect is not None:
            env['DUMLET_BENCH_EXPECT'] = str(expect)
        record = dict(argv=argv, expected=expect)
        start = time.monotonic_ns()
        try:
            proc = subprocess.run(argv, cwd=ROOT, env=env, capture_output=True, text=True,
                                  errors='replace', timeout=300)
            record.update(wall_ns=time.monotonic_ns() - start, status=proc.returncode,
                          stdout=proc.stdout, stderr=proc.stderr)
        except (OSError, subprocess.TimeoutExpired) as exc:
            record.update(error=str(exc), stderr=str(getattr(exc, 'stderr', '')))
            raise
        finally:
            with self.log.open('a') as log:
                print(json.dumps(record), file=log)
        missing = (allow_missing_array and proc.returncode == 1 and
                   'portable backend: unsupported external vmalloc' in proc.stderr)
        if proc.returncode and not missing:
            raise RuntimeError(f'{argv} failed ({proc.returncode})\n{proc.stdout}\n{proc.stderr}')
        return record, start


def source_info(run, src):
    if (src / '.git').exists():
        def git(*args):
            return run('git', '-C', src, *args)[0]['stdout'].strip()
        return dict(root=src, commit=git('rev-parse', 'HEAD'),
                    changed=git('status', '--short', '--untracked-files=all'))
    archive = src.parent / 'commit.txt'
    return dict(root=src, commit=archive.read_text().strip() if archive.exists() else None,
                changed=None)


def prepare(run, opts, side):
    src = getattr(opts, side).resolve()
    work = opts.out / side
    work.mkdir()
    compiler = getattr(opts, side + '_compiler')
    probe = getattr(opts, side + '_probe')
    host = getattr(opts, side + '_host')
    flags = getattr(opts, side + '_runtime_flag')
    disabled = getattr(opts, side + '_disable_pass')
    targets = []
    if not compiler:
        compiler = src / 'out/dumletc'
        targets.append('out/dumletc')
    if not probe:
        probe = src / 'out/arc-probe'
        targets.append('out/arc-probe')
    if targets:
        run('make', '-C', src, '-j2', *targets)
    if not host:
        host = work / 'host'
        run('make', '-f', HERE / 'bench.mk', f'VM={src}', f'HOST={host}',
            'RUNTIME_FLAGS=' + ' '.join(flags))
    else:
        shutil.copy2(host, work / 'host')
        host = work / 'host'
    # Freeze executables during a long run, including runs sharing one build tree.
    shutil.copy2(compiler, work / 'dumletc')
    shutil.copy2(probe, work / 'arc-probe')
    return dict(**source_info(run, src), compiler=file_info(work / 'dumletc'),
                probe=file_info(work / 'arc-probe'), host=file_info(host),
                runtime_flags=flags, disabled=disabled, cases={})


def inspect_vm(run, work, vm, *flags):
    output = run(work / 'arc-probe', '--counts', *flags, vm)[0]
    counts = {}
    for line in output['stderr'].splitlines():
        tag, _, data = line.partition(' ')
        if tag in ('DVM_COUNTS', 'ARC_HEAP', 'STRING_HEAP'):
            counts[tag] = json.loads(data)
    for tag, live in [('ARC_HEAP', 'live'), ('STRING_HEAP', 'liveBytes')]:
        heap = counts[tag]
        if heap[live] or heap['invalid'] or heap['alloc'] != heap['free']:
            raise ValueError(f'{vm} {tag} {heap}')
    return counts


def compile_case(run, work, case, mode, info, repeats):
    name = case + '-' + mode
    vm, ir = work / (name + '.vm'), work / (name + '-ir')
    ir.mkdir()
    verified = ir / 'checked.vm'
    flags = [] if mode == 'default' else OPT + ['--disable-pass=' + p for p in info['disabled']]
    cmd = [work / 'dumletc', '--backend=dvm', *flags, HERE / (case + '.dum')]
    run(*cmd, '--verify-ir', f'--dump-ir={ir}', '-o', verified)
    expected = verified.read_bytes()
    times = []
    for _ in range(repeats):
        vm.unlink(missing_ok=True)
        result, _ = run(*cmd, '-o', vm)
        if vm.read_bytes() != expected:
            raise ValueError(f'{vm} differs from verified bytecode')
        times.append(result['wall_ns'])
    counts = inspect_vm(run, work, vm)
    twice = inspect_vm(run, work, vm, '-t')
    if any(twice['DVM_COUNTS'][k] != 2*v for k, v in counts['DVM_COUNTS'].items()):
        raise ValueError(f'{vm} changed behavior on second execution')
    machine = (ir / 'machine.txt').read_text()
    alloc = (ir / 'allocated.txt').read_text().splitlines()[-1]
    info['cases'][name] = dict(
        **file_info(vm), compile_ns=times, compile_median_ns=median(times),
        virtual=len(re.findall(r'^  \d+: ', machine, re.M)),
        physical=len(re.findall(r'^  [a-z]', machine, re.M)),
        allocation={k: int(v) for k, v in re.findall(r'(\w+)=(\d+)', alloc)},
        dynamic=counts['DVM_COUNTS'], heap=counts['ARC_HEAP'])
    return vm


def references(run, opts, jobs):
    work = opts.out / 'candidate'
    src = opts.candidate.resolve()
    run('rustc', '--edition=2021', '-C', 'opt-level=3', HERE / 'rust_bench.rs', '-o', work / 'rust')
    run('gcc', *RELEASE, '-c', HERE / 'run.c', '-o', work / 'run.o')
    run('gcc', *RELEASE, '-c', src / 'dvm/dvm_task.c', '-o', work / 'task.o')
    for case, (n, _) in CASES.items():
        kernel, _, main = (HERE / (case + '.dum')).read_text().partition('int main()')
        if main.strip() != '{ return calc(' + str(n) + '); }':
            raise ValueError(f'{case} input size or entry changed')
        cpp = work / (case + '.cpp')
        cpp.write_text('extern "C" ' + kernel.replace('int[] a', 'int *a').replace('delete a;', 'delete[] a;'))
        exe = work / (case + '-cpp')
        run('g++', '-std=c++17', *RELEASE, cpp, work / 'run.o', '-o', exe)
        jobs[case, 'C++'] = [exe, n]
        jobs[case, 'Rust'] = [work / 'rust', case, n]
        jobs[case, 'JavaScript'] = ['node', HERE / 'node_bench.js', case, n]
        source = work / (case + '-native.dum')
        source.write_text('void printf(string fmt, int x);\n' + kernel +
                          'async Task main() { printf("%d",calc(' + str(n) + ')); }\n')
        c = source.with_suffix('.c')
        result, _ = run(work / 'dumletc', '--backend=native-c', *OPT, '--verify-ir', source,
                        '-o', c, allow_missing_array=case == 'array')
        if result['status']:
            print('Native C array allocation rejected by the compiler (vmalloc)', flush=True)
            continue
        exe = work / (case + '-native')
        run('gcc', *RELEASE, '-DUSE_NATIVE', '-I' + str(src / 'dvm'), HERE / 'run.c', c,
            work / 'task.o', '-o', exe)
        jobs[case, 'Native C'] = [exe, n]


def trial(run, opts, block, case, lang, args):
    _, expected = CASES[case]
    warm = opts.js_warmup if lang == 'JavaScript' else opts.warmup
    result, start = run(*args, warm, opts.samples, expect=expected)
    lines = [line.split() for line in result['stdout'].splitlines()]
    if len(lines) != opts.samples or any(len(line) != 2 for line in lines):
        raise ValueError(f'{case} {lang} malformed output: {lines}')
    times, answers = zip(*[(int(t), int(v)) for t, v in lines])
    if min(times) <= 0 or set(answers) != {expected}:
        raise ValueError(f'{case} {lang} unexpected timing or answer: {lines}')
    record = dict(block=block, case=case, language=lang, times_ns=times, answers=answers,
                  wall_ns=result['wall_ns'])
    for line in result['stderr'].splitlines():
        if line.startswith('BENCH_NS '):
            entry, init, load, output = map(int, line.split()[1:])
            record.update(startup_ns=entry-start, init_ns=init, load_ns=load, output_ns=output)
    return record


def summarize(records):
    times = [t for r in records for t in r['times_ns']]
    med = median(times)
    ordered = sorted(times)
    row = dict(median_ns=med, mad_ns=median(abs(x-med) for x in times),
               p10_ns=ordered[len(times)//10], p90_ns=ordered[-1-len(times)//10],
               blocks_ns=[median(r['times_ns']) for r in records])
    for key in ('startup_ns', 'init_ns', 'load_ns', 'output_ns', 'wall_ns'):
        if key in records[0]:
            row[key] = median(r[key] for r in records)
    return row


def report(data, jobs):
    summary = {case: {} for case in CASES}
    for case, lang in jobs:
        records = [r for r in data['trials'] if (r['case'], r['language']) == (case, lang)]
        summary[case][lang] = summarize(records)
    data['summary'] = summary
    data['ratios'] = {}
    langs = list(summary['integer'])
    print('Median ms', *langs, sep='\t')
    for case, rows in summary.items():
        print(case, *[f"{rows[key]['median_ns']/1e6:.5f}" if key in rows else '-' for key in langs],
              sep='\t')
    refs = ['Python']
    if 'C++' in langs:
        refs.append('C++')
    if 'opt:base/base' in langs:
        refs.extend(['default:base/base', 'opt:base/base'])
    for ref in refs:
        ratios = data['ratios'][ref] = {}
        for lang in langs:
            if ref.startswith(('opt:', 'default:')) and not lang.startswith(ref.split(':')[0] + ':'):
                continue
            rows = [r for r in summary.values() if lang in r]
            per_case = {k: r[lang]['median_ns']/r[ref]['median_ns'] for k, r in summary.items() if lang in r}
            blocks = [statistics.geometric_mean(r[lang]['blocks_ns'][b]/r[ref]['blocks_ns'][b]
                                                for r in rows) for b in range(data['metadata']['passes'])]
            wins = {k: sum(a < b for a, b in zip(r[lang]['blocks_ns'], r[ref]['blocks_ns']))
                    for k, r in summary.items() if lang in r}
            ratios[lang] = dict(cases=per_case, improvements=wins,
                                geomean=statistics.geometric_mean(per_case.values()),
                                blocks=blocks, improved_blocks=sum(b < 1 for b in blocks))
            if ref.startswith(('opt:', 'default:')) or ref == 'Python':
                print(f"{lang} / {ref}  {ratios[lang]['geomean']:.4f}  ({len(rows)} cases)")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--out', type=Path, required=True, help='New run directory')
    parser.add_argument('--cpu', type=int, default=min(os.sched_getaffinity(0)))
    parser.add_argument('--seed', type=int, default=20261224)
    parser.add_argument('--passes', type=int, default=5)
    parser.add_argument('--samples', type=int, default=9)
    parser.add_argument('--warmup', type=int, default=5)
    parser.add_argument('--js-warmup', type=int, default=50)
    parser.add_argument('--all-languages', action='store_true')
    parser.add_argument('--check-baseline', action='store_true',
                        help='Require the original ten dynamic instruction counts on the first build')
    for side in ['candidate', 'baseline']:
        parser.add_argument('--'+side, type=Path, default=ROOT if side == 'candidate' else None,
                            help='Source root. Supplying --baseline enables cross tests.')
        for arg in ['compiler', 'probe', 'host']:
            parser.add_argument(f'--{side}-{arg}', type=Path)
        for arg in ['runtime-flag', 'disable-pass']:
            parser.add_argument(('--baseline-' if side == 'baseline' else '--')+arg, action='append',
                                default=[], dest=side+'_'+arg.replace('-', '_'))
    opts = parser.parse_args()
    if min(opts.passes, opts.samples) < 1 or min(opts.warmup, opts.js_warmup) < 0:
        parser.error('Need positive counts and non-negative warmup')
    if opts.cpu not in os.sched_getaffinity(0):
        parser.error('Requested CPU not available')
    if not opts.baseline and any(v for k, v in vars(opts).items() if k.startswith('baseline_')):
        parser.error('Specify --baseline to enable cross tests')
    sides = ['baseline', 'candidate'] if opts.baseline else ['candidate']
    for side in sides:
        if getattr(opts, side+'_host') and getattr(opts, side+'_runtime_flag'):
            parser.error('Runtime flags cannot change a prebuilt host')
    opts.out = opts.out.resolve()
    opts.out.mkdir(parents=True, exist_ok=False)
    run = Commands(opts.out)
    tools = ['gcc', 'g++', sys.executable] + (['node', 'rustc'] if opts.all_languages else [])
    cpuinfo = Path('/proc/cpuinfo').read_text().split('\n\n')
    env = {k: os.environ[k] for k in ('CFLAGS', 'CXXFLAGS', 'CPPFLAGS', 'LDFLAGS', 'RAPIDJSON_INCLUDE')
           if k in os.environ}
    meta = dict(date=datetime.now().astimezone().isoformat(), argv=sys.argv, platform=platform.platform(),
                environment=env,
                cpu=opts.cpu, cpuinfo=next((item for item in cpuinfo if item and
                                           item.splitlines()[0].split(':')[-1].strip() == str(opts.cpu)), ''),
                seed=opts.seed,
                passes=opts.passes, samples=opts.samples, warmup=opts.warmup, js_warmup=opts.js_warmup,
                inputs=[file_info(HERE / p) for p in ['compare.py', 'bench.mk', 'run.c', 'rust_bench.rs',
                        'node_bench.js', 'python_bench.py', *[k+'.dum' for k in CASES]]],
                tools={t: dict(**file_info(shutil.which(t)),
                               version=run(t, '--version')[0]['stdout'].splitlines()[0]) for t in tools})
    data = dict(metadata=meta, cases=CASES, builds={}, trials=[])
    save(opts.out / 'metadata.json', meta)
    for side in sides:
        data['builds'][side] = prepare(run, opts, side)
    jobs = {}
    if opts.all_languages:
        references(run, opts, jobs)
    os.sched_setaffinity(0, {opts.cpu})
    for case, (n, _) in CASES.items():
        jobs[case, 'Python'] = [sys.executable, HERE / 'python_bench.py', case, n]
        for mode in ('default', 'opt'):
            for side in sides:
                vm = compile_case(run, opts.out / side, case, mode, data['builds'][side], opts.passes)
                for runtime in sides:
                    label = mode + ':' + ('base' if side == 'baseline' else 'new') + '/'
                    label += 'base' if runtime == 'baseline' else 'new'
                    jobs[case, label] = [opts.out / runtime / 'host', vm]
    save(opts.out / 'builds.json', data['builds'])
    if opts.check_baseline:
        builds = data['builds'][sides[0]]['cases']
        for case, expected in BASELINE_COUNTS.items():
            got = tuple(builds[case+'-'+mode]['dynamic']['instructions'] for mode in ('default', 'opt'))
            if got != expected:
                raise ValueError(f'{case} unexpected dynamic instructions {got}, expected {expected}')
    rng = random.Random(opts.seed)
    for block in range(opts.passes):
        order = list(jobs)
        rng.shuffle(order)
        for key in order:
            data['trials'].append(trial(run, opts, block, *key, jobs[key]))
        print(f"Block {block+1}/{opts.passes} passed", flush=True)
    report(data, jobs)
    save(opts.out / 'results.json', data)


if __name__ == '__main__':
    main()
