"""Record deterministic DVM inputs and compare them to both compiler paths."""
import hashlib
import json
import os
from pathlib import Path
import subprocess
import sys

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
PERF = ROOT / 'test/backend/perf'
sys.path.insert(0, str(PERF))
from compare import CASES
sys.path.pop(0)
FLAGS = ['--backend=dvm', '--opt=2', '--regalloc=linear', '--verify-ir']
BUDGET = dict(integer=120003, motion=80003, primes=90640, fib=150051, array=100019)


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


class Run:
    def __init__(self, build, dest):
        self.dest, self.build = dest, build
        self.jit = build / 'dumlet-jit'
        self.compiler = build / 'dumletc'
        self.commands = dest / 'commands.jsonl'
        self.checks = {}

    def cmd(self, *args, success=True, expect=None):
        env = os.environ.copy()
        if expect is not None:
            env['DUMLET_BENCH_EXPECT'] = str(expect)
        p = subprocess.run(args, cwd=ROOT, env=env, capture_output=True, timeout=60, text=True,
                           encoding='utf8', errors='backslashreplace')
        with self.commands.open('a') as f:
            f.write(json.dumps(dict(argv=list(map(str,args)), expected=expect, status=p.returncode,
                                    stdout=p.stdout, stderr=p.stderr),ensure_ascii=False)+'\n')
        if (success and p.returncode) or (not success and p.returncode!=1):
            raise AssertionError((args,p.returncode,p.stdout[-500:],p.stderr[-1000:]))
        return p

    def note(self, key, count=1):
        self.checks[key]=self.checks.get(key,0)+count

    def program(self, name, code):
        path=self.dest/(name+'.dum')
        path.write_text(code, encoding='utf8')
        return path

    def invoke(self, name, source, *opts, mode='auto', runs=1, answers=None, error=None, output=''):
        path=self.dest/(name+'.json')
        p=self.cmd(self.jit, '--jit='+mode, f'--repeat={runs}', f'--jit-stats={path}', *opts, source,
                   success=not error)
        data=json.loads(path.read_text())
        assert data['mode']==mode and data['live_modules']==0, (name,data)
        assert data['allocations']==data['frees'], (name,data)
        assert p.stdout==output, (name,p.stdout)
        if error:
            assert len(data['errors'])==1 and error in data['errors'][0] and error in p.stderr, (name,data)
            assert len(data['runs'])<runs
        else:
            assert not data['errors'] and len(data['runs'])==runs, (name,data)
            if answers is not None:
                expected=answers if isinstance(answers,list) else [answers]*runs
                assert [v['answer'] for v in data['runs']]==expected, (name,data,expected)
        return data

    def host(self):
        self.cmd('make','-f','test/backend/perf/bench.mk','host','HOST='+str(self.dest/'host'),
                 'RUNTIME_FLAGS=-fwrapv')

    def baseline(self):
        for binary in ('dvm','dumletc','dl'):
            path=self.build/binary
            if path.exists():
                assert 'libLLVM' not in self.cmd('ldd',path).stdout
        results={}
        for case,(n,expected) in CASES.items():
            src=PERF/(case+'.dum')
            vm=self.dest/(case+'.vm')
            dump=self.dest/(case+'-dvm')
            self.cmd(self.compiler,*FLAGS,'--dump-ir='+str(dump),'-o',vm,src)
            other=self.dest/(case+'-plain.vm')
            self.cmd(self.compiler,*FLAGS,'-o',other,src)
            test=self.dest/(case+'-jit')
            data=self.invoke(case+'-compare',src,*FLAGS,'--dump-ir='+str(test),runs=3,answers=expected)
            assert [r['hits'] for r in data['runs']]==[0,1,1], data
            assert vm.read_bytes()==other.read_bytes()==(test/'final.txt').read_bytes()
            for stage in ('optimized.txt','allocated.txt','machine.txt'):
                assert (dump/stage).read_bytes()==(test/stage).read_bytes()
            assert list(test.glob('*.before.ll')) and list(test.glob('*.after.ll'))
            counts=self.cmd(self.build/'arc-probe','--counts',vm).stderr
            stats=json.loads(next(line[11:] for line in counts.splitlines() if line.startswith('DVM_COUNTS ')))
            result=self.cmd(self.dest/'host',vm,'0','2',expect=expected)
            assert [int(x.split()[1]) for x in result.stdout.splitlines()]==[expected]*2
            results[case]=dict(input=n,expected=expected,source=digest(src),vm=digest(vm),**stats)
            self.note('baseline')
        (self.dest/'baseline.json').write_text(json.dumps(results,indent=2))
