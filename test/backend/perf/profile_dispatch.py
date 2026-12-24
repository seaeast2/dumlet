"""Test the release loop on one fixed set of .vm files, independently of code generation."""
import argparse
import os
import random
import re
from pathlib import Path
from statistics import geometric_mean, median

from compare import CASES, ROOT, Commands, file_info, save, summarize, trial


def computed_goto(source):
    """Generate a Linux GCC/Clang experiment from the *baseline* normal switch."""
    before, body = source.split('static void dvm_run_loop(', 1)
    head, body = body.split('\t\tswitch (vm->prog->instr[*inst_idx]) {', 1)
    cases, tail = body.split('\n\t\t};', 1)
    pattern = r'^\s*case (0x[0-9a-fA-F]+):'
    values = re.findall(pattern, cases, re.MULTILINE)
    if not values or cases.count('\t\tdefault:') != 1:
        raise ValueError('expected the 5ea9af3 switch')
    labels = re.sub(pattern, r'\nop_\1:', cases, flags=re.MULTILINE)
    labels = labels.replace('\t\tdefault:', 'bad:').replace('break;', 'continue;')
    table = 'static const int offsets[] = {\n'
    for value in values:
        table += f'    [{value}] = &&op_{value} - &&bad,\n'
    # Holes in the sparse table have offset zero, i.e. the original default case.
    table += '''};
        unsigned op = vm->prog->instr[*inst_idx];
        if (op >= sizeof offsets / sizeof *offsets) goto bad;
        goto *(&&bad + offsets[op]);
'''
    return before + 'static void dvm_run_loop(' + head + table + labels + tail


def add_counters(source):
    """Count actual outer dispatches separately from paired instructions."""
    step = 'if (opcode == -1) break;'
    pair = 'if (operand->scale_or_dbgfid) {'
    if source.count(step) != 1 or source.count(pair) != 1:
        raise ValueError('DVM loop changed, update the counters')
    return ('unsigned long long dispatches, pairs;\n' +
            source.replace(step, step + ' ++dispatches;').replace(pair, pair + ' ++pairs;'))


def build(run, opts):
    work = opts.out
    old = opts.baseline.resolve() / 'dvm/dvm.c'
    new = ROOT / 'dvm/dvm.c'
    generated = work / 'computed.c'
    generated.write_text(computed_goto(old.read_text(encoding='latin1')), encoding='latin1')
    counted = work / 'counted.c'
    source = new.read_text(encoding='latin1')
    counted.write_text(add_counters(source), encoding='latin1')
    cache = work / 'cache.c'
    head, body = source.split('/* Route common register moves', 1)
    _, tail = body.split('#endif\n        }\n#endif', 1)
    cache.write_text(head + '#endif' + tail, encoding='latin1')
    # Keep source and link order, flags and timed driver identical across variants.
    makefile = work / 'dispatch.mk'
    makefile.write_text('''include test/backend/perf/bench.mk
PERF_DIR := test/backend/perf/
DVM_SRC := $(subst ./dvm/dvm.c,$(DISPATCH),$(DVM_SRC))
checks:
\tgcc $(DVM_FLAGS) -O3 -DNDEBUG -ffp-contract=off $(RUNTIME_FLAGS) \\
\t    test/backend/perf/profile_checks.c $(DVM_SRC) -lm -o "$(HOST)"
''')
    variants = {'switch': (old, ''), 'fast': (old, '-DDVM_FAST_MOV'),
                'computed': (generated, ''), 'cache': (cache, '-DDVM_DISABLE_PAIRS'),
                'p5': (new, '-DDVM_DISABLE_PAIRS'), 'p6': (new, '')}
    builds = {}
    for name, (src, flags) in variants.items():
        host = work / name
        make = ['make', '-f', makefile, 'RUNTIME_FLAGS=-Idvm ' + flags]
        run(*make, 'host', 'DISPATCH=' + str(src), 'HOST=' + str(host))
        size = run('size', host)[0]['stdout'].splitlines()[1].split()
        builds[name] = dict(source=file_info(src), host=file_info(host), text=int(size[0]))
        if name in ('p5', 'p6'):
            run(*make, 'checks', 'DISPATCH=' + str(counted), 'HOST=' + str(work / (name + '-check')))
    run('make', '-f', makefile, 'checks', 'RUNTIME_FLAGS=-Idvm -DVM_DEBUG_PRINT -Werror=format',
        'DISPATCH=' + str(counted), 'HOST=' + str(work / 'trace-check'))
    return builds


def check(run, work, inputs):
    # Dead code after the final ret exercises conservative load-time checks
    # without executing invalid targets or reading the instruction pointer.
    extras = {'direct': '', 'label': '', 'debug': '', 'budget': '', 'indirect': 'jmp %edi',
              'eip': 'movi %eip, %edx', 'target': 'jmp $1', 'negative': 'jmp $-1',
              'invalid': 'jmp $2147483647', 'loc': '.loc 1 1 1'}
    for compare in ('cmpi %edi, %esi', 'cmpf %xmm0, %xmm1'):
        for jump in ('je', 'jne', 'jg', 'jge', 'jl', 'jle'):
            for mode, extra in extras.items():
                path = work / f'{compare[:4]}-{jump}-{mode}.vm'
                header = '!async_v1\n' if mode == 'budget' else ''
                label = '.Lsecond:\n' if mode == 'label' else ''
                path.write_text(header + f'''.text
.globl main.i
main.i:
    {compare}
{label}    {jump} .Ltake
    movi $0, %eax
    ret
.Ltake:
    movi $1, %eax
    ret
    {extra}
.type main.i, @function
.size main.i, .-main.i
.section .end
''')
                for variant in ('p5', 'p6'):
                    run(work / (variant + '-check'), path, mode, int(variant == 'p6' and mode == 'direct'))
                if mode == 'direct':
                    run(work / 'trace-check', path, mode, '0')
    unaligned = work / 'unaligned.vm'
    unaligned.write_text('''.text
.globl main.i
main.i:
    movi $1, %edi
    movi $13, %esi
    movi %esi, (%edi)
    movi (%edi), %eax
    i2f %eax, %xmm0
    movf %xmm0, %xmm1
    movf %xmm1, 4(%edi)
    movf 4(%edi), %xmm2
    f2i %xmm2, %esi
    cmpi (%edi), %esi
    jne .Lbad
    addi %esi, %eax
    ret
.Lbad:
    movi $0, %eax
    ret
.type main.i, @function
.size main.i, .-main.i
.section .end
''')
    for name in ('switch', 'fast', 'computed', 'cache', 'p5', 'p6'):
        run(work / name, unaligned, 1, 1, expect=26)
    counts = {}
    for case, path in inputs.items():
        rows = []
        for variant in ('p5', 'p6'):
            row = run(work / (variant + '-check'), path, 'count', CASES[case][1])[0]
            rows.append(list(map(int, row['stdout'].split())))
        (original, none, n), (steps, pairs, n2) = rows
        if none or n != n2 or original != steps + pairs:
            raise ValueError(f'{case} mismatched counts {rows}')
        counts[case] = dict(instructions=original, dispatches=steps, pairs=pairs, boundary_bytes=n)
        print(case, counts[case])
    return counts


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--baseline', type=Path, required=True, help='5ea9af3 source root')
    parser.add_argument('--cases', type=Path, required=True, help='compare.py candidate directory')
    parser.add_argument('--cpu', type=int, required=True)
    parser.add_argument('--out', type=Path, required=True)
    parser.add_argument('--seed', type=int, default=20261224)
    parser.add_argument('--passes', type=int, default=5)
    parser.add_argument('--warmup', type=int, default=5)
    parser.add_argument('--samples', type=int, default=9)
    opts = parser.parse_args()
    if min(opts.passes, opts.samples) < 1 or opts.warmup < 0:
        parser.error('invalid repeat count')
    opts.out = opts.out.resolve()
    opts.out.mkdir(parents=True)
    os.sched_setaffinity(0, {opts.cpu})
    run = Commands(opts.out)
    inputs = {name: opts.cases.resolve() / (name + '-opt.vm') for name in CASES}
    data = dict(options=vars(opts), inputs={k: file_info(p) for k, p in inputs.items()},
                builds=build(run, opts), counts=check(run, opts.out, inputs), trials=[], results={})
    rng = random.Random(opts.seed)
    for block in range(opts.passes):
        jobs = [(case, name) for case in CASES for name in data['builds']]
        rng.shuffle(jobs)
        for case, name in jobs:
            args = [opts.out / name, inputs[case]]
            data['trials'].append(trial(run, opts, block, case, name, args))
    print('build', 'text', 'load_ns', *CASES, 'ratio', 'blocks', sep='\t')
    for name, build_info in data['builds'].items():
        rows = [r for r in data['trials'] if r['language'] == name]
        summary = {case: summarize([r for r in rows if r['case'] == case]) for case in CASES}
        result = data['results'][name] = dict(cases=summary, load_ns=median(r['load_ns'] for r in rows))
        base = data['results']['switch']['cases']
        ratios = [summary[k]['median_ns'] / base[k]['median_ns'] for k in CASES]
        result['ratio'] = geometric_mean(ratios)
        result['blocks'] = [geometric_mean(summary[k]['blocks_ns'][b] / base[k]['blocks_ns'][b]
                                           for k in CASES) for b in range(opts.passes)]
        print(name, build_info['text'], result['load_ns'], *[f'{x:.4f}' for x in ratios],
              f"{result['ratio']:.4f}", ','.join(f'{x:.4f}' for x in result['blocks']), sep='\t')
    save(opts.out / 'dispatch.json', data)


if __name__ == '__main__':
    main()
