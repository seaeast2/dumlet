"""Check -d fallback and inspect the same VM code in the existing ddb."""
import argparse
from pathlib import Path
import re
import subprocess
import tempfile

from baseline import ROOT, Run


def smoke(t):
    src = t.program('debug', '''void printf(string fmt,int v);
int calc(int n) {
    int x = 0;
    for(int i=0;i<n;i++) {
        x += i;
    }
    return x;
}
int main() {
    int sum = calc(10);
    printf("%d",sum);
    return sum;
}
''')
    vm = src.with_suffix('.vm')
    dump = t.dest / 'ir'
    t.cmd(t.compiler, '--backend=dvm', '-d', '--verify-ir', '-o', vm, src)
    assert t.cmd(t.build / 'dvm', vm).stdout == '45'
    normal = t.invoke('normal', src, mode='eager', answers=45, output='45')
    assert normal['runs'][0]['hits'] == 1 and normal['code_bytes'], normal
    debug = t.invoke('debug', src, '-d', '--verify-ir', '--dump-ir=' + str(dump),
                     mode='eager', answers=45, output='45')
    assert debug['disabled'] == 'debug' and not debug['runs'][0]['hits'], debug
    assert not any(debug[k] for k in ('init_ns', 'compile_ns', 'code_bytes')), debug
    assert vm.read_bytes() == (dump / 'final.txt').read_bytes()
    commands = 'b debug.dum 7\nb debug.dum 11\nr\nl\np\nc\nl\np\nc\nexit\n'
    (t.dest / 'ddb.in').write_text(commands)
    proc = subprocess.run([t.build / 'ddb', '--source-dir', t.dest, vm], cwd=ROOT,
                          input=commands, capture_output=True, timeout=10,
                          encoding='utf8', errors='backslashreplace')
    (t.dest / 'ddb.log').write_text(proc.stdout + proc.stderr, encoding='utf8')
    proc.check_returncode()
    _, first, tail = proc.stdout.partition('debug.dum line : 7')
    callee, second, caller = tail.partition('debug.dum line : 11')
    assert first and second, proc.stdout
    assert re.findall(r'call stack : (\S+)', callee) == ['main.i', 'calc.ii'], callee
    assert re.search(r'(?m)^=> +7 +return x;', callee), callee
    assert re.search(r'int x offset : \d+ value : 45\b', callee), callee
    assert re.search(r'int n offset : \d+ value : 10\b', callee), callee
    assert re.findall(r'call stack : (\S+)', caller) == ['main.i'], caller
    assert re.search(r'(?m)^=> +11 +printf', caller), caller
    assert re.search(r'int sum offset : \d+ value : 45\b', caller), caller
    assert re.findall(r'(?m)^45', proc.stdout) == ['45'] and re.search(r'(?m)^45', caller), caller


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('--bin', type=Path, default=ROOT / 'out')
    parser.add_argument('--out', type=Path, default=ROOT / 'out/jit/tests')
    args = parser.parse_args()
    args.out.mkdir(parents=True, exist_ok=True)
    dest = Path(tempfile.mkdtemp(prefix='debugger-', dir=args.out.resolve()))
    print(dest, flush=True)
    smoke(Run(args.bin.resolve(), dest))
    print('JIT debug fallback and ddb breakpoints, stack, locals and output passed')
