"""Generate unique nested programs and check each against a Python reference."""
import argparse
from collections import Counter
from concurrent.futures import ThreadPoolExecutor
from dataclasses import dataclass
import json
from pathlib import Path
import re
import subprocess
import sys
import tempfile

import control
import objects
import reject
import storage
import tasks

ROOT = Path(__file__).resolve().parents[2]
sys.path.append(str(ROOT / 'test/native'))
from native_tools import EXE, Toolchain

CLOCK = ROOT / 'test/async/traces/default.clock'
FAMILIES = {'control': (control, 160), 'storage': (storage, 96),
            'objects': (objects, 96), 'tasks': (tasks, 96), 'reject': (reject, 64)}
BACKENDS = ('dvm', 'jit', 'native-c', 'wasm')
DVM_MODES = {'stack': ['--opt=0', '--regalloc=stack'],
             'linear': ['--opt=2', '--regalloc=linear']}


def check(ok, message):
    if not ok:
        raise AssertionError(message)


@dataclass(frozen=True)
class Case:
    group: str
    name: str
    source: str
    expected: int = None
    line: int = None
    diagnostic: str = None
    repaired: str = None

    @property
    def targets(self):
        if self.group == 'reject':
            return ('dvm',)
        if self.group == 'tasks':
            return BACKENDS
        return ('dvm', 'jit', 'native-c')


def corpus():
    names, shapes = set(), {}
    for group, (generator, count) in FAMILIES.items():
        rows = list(generator.cases())
        check(len(rows) == count, f'{group} expected {count} programs, got {len(rows)}')
        for slug, source, *values in rows:
            name = f'{group}-{slug}'
            check(re.fullmatch('[a-z0-9-]+', name) and name not in names, name)
            names.add(name)
            # Do not inflate the corpus with whitespace or literal variations.
            shape = re.sub(r'\s+|\d+', '', source)
            check(shape not in shapes, f'{name} duplicates {shapes.get(shape)}')
            shapes[shape] = name
            if group == 'reject':
                yield Case(group, name, source, None, *values)
            else:
                expected, = values
                check(type(expected) is int and -(2**31) <= expected < 2**31, name)
                yield Case(group, name, source, expected)


def run(*args, status=0, timeout=30):
    p = subprocess.run(args, cwd=ROOT, capture_output=True, timeout=timeout)
    if p.returncode != status:
        message = (p.stdout+p.stderr).decode(errors='replace')[:2000]
        raise AssertionError(f'{list(map(str, args))} returned {p.returncode}, expected {status}\n{message}')
    return p


class Suite:
    def __init__(self, args, work, backends):
        self.work = work
        self.backends = backends
        build = args.bin.resolve()
        self.compiler = build / ('dumlet.exe' if EXE else 'dumletc')
        self.vm = build / ('dvm'+EXE)
        self.jit = build / ('dumlet-jit'+EXE)
        self.tools = Toolchain(args.cc)
        self.hosts = {}

    def host(self, asynchronous):
        sources = (['test/async/native/host.c', 'dvm/dvm_task.c'] if asynchronous
                   else ['test/native/host.c'])
        files = []
        for path in sources:
            obj = self.work / (('async-' if asynchronous else 'sync-')+Path(path).stem+'.obj')
            run(*self.tools.compile(path, obj, 2, defines=['NDEBUG']), timeout=90)
            files.append(obj)
        self.hosts[asynchronous] = files

    def compile(self, source, output, *flags, status=0):
        return run(self.compiler, '--verify-ir', *flags, '-o', output, source, status=status)

    def rejection(self, case, src, tag, flags):
        fixed = src.with_name('repaired.dum')
        fixed.write_text(case.repaired, encoding='utf8')
        self.compile(fixed, src.with_name(tag+'-repaired.vm'), *flags)
        output = src.with_name(tag+'.vm')
        p = self.compile(src, output, *flags, status=1)
        error = (p.stdout+p.stderr).decode(errors='replace')
        pattern = re.escape(src.name) + rf' : {case.line}:\d+ ' + re.escape(case.diagnostic)
        check(re.search(pattern, error) and not output.exists(),
              f'{tag} expected {case.diagnostic} on line {case.line}, got {error[:500]}')

    def interpreted(self, src, tag, flags, asynchronous):
        output = src.with_name(tag+'.vm')
        self.compile(src, output, *flags)
        options = ['--async-trace', '--async-clock='+str(CLOCK)] if asynchronous else []
        return run(self.vm, *options, output)

    def compiled(self, src, asynchronous):
        source = src.with_suffix('.c')
        self.compile(src, source, '--backend=native-c', '--opt=2')
        obj, exe = src.with_suffix('.obj'), src.with_name('program'+EXE)
        run(*self.tools.compile(source, obj, 2, defines=['NDEBUG']), timeout=90)
        run(*self.tools.link([obj, *self.hosts[asynchronous]], exe), timeout=90)
        return run(exe, CLOCK, 'ok') if asynchronous else run(exe, 'once')

    def wasm(self, src):
        binary = src.with_suffix('.wasm')
        self.compile(src, binary, '--backend=wasm', '--opt=2')
        run('wasm-validate', binary)
        return run('node', 'test/async/wasm/host.mjs', binary, CLOCK, 'ok')

    def machine(self, case, src, mode):
        direct = case.group in ('control', 'storage')
        repeats = 3 if direct else 1
        stats = src.with_name(mode+'.json')
        opts = ['--disable-pass=inline', '--jit-calls=1', '--jit-backedges=0'] if direct else []
        result = run(self.jit, '--verify-ir', '--jit='+mode, f'--repeat={repeats}',
                     '--jit-stats='+str(stats), *opts, src)
        data = json.loads(stats.read_text(encoding='utf8'))
        check(result.stdout == str(case.expected).encode()*repeats,
              f'{mode}: output {result.stdout!r}, expected {case.expected} x {repeats}')
        check(data['mode'] == mode and not data['errors'] and data['live_modules'] == 0
              and len(data['runs']) == repeats, f'bad JIT state in {stats}')
        check(data['allocations'] == data['frees'], f'unreleased JIT memory in {stats}')
        hits = [row['hits'] for row in data['runs']]
        if case.group == 'tasks':
            check(data['disabled'] == 'async' and hits == [0] and not data['compile_ns'], stats)
            return
        check([row['answer'] for row in data['runs']] == [case.expected]*repeats, stats)
        if direct:
            calc, = [fn for fn in data['functions'] if fn['name'] == 'calc.ii']
            expected_hits = [0, 1, 1] if mode == 'auto' else [1, 1, 1]
            check(hits == expected_hits and calc['hits'] == sum(hits) and calc['attempts'] == 1,
                  f'expected {expected_hits} in {stats}, got {hits}, {calc}')
            if case.name.startswith('storage-array-'):
                check(data['allocations'] == sum(hits), stats)

    def execute(self, case):
        folder = self.work / case.name
        folder.mkdir()
        src = folder / 'input.dum'
        src.write_text(case.source, encoding='utf8')
        attempts = []
        try:
            trace = None
            asynchronous = case.group == 'tasks'
            for backend in self.backends:
                if backend not in case.targets:
                    continue
                if backend == 'jit':
                    modes = ['eager', 'auto'] if case.group in ('control', 'storage') else ['eager']
                    for mode in modes:
                        self.machine(case, src, mode)
                        attempts.append(f'jit-{mode}')
                    continue
                if backend == 'dvm' and case.group == 'reject':
                    for tag, flags in DVM_MODES.items():
                        self.rejection(case, src, tag, flags)
                        attempts.append(f'reject-{tag}')
                    continue
                modes = DVM_MODES if backend == 'dvm' else {backend: []}
                for tag, flags in modes.items():
                    if backend == 'dvm':
                        p = self.interpreted(src, tag, flags, asynchronous)
                    elif backend == 'native-c':
                        p = self.compiled(src, asynchronous)
                    else:
                        p = self.wasm(src)
                    check(p.stdout == str(case.expected).encode(),
                          f'{tag} output {p.stdout!r}, expected {case.expected}')
                    if asynchronous:
                        # Compare every create/wait/resume/finish event, not just the last value.
                        if trace is None:
                            trace = (p if backend == 'dvm' else self.interpreted(
                                src, 'reference', DVM_MODES['linear'], True)).stderr.splitlines()
                            check(any(b' wait ' in line for line in trace) and
                                  any(int(line.split()[0]) > 0 and b' resume ' in line for line in trace)
                                  and b' finish ' in trace[-1], f'missing suspension or completion: {tag}')
                        check(p.stderr.splitlines() == trace, f'{tag} scheduler trace differs from DVM')
                    elif backend == 'native-c':
                        report, = [json.loads(line[10:]) for line in p.stderr.splitlines()
                                   if line.startswith(b'DN_REPORT ')]
                        check(report['result'] == case.expected and not report['live'], report)
                    attempts.append(tag)
            check(attempts, 'no applicable target')
            return attempts, None
        except (AssertionError, OSError, ValueError, KeyError, subprocess.TimeoutExpired) as error:
            (folder / 'failure.txt').write_text(str(error), encoding='utf8')
            return attempts, str(error)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--bin', type=Path, default=ROOT / 'out')
    parser.add_argument('--out', type=Path, default=ROOT / 'out/nested')
    parser.add_argument('--backend', choices=[*BACKENDS, 'all'], default='dvm')
    parser.add_argument('--group', choices=FAMILIES)
    parser.add_argument('--case', help='Exact case name printed by --list')
    parser.add_argument('--list', action='store_true')
    parser.add_argument('--jobs', type=int, default=4)
    parser.add_argument('--cc')
    args = parser.parse_args()
    backends = BACKENDS if args.backend == 'all' else (args.backend,)
    selected = [c for c in corpus() if (not args.group or args.group == c.group)
                and (not args.case or args.case == c.name) and set(c.targets).intersection(backends)]
    if not selected or args.jobs < 1:
        parser.error('select at least one applicable program and use a positive job count')
    if args.list:
        for case in selected:
            print(case.name, case.diagnostic or case.expected)
        return
    args.out.mkdir(parents=True, exist_ok=True)
    work = Path(tempfile.mkdtemp(prefix=args.backend+'-', dir=args.out.resolve()))
    print(work, flush=True)
    suite = Suite(args, work, backends)
    if 'native-c' in backends:
        for asynchronous in {c.group == 'tasks' for c in selected if 'native-c' in c.targets}:
            suite.host(asynchronous)
    counts, failures = Counter(), {}
    with ThreadPoolExecutor(max_workers=args.jobs) as pool, (work/'cases.jsonl').open('w', encoding='utf8') as log:
        for case, (attempts, error) in zip(selected, pool.map(suite.execute, selected)):
            counts.update(attempts)
            if error is not None:
                failures[case.name] = error
                if len(failures) <= 5:
                    print(f'{case.name}: {error[:500]}', file=sys.stderr, flush=True)
            row = dict(case=case.name, expected=case.expected, diagnostic=case.diagnostic,
                       line=case.line, checks=attempts, error=error)
            print(json.dumps(row, ensure_ascii=False), file=log, flush=True)
    result = dict(programs=len(selected), groups=Counter(c.group for c in selected),
                  passed=len(selected)-len(failures), checks=counts, failed=list(failures))
    (work/'summary.json').write_text(json.dumps(result, indent=2)+'\n')
    print(f"nested {args.backend}: {result['passed']}/{len(selected)} programs, "
          f"{sum(counts.values())} checks, {len(failures)} failures")
    if failures:
        raise SystemExit(1)


if __name__ == '__main__':
    main()
