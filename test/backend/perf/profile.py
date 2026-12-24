"""Aggregate untimed arc-probe counters for compiler-generated .vm programs."""
import argparse
from collections import Counter
import hashlib
import json
from pathlib import Path
import re
import subprocess

PARSER = Path(__file__).resolve().parents[3] / "dvm/dvm_parser.c"
TABLE = PARSER.read_text(errors='replace').split("dvm_opcode_map[] = {", 1)[1].split("};", 1)[0]
OPCODES = re.findall(r'^\s*"(\w+)"', TABLE, re.MULTILINE)


def instructions(text):
    """One PC per instruction, including .loc, excluding labels and data."""
    function = None
    for line_no, raw in enumerate(text.splitlines(), 1):
        fields = raw.split()
        if not fields:
            continue
        if fields[0] == ".globl":
            function = fields[1]
        elif fields[0] in OPCODES or fields[0] == '.loc':
            yield function, line_no, raw.strip()


def profile(probe, vm):
    program = vm.read_bytes()
    source = list(instructions(program.decode('utf8')))
    cmd = [probe, '--profile', vm]
    run = subprocess.run(cmd, capture_output=True, check=True, timeout=90)
    counters = {}
    for line in run.stderr.splitlines():
        if line.startswith((b'DVM_COUNTS ', b'DVM_PROFILE ', b'ARC_HEAP ')):
            tag, body = line.split(b' ', 1)
            counters[tag] = json.loads(body)
    counts = counters[b'DVM_COUNTS']
    info = counters[b'DVM_PROFILE']
    ops, pairs, funcs = Counter(), Counter(), Counter()
    pcs = []
    names = {}
    for pc, opcode, hits, seq in info['pc']:
        fn, line, asm = source[pc]
        op = OPCODES[opcode & 255]
        if asm.split()[0].lstrip('.') != op or not fn:
            raise ValueError(f'{vm} PC {pc} does not match DVM assembly at line {line}')
        name = names[pc] = f'{op}@{opcode:#x}'
        ops[name] += hits
        funcs[fn] += hits
        pcs.append(dict(pc=pc, line=line, function=fn, instruction=asm, hits=hits, sequential=seq))
    for row in pcs:
        if row['sequential']:
            pc = row['pc']
            pairs[names[pc] + ' ' + names[pc+1]] += row['sequential']
    if sum(ops.values()) != counts['instructions'] or sum(info['moves'].values()) != sum(
            n for op, n in ops.items() if op.startswith(('movi@', 'movf@'))):
        raise ValueError(f'{vm} inconsistent instruction or move counts')
    return dict(sha256=hashlib.sha256(program).hexdigest(), counts=counts, heap=counters[b'ARC_HEAP'],
                moves=info['moves'], opcodes=dict(ops.most_common()), pairs=dict(pairs.most_common()),
                functions=dict(funcs.most_common()), pcs=sorted(pcs, key=lambda p: -p['hits']))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--probe', type=Path, default=Path('out/arc-probe'))
    parser.add_argument('--out', type=Path, required=True)
    parser.add_argument('input', type=Path, help='one .vm file or directory containing .vm files')
    args = parser.parse_args()
    files = sorted(args.input.glob('*.vm')) if args.input.is_dir() else [args.input]
    if not files:
        parser.error('no .vm files found')
    results = {}
    for vm in files:
        row = results[vm.name] = profile(args.probe.resolve(), vm)
        print(vm.name, row['counts']['instructions'], 'instructions;', 'top pair',
              next(iter(row['pairs'].items()), None))
    args.out.parent.mkdir(parents=True, exist_ok=True)
    with args.out.open('x') as f:
        json.dump(results, f, indent=2)


if __name__ == '__main__':
    main()
