"""Compare complete, single-tick async computations separately from JIT results.

python3 test/jit/portable.py --bin out --cpu 4 --out out/jit/portable

The output directory must be new. See results.json for the raw samples and
extras.json for the optional Korean summary used by test/jit/report.py.
"""
import argparse
from datetime import datetime
import json
import os
from pathlib import Path
import platform
import random
import shlex
import shutil
import sys

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / 'test/backend/perf'))
import compare
import python_bench
sys.path.pop(0)

NAMES = dict(integer='정수', primes='소수', motion='물체 이동', fib='피보나치 재귀', array='정수 배열')
TARGETS = ('DVM', 'Native C', 'Wasm')


def prepare(run, opts):
    work = opts.out / 'bin'
    work.mkdir()
    compiler = work / 'dumletc'
    shutil.copy2(opts.bin / 'dumletc', compiler)
    # Expand the same runtime sources as the standalone player, without dvmi.c.
    flags = run('make', '--no-print-directory', '-f', 'vm.mk',
                '--eval=portable-runtime: ; @echo $(DVM_FLAGS) $(DVM_SRC)', 'portable-runtime')[0]['stdout']
    vm_flags = shlex.split(flags)
    host = work / 'portable'
    run('gcc', *compare.RELEASE, '-fwrapv', *vm_flags, '-Idvm', HERE / 'portable.c', '-lm', '-o', host)
    versions = {}
    for tool in ['gcc', 'node', os.getenv('DUMLET_CLANG', 'clang'),
                 os.getenv('DUMLET_WASM_VALIDATE', 'wasm-validate')]:
        versions[tool] = run(tool, '--version')[0]['stdout'].splitlines()[0]
    versions['v8'] = run('node', '-p', 'process.versions.v8')[0]['stdout'].strip()
    sources = [Path(__file__), HERE / 'portable.c', HERE / 'portable.mjs', compare.HERE / 'run.c',
               Path(compare.__file__), Path(python_bench.__file__), compiler, host,
               *(ROOT / f for f in vm_flags if f.endswith('.c'))]
    meta = dict(date=datetime.now().astimezone().isoformat(), cpu=opts.cpu, platform=platform.platform(),
                tools=versions, passes=opts.passes, samples=opts.samples, warmup=opts.warmup,
                seeds=opts.seed, quick=opts.quick, compiler_flags=['--verify-ir', '--opt=2'],
                sources=[compare.file_info(p) for p in sources], inputs={}, rejected={},
                git=compare.source_info(run, ROOT))
    jobs = {}
    for case, (n, expected) in compare.CASES.items():
        if getattr(python_bench, case)(n) != expected:
            raise ValueError(f'{case} reference mismatch')
        source = compare.native_source(work, case, sync=False, variable=False)
        vm, c, exe, wasm = [work / (case + suffix) for suffix in ('.vm', '.c', '', '.wasm')]
        cmd = [compiler, *meta['compiler_flags'], source]
        run(*cmd, '--backend=dvm', '--regalloc=linear', '-o', vm)
        run(*cmd, '--backend=native-c', '-o', c)
        run('gcc', '-std=c11', '-O2', '-DNDEBUG', '-ffp-contract=off', '-Idvm', '-DUSE_NATIVE',
            c, 'dvm/dvm_task.c', compare.HERE / 'run.c', '-lm', '-o', exe)
        jobs[case, 'DVM'] = [host, vm]
        jobs[case, 'Native C'] = [exe, n]
        generated, _ = run(*cmd, '--backend=wasm', '-o', wasm, allow_missing_array=case == 'array')
        files = [compare.HERE / (case + '.dum'), source, vm, c, exe]
        if generated['status']:
            if wasm.exists():
                raise ValueError('Wasm failure left an output')
            meta['rejected'][case] = {'Wasm': 'portable backend: unsupported external vmalloc'}
        else:
            files.append(wasm)
            jobs[case, 'Wasm'] = ['node', HERE / 'portable.mjs', wasm]
        meta['inputs'][case] = dict(n=n, answer=expected, files=[compare.file_info(p) for p in files])
    return jobs, meta


def measure(run, opts, jobs, seed):
    rng = random.Random(seed)
    order = list(jobs)
    trials = []
    for block in range(opts.passes):
        rng.shuffle(order)
        for case, target in order:
            trials.append(compare.trial(run, opts, block, case, target, jobs[case, target]))
    result = dict(seed=seed, trials=trials)
    compare.report(result, jobs)
    compare.save(opts.out / f'round-{seed}.json', result)
    return result


def present(opts, jobs, rounds):
    summary = {case: {} for case in compare.CASES}
    count = len(rounds) * opts.passes * opts.samples
    for case, target in jobs:
        records = [r for data in rounds for r in data['trials']
                   if (r['case'], r['language']) == (case, target)]
        values = [n for r in records for n in r['answers']]
        if len(values) != count or set(values) != {compare.CASES[case][1]}:
            raise ValueError(f'{case}/{target} incorrect samples')
        summary[case][target] = compare.summarize(records)
    rows = []
    for case, results in summary.items():
        n, expected = compare.CASES[case]
        text = ' · '.join(f"{target} {results[target]['median_ns']/1000:,.2f} µs"
                          for target in TARGETS if target in results)
        detail = f'n={n:,} · 정답 {expected:,} · 대상별 예열 {opts.warmup}회 후 총 {count}개 표본'
        if 'Wasm' not in results:
            detail += ' · Wasm은 vmalloc 미지원으로 컴파일 거부'
        rows.append(dict(name='비동기 · ' + NAMES[case], metric='틱 1회 중앙값', value=text, detail=detail))
    note = ('비동기 비교는 같은 calc를 async Task main에서 한 번 실행합니다. '
            'DVM은 미리 로드한 VM에서 작업 시작·실행·종료를, Native C와 Wasm은 dumlet_tick 한 번을 잽니다. '
            '모두 정수 출력 콜백이 포함되며 모듈 로드와 작업 풀 초기화·해제는 제외합니다. '
            'Wasm은 Node.js에서 실행하며 이 결과는 동기 JIT 점수에 합산하지 않습니다.')
    return summary, {'async': rows, 'notes': [note]}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--bin', type=Path, default=ROOT / 'out')
    parser.add_argument('--out', type=Path, required=True)
    parser.add_argument('--cpu', type=int, required=True)
    parser.add_argument('--seed', type=int, action='append')
    parser.add_argument('--quick', action='store_true')
    opts = parser.parse_args()
    opts.seed = opts.seed or [20261224, 20261225]
    if len(set(opts.seed)) != len(opts.seed):
        parser.error('duplicate seed')
    if opts.cpu not in os.sched_getaffinity(0):
        parser.error('CPU is unavailable')
    os.sched_setaffinity(0, {opts.cpu})
    opts.passes, opts.warmup, opts.samples = (1, 2, 2) if opts.quick else (5, 50, 9)
    opts.out = opts.out.resolve()
    opts.out.mkdir(parents=True)
    run = compare.Commands(opts.out)
    jobs, meta = prepare(run, opts)
    compare.save(opts.out / 'metadata.json', meta)
    rounds = [measure(run, opts, jobs, seed) for seed in opts.seed]
    summary, extras = present(opts, jobs, rounds)
    for filename, data in [('extras.json', extras), ('results.json', dict(
            metadata=meta, rounds=rounds, summary=summary, **extras))]:
        (opts.out / filename).write_text(json.dumps(data, indent=2, ensure_ascii=False, allow_nan=False,
                                                   default=str) + '\n', encoding='utf-8')
    print(opts.out / 'extras.json')


if __name__ == '__main__':
    main()
