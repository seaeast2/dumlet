"""Measure five CPU workloads on DVM, native Dumlet and reference implementations."""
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
    if not probe and not opts.native_only:
        probe = src / 'out/arc-probe'
        targets.append('out/arc-probe')
    if targets:
        run('make', '-C', src, '-j2', *targets)
    # Freeze executables during a long run, including runs sharing one build tree.
    shutil.copy2(compiler, work / 'dumletc')
    if opts.native_only:
        return dict(**source_info(run, src), compiler=file_info(work / 'dumletc'))
    if not host:
        host = work / 'host'
        run('make', '-f', HERE / 'bench.mk', f'VM={src}', f'HOST={host}',
            'RUNTIME_FLAGS=' + ' '.join(flags))
    else:
        shutil.copy2(host, work / 'host')
        host = work / 'host'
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


def kernel(case):
    body, _, main = (HERE / (case + '.dum')).read_text().partition('int main()')
    if main.strip() != '{ return calc(' + str(CASES[case][0]) + '); }':
        raise ValueError(f'{case} input size or entry changed')
    return body


def references(run, opts, jobs, build):
    work = opts.out / 'candidate'
    run('rustc', '--edition=2021', '-C', 'opt-level=3', HERE / 'rust_bench.rs', '-o', work / 'rust')
    run('gcc', '-std=c11', *RELEASE, '-c', HERE / 'run.c', '-o', work / 'run.o')
    build['cpp'] = {}
    build['rust'] = file_info(work / 'rust')
    for case, (n, _) in CASES.items():
        cpp = work / (case + '.cpp')
        cpp.write_text('extern "C" ' + kernel(case).replace('int[] a', 'int *a').replace('delete a;', 'delete[] a;'))
        exe = work / (case + '-cpp')
        obj = cpp.with_suffix('.o')
        compiled, _ = run('g++', '-std=c++17', *RELEASE, '-c', cpp, '-o', obj)
        linked, _ = run('g++', *RELEASE, obj, work / 'run.o', '-o', exe)
        build['cpp'][case] = dict(source=file_info(cpp), executable=file_info(exe),
                                  compile_ns=compiled['wall_ns'], link_ns=linked['wall_ns'])
        jobs[case, 'C++'] = [exe, n]
        jobs[case, 'Rust'] = [work / 'rust', case, n]
        jobs[case, 'JavaScript'] = ['node', HERE / 'node_bench.js', case, n]


def native_source(work, case, sync, variable):
    if sync and not variable:
        return HERE / (case + '.dum')  # The measured program is the original, byte for byte.
    arg = str(CASES[case][0])
    if sync:
        text = 'int bench_input();\n' + kernel(case) + 'int main() { return calc(bench_input()); }\n'
    else:
        if variable:
            arg = 'await waitKey(42)'
        text = ('void printf(string fmt, int x);\n' + kernel(case) +
                'async Task main() { printf("%d",calc(' + arg + ')); }\n')
    path = work / (case + '.dum')
    path.write_text(text)
    return path


def native_build(run, opts, side, build, mode, *, legacy=False):
    sync = mode == 'sync'
    work = opts.out / side / ('native-' + mode)
    work.mkdir()
    runtime = Path(build['root']) / 'dvm'
    disabled = getattr(opts, side + '_native_disable_pass')
    level = getattr(opts, side + '_native_opt') or '2'
    c_level = getattr(opts, side + '_native_c_opt') or '3'
    cc = ['gcc', '-std=c11', '-O' + c_level, *RELEASE[1:], '-I' + str(runtime)]
    flags = ['-DUSE_SYNC' if sync else '-DUSE_NATIVE']
    shared = []
    files = [runtime / 'dvm_task.h']
    if not sync:
        files.extend([runtime / 'dumlet_native.h', runtime / 'dvm_task.c'])
        shared.append(work / 'task.o')
        run(*cc, '-c', runtime / 'dvm_task.c', '-o', shared[0])
    if (runtime / 'native').exists():
        files.extend(sorted(f for f in (runtime / 'native').rglob('*') if f.is_file()))
    info = build.setdefault('native', {})[mode] = dict(
        dependencies=[file_info(f) for f in files], legacy=legacy, disabled=disabled,
        opt=level, c_opt=c_level, cases={}, checks={})
    for variable in (False, True):
        folder = work / 'variable' if variable else work
        folder.mkdir(exist_ok=True)
        host = folder / 'run.o'
        run(*cc, *flags, *(['-DVARIABLE_INPUT'] if variable else []),
            '-c', HERE / 'run.c', '-o', host)
        for case in CASES:
            if variable and case not in info['cases']:
                continue
            source = native_source(folder, case, sync, variable)
            c, obj, exe = (folder / (case + suffix) for suffix in ('.c', '.o', ''))
            cmd = [work.parent / 'dumletc', '--backend=native-c', '--opt=' + level,
                   *('--disable-pass=' + p for p in disabled), source]
            if variable and sync:
                cmd.append('--native-allow=bench_input')
            generated, _ = run(*cmd, '-o', c, allow_missing_array=legacy and case == 'array')
            if generated['status']:
                if c.exists():
                    raise ValueError('Rejected legacy input produced C output')
                info['unsupported'] = {case: 'portable backend: unsupported external vmalloc'}
                print(f'{side} Native C array rejected by the legacy compiler (vmalloc)', flush=True)
                continue
            if not variable:
                ir = folder / (case + '-ir')
                ir.mkdir()
                checked = ir / 'checked.c'
                run(*cmd, '--verify-ir', f'--dump-ir={ir}', '-o', checked)
                if checked.read_bytes() != c.read_bytes():
                    raise ValueError(f'{c} differs from verified C')
            compiled, _ = run(*cc, '-c', c, '-o', obj)
            linked, _ = run(*cc, obj, host, *shared, '-lm', '-o', exe)
            row = dict(source=file_info(source), generated=file_info(c), executable=file_info(exe),
                       generate_ns=generated['wall_ns'], compile_ns=compiled['wall_ns'],
                       link_ns=linked['wall_ns'])
            if variable:
                info['checks'][case] = row
                row['inputs'] = check_inputs(run, case, [exe])
            else:
                info['cases'][case] = row
    return info['cases']


def check_inputs(run, case, command):
    # Same binary, runtime n from a separate translation unit. Neither n is
    # the input for the score. The Python implementation is an independent oracle.
    import python_bench
    reference = getattr(python_bench, case)
    n = CASES[case][0]
    checked = []
    for value in (n // 3 + 1, n - 3):
        expected = reference(value)
        record, _ = run(*command, value, 1, 1, expect=expected)
        lines = record['stdout'].splitlines()
        if len(lines) != 1 or int(lines[0].split()[1]) != expected:
            raise ValueError(f'{command}: wrong {case}({value}) result')
        checked.append([value, expected])
    return checked


def native_jobs(run, opts, jobs, side, build):
    legacy = opts.native == 'legacy' or (side == 'baseline' and (bool(opts.history) or opts.legacy_baseline))
    if legacy and (build['commit'] or '')[:7] not in ('5ea9af3', 'e455cbf'):
        raise ValueError(f'{side} requires an explicitly archived pre-Native commit')
    modes = ['async'] if legacy else ['sync', 'async'] if opts.native == 'both' else [opts.native]
    for mode in modes:
        rows = native_build(run, opts, side, build, mode, legacy=legacy)
        name = 'native:' + mode + ('/base' if side == 'baseline' else '/new')
        for case in rows:
            jobs[case, name] = [rows[case]['executable']['path'], CASES[case][0]]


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
        elif line.startswith('BENCH_LIFETIME '):
            destroy, instances, rss = map(int, line.split()[1:])
            record.update(destroy_ns=destroy, instances=instances, peak_kib=rss)
        elif line.startswith('DN_STATS '):
            fields = ['blocks', 'peak_depth', 'peak_frame_bytes', 'peak_bytes', 'allocations', 'frees']
            record['native'] = dict(zip(fields, map(int, line.split()[1:])))
    if lang.startswith('native:'):
        instances = warm + opts.samples if lang.startswith('native:async/') else 1
        if record.get('instances') != instances:
            raise ValueError(f'{lang}: expected {instances} instance(s)')
    return record


def summarize(records):
    times = [t for r in records for t in r['times_ns']]
    med = median(times)
    ordered = sorted(times)
    row = dict(median_ns=med, mad_ns=median(abs(x-med) for x in times),
               p10_ns=ordered[len(times)//10], p90_ns=ordered[-1-len(times)//10],
               blocks_ns=[median(r['times_ns']) for r in records])
    for key in ('startup_ns', 'init_ns', 'load_ns', 'output_ns', 'wall_ns', 'destroy_ns', 'instances'):
        if key in records[0]:
            row[key] = median(r[key] for r in records)
    if 'peak_kib' in records[0]:
        row['peak_kib'] = max(r['peak_kib'] for r in records)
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
    refs = ['Python'] if 'Python' in langs else []
    if 'C++' in langs:
        refs.append('C++')
    if 'opt:base/base' in langs:
        refs.extend(['default:base/base', 'opt:base/base'])
    refs.extend(name for name in ['opt:new/new', 'native:sync/new', 'native:async/base', 'native:sync/base']
                if name in langs)
    for ref in refs:
        ratios = data['ratios'][ref] = {}
        for lang in langs:
            common = {k: r for k, r in summary.items() if lang in r and ref in r}
            rows = list(common.values())
            per_case = {k: r[lang]['median_ns']/r[ref]['median_ns'] for k, r in common.items()}
            blocks = [statistics.geometric_mean(r[lang]['blocks_ns'][b]/r[ref]['blocks_ns'][b]
                                                for r in rows) for b in range(data['metadata']['passes'])]
            wins = {k: sum(a < b for a, b in zip(r[lang]['blocks_ns'], r[ref]['blocks_ns']))
                    for k, r in common.items()}
            ratios[lang] = dict(cases=per_case, improvements=wins,
                                geomean=statistics.geometric_mean(per_case.values()),
                                blocks=blocks, improved_blocks=sum(b < 1 for b in blocks))
            if ref == 'Python' or (lang.startswith('native:') and ref != 'native:sync/new'):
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
    parser.add_argument('--native', choices=['sync', 'async', 'both', 'legacy'],
                        help='Native C series (default both for --all-languages). Legacy requires an old archive.')
    parser.add_argument('--native-only', action='store_true',
                        help='Compare Native C directly without DVM or other timed languages')
    parser.add_argument('--legacy-baseline', action='store_true',
                        help='Compare to the four async kernels supported by the archived --baseline')
    parser.add_argument('--history', type=Path,
                        help='Measure 5ea9af3, --baseline e455cbf, and the candidate with their own runtimes')
    parser.add_argument('--check-baseline', action='store_true',
                        help='Require the original ten dynamic instruction counts on the first build')
    for side in ['candidate', 'baseline', 'history']:
        prefix = '--'+side+'-' if side != 'candidate' else '--'
        if side != 'history':
            parser.add_argument('--'+side, type=Path, default=ROOT if side == 'candidate' else None,
                                help='Source root. Supplying --baseline enables cross tests.')
            parser.add_argument(prefix+'native-disable-pass', action='append', default=[],
                                dest=side+'_native_disable_pass', help='Native C pass to disable, repeatable')
            parser.add_argument(prefix+'native-opt', choices=['0','1','2'], dest=side+'_native_opt')
            parser.add_argument(prefix+'native-c-opt', choices=['0','1','2','3'], dest=side+'_native_c_opt')
        for arg in ['compiler', 'probe', 'host']:
            parser.add_argument(f'--{side}-{arg}', type=Path)
        for arg in ['runtime-flag', 'disable-pass']:
            parser.add_argument(prefix+arg, action='append',
                                default=[], dest=side+'_'+arg.replace('-', '_'))
    opts = parser.parse_args()
    if opts.all_languages and not opts.native:
        opts.native = 'both'
    if opts.native_only:
        if opts.all_languages or opts.check_baseline or opts.history:
            parser.error('--native-only cannot run language, DVM or history comparisons')
        if not opts.native:
            opts.native = 'sync'
    if min(opts.passes, opts.samples) < 1 or min(opts.warmup, opts.js_warmup) < 0:
        parser.error('Need positive counts and non-negative warmup')
    if opts.cpu not in os.sched_getaffinity(0):
        parser.error('Requested CPU not available')
    for side in ('baseline', 'history'):
        if not getattr(opts, side) and any(v for k, v in vars(opts).items() if k.startswith(side + '_')):
            parser.error(f'Specify --{side} to configure that source root')
    if opts.legacy_baseline and not (opts.baseline and opts.native):
        parser.error('--legacy-baseline requires --baseline and a native series')
    if opts.native == 'legacy' and opts.baseline:
        parser.error('Use --legacy-baseline to compare against a legacy tree')
    sides = ['baseline', 'candidate'] if opts.baseline else ['candidate']
    if opts.history:
        if not (opts.baseline and opts.native == 'both' and opts.all_languages):
            parser.error('--history requires --baseline and --all-languages --native both')
        sides.insert(0, 'history')
    for side in sides:
        if getattr(opts, side+'_host') and getattr(opts, side+'_runtime_flag'):
            parser.error('Runtime flags cannot change a prebuilt host')
        if opts.native_only and any(getattr(opts, side+'_'+k) for k in
                                    ('probe', 'host', 'runtime_flag', 'disable_pass')):
            parser.error('DVM-specific options do not apply to --native-only')
        if side != 'history' and any(getattr(opts, side+'_native_'+k) for k in
                                     ('opt', 'c_opt', 'disable_pass')) and (not opts.native or opts.history):
            parser.error('Native pass experiments require --native and are separate from --history')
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
    if opts.history:
        for side, commit in [('history', '5ea9af3'), ('baseline', 'e455cbf')]:
            if not (data['builds'][side]['commit'] or '').startswith(commit):
                raise ValueError(f'Expected {commit} for {side}')
    jobs = {}
    os.sched_setaffinity(0, {opts.cpu})
    if opts.all_languages:
        references(run, opts, jobs, data['builds']['candidate'])
        data['reference_checks'] = {case: check_inputs(run, case, jobs[case, 'C++'][:-1]) for case in CASES}
    if opts.native:
        for side in sides:
            if side != 'history':
                native_jobs(run, opts, jobs, side, data['builds'][side])
    tags = {'history': 'old', 'baseline': 'base', 'candidate': 'new'}
    for case, (n, _) in ([] if opts.native_only else CASES.items()):
        jobs[case, 'Python'] = [sys.executable, HERE / 'python_bench.py', case, n]
        for mode in ('default', 'opt'):
            for side in sides:
                vm = compile_case(run, opts.out / side, case, mode, data['builds'][side], opts.passes)
                for runtime in ([side] if opts.history else sides):
                    label = f'{mode}:{tags[side]}/{tags[runtime]}'
                    jobs[case, label] = [opts.out / runtime / 'host', vm]
    save(opts.out / 'builds.json', data['builds'])
    if opts.check_baseline or opts.history:
        builds = data['builds'][sides[0]]['cases']
        for case, expected in BASELINE_COUNTS.items():
            got = tuple(builds[case+'-'+mode]['dynamic']['instructions'] for mode in ('default', 'opt'))
            if got != expected:
                raise ValueError(f'{case} unexpected dynamic instructions {got}, expected {expected}')
    if opts.history and len(jobs) != 64:
        raise ValueError(f'Expected 64 combinations, got {len(jobs)}')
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
