"""DVM versus ORC integration, fallback, errors, limits and generated SSA tests."""
import argparse
import json
from pathlib import Path
import platform
import random
import tempfile

from baseline import BUDGET, CASES, FLAGS, PERF, ROOT, Run, digest


def calc(data):
    return next(f for f in data['functions'] if f['name']=='calc.ii')


def transitions(t):
    for case,(_,answer) in CASES.items():
        source=PERF/(case+'.dum')
        for mode in ('off','profile','auto','eager','background'):
            runs=200 if mode=='background' else 4
            d=t.invoke(case+'-'+mode,source,mode=mode,runs=runs,answers=answer)
            hits=[r['hits'] for r in d['runs']]
            if mode in ('off','profile'):
                assert not any(hits) and not d['init_ns'] and not d['code_bytes']
                if mode=='profile':
                    f=calc(d)
                    assert f['completed']==(150049 if case=='fib' else 1)*runs
            else:
                f=calc(d)
                assert f['attempts']==1 and f['eligible'] and f['first_use'] and f['code_bytes'], f
                if mode!='background':
                    assert f['first_use']==(1 if mode=='eager' else 2)
                assert hits==[int(i>=f['first_use']) for i in range(1,runs+1)]
                assert f['hits']==sum(hits)
                if case=='array': assert d['allocations']==sum(hits)
            t.note('transitions')
        d=t.invoke(case+'-llvm0',source,'--jit-llvm-opt=0',mode='eager',answers=answer)
        assert calc(d)['hits']==1
        t.note('transitions')
        for mode in ('off','profile','auto','eager'):
            tag=case+'-budget-'+mode
            d=t.invoke(tag,source,'--jit-budget='+str(BUDGET[case]),mode=mode,runs=3,answers=answer)
            if mode in ('auto','eager'): assert calc(d)['hits']==(2 if mode=='auto' else 3)
            t.invoke(tag+'-low',source,'--jit-budget='+str(BUDGET[case]-1),mode=mode,error='JIT_LIMIT')
            t.note('budgets',2)
    src=PERF/'integer.dum'
    for threshold in (119999,120000,120001):
        d=t.invoke('edge-'+str(threshold),src,'--jit-calls=0','--jit-backedges='+str(threshold),runs=3,
                   answers=CASES['integer'][1])
        assert calc(d)['first_use']==(2 if threshold<=120000 else 3)
        t.note('threshold')
    d=t.invoke('calls',src,'--jit-calls=3','--jit-backedges=0',runs=5,answers=CASES['integer'][1])
    assert calc(d)['first_use']==4
    t.note('threshold')
    src=t.program('two_sites','''int calc(int n) { int a=0; for (int i=0;i<n;i++) a+=i; return a; }
int main(){ int x=calc(0); return x+calc(5); }''')
    d=t.invoke('two-sites',src,'--jit-calls=1','--jit-backedges=0',runs=2,answers=10)
    assert [r['hits'] for r in d['runs']]==[1,2] and calc(d)['attempts']==1
    t.note('threshold')


def fallback(t):
    src=PERF/'integer.dum'
    for i,flags in enumerate((['--opt=0'],['--opt=1'],['--regalloc=stack'],['-d'],
                              ['--jit-ir-bytes=1'],['--jit-fault=bind'],['--jit-max-functions=0'],
                              ['--jit-code-bytes=1'])):
        d=t.invoke(f'fallback-{i}',src,*flags,mode='eager',answers=CASES['integer'][1])
        assert not d['runs'][0]['hits'] and (d['disabled'] or 'JIT_LIMIT' in calc(d)['reason'])
        t.note('fallback')
    arc=t.program('arc','import refcnt;\n'+src.read_text())
    d=t.invoke('arc',arc,'-r','-I','test/lib',mode='eager',answers=CASES['integer'][1])
    assert d['disabled']=='ARC' and d['code_bytes']==0
    t.note('fallback')
    for stage in ('init','verify','link','lookup'):
        d=t.invoke(stage,src,'--jit-fault='+stage,runs=5,answers=CASES['integer'][1])
        f=calc(d)
        assert f['attempts']==1 and not f['hits'] and 'JIT_COMPILE' in f['reason'], f
        t.note('faults')
    for mode in ('auto','eager'):
        d=t.invoke('attack-'+mode,ROOT/'test/async/ok/attack_pair.dum',mode=mode,runs=2,output='220220')
        assert d['disabled']=='async' and not d['compile_ns']
        t.note('fallback')
    for name in ('method','closure','string'):
        src=PERF/'real'/(name+'.dum')
        vm=t.dest/(name+'.vm')
        t.cmd(t.compiler,*FLAGS,'-o',vm,src)
        expected=t.cmd(t.build/'dvm',vm).stdout
        d=t.invoke(name,src,mode='eager',output=expected)
        assert not sum(x['hits'] for x in d['runs']), d
        t.note('fallback')
    program='''void printf(string fmt,int v);
int g=0;
int calc(int n){ g+=n; printf("%d",g); return g; }
int main(){ return calc(2); }'''
    for dynamic in (True,False):
        init='int init(){return 0;} int g=init();' if dynamic else 'int g=0;'
        source=t.program('state-'+str(dynamic),program.replace('int g=0;',init))
        for once in (True,False):
            args=['-init_once'] if once else []
            reset=dynamic and not once
            d=t.invoke(f'state-{dynamic}-{once}',source,*args,runs=3,mode='eager',
                       output='222' if reset else '246',answers=2 if reset else [2,4,6])
            assert not d['code_bytes']
            t.note('globals')
    for opt in ('--jit=no','--jit-depth=0','--repeat=0','--jit-calls=-1','--backend=native-c'):
        t.cmd(t.jit,opt,src,success=False)
        t.note('options')


def safety(t):
    # Preserve the line and UTF-8 column after destroying the frontend session.
    for index,(op,value) in enumerate((('100/n',0),('100%n',0),('(-2147483647-1)/n',-1),
                                       ('1<<n',32),('8>>n',-1),('(int)(1.0f/(float)n)',0))):
        src=t.program('guard'+str(index),f'''void printf(string fmt, int v);
int calc(int n){{
    /* 한글 */ return {op};
}}
int main(){{ printf("%d",7); return calc({value}); }}''')
        for mode in ('off','eager'):
            d=t.invoke(f'guard-{index}-{mode}',src,'--disable-pass=inline',mode=mode,output='7',error='JIT_NUMERIC')
            assert f'{src}:3:' in d['errors'][0], d
            if mode=='eager': assert calc(d)['code_bytes']
            t.note('numeric-errors')
    for index,(op,value,expected) in enumerate((('n+1',2147483647,-2147483648),
            ('n*65537',65537,131073),('n%3',-17,-2),('n>>2',-17,-5),('1<<n',31,-2147483648))):
        src=t.program('number'+str(index),f'int calc(int n){{return {op};}} int main(){{return calc({value});}}')
        for mode in ('off','eager'):
            d=t.invoke(f'number-{index}-{mode}',src,'--disable-pass=inline',mode=mode,answers=expected)
            if mode=='eager': assert calc(d)['hits']==1
            t.note('numeric-values')
    fib=(PERF/'fib.dum').read_text()
    for n,answer in [(0,0),(1,1),(2,1),(9,34),(21,10946),(24,46368)]:
        src=t.program('fib-'+str(n),fib.replace('calc(24)',f'calc({n})'))
        for mode in ('off','eager'):
            d=t.invoke(f'fib-{n}-{mode}',src,'--disable-pass=inline',mode=mode,answers=answer)
            if mode=='eager': assert calc(d)['hits']==calc(d)['attempts']==1
            t.note('recursion')
    for mode in ('off','eager'):
        t.invoke('deep-'+mode,PERF/'fib.dum','--jit-depth=5',mode=mode,error='JIT_LIMIT')
        t.note('depth')
    for name,n in [('past',16),('negative',-1),('wrapped',1073741824)]:
        src=t.program('index-'+name,'int calc(int n){ int[] a=new int[16]; a[n]=1; delete a; return 1; }'
                      +' int main(){ return calc('+str(n)+'); }')
        d=t.invoke('index-'+name,src,'--disable-pass=inline',mode='eager',error='JIT_MEMORY')
        assert d['allocations']==d['frees']==1
        t.note('array-errors')
    d=t.invoke('allocation',PERF/'array.dum','--jit-fault=alloc',mode='eager',error='JIT_MEMORY')
    assert not d['allocations']
    t.note('array-errors')


def generated(t):
    rng=random.Random(20261224)
    for case in range(100):
        a,b,d,k=(rng.randrange(1,16) for _ in range(4))
        inner=rng.randrange(1,5)
        def reference(n):
            x,y=a,b
            for i in range(n):
                for j in range(inner):
                    if (x+i+j)&d:
                        x=(x*y+k)&4095
                    else:
                        y=(y+x+b)&4095
                x,y=y,x
            return x+y*4096
        src=t.program(f'cfg-{case}',f'''int seed=0;
int calc(int n) {{
    int x={a}; int y={b};
    for(int i=0;i<n;i++) {{
        for(int j=0;j<{inner};j++) {{
            if (((x+i+j)&{d})!=0) x=(x*y+{k})&4095;
            else y=(y+x+{b})&4095;
        }}
        int t=x; x=y; y=t;
    }}
    return x+y*4096;
}}
int main(){{ int n=seed; seed++; return calc(n); }}''')
        expected=[reference(i) for i in range(10)]
        vm=src.with_suffix('.vm')
        t.cmd(t.compiler,*FLAGS,'-init_once','-o',vm,src)
        p=t.cmd(t.dest/'host',vm,'0','10')
        assert [int(row.split()[1]) for row in p.stdout.splitlines()]==expected
        d=t.invoke(src.stem,src,'-init_once','--dump-ir='+str(src.with_suffix('.ir')),
                   mode='eager',runs=10,answers=expected)
        assert calc(d)['hits']==10 and calc(d)['attempts']==1
        t.note('generated-inputs',10)


def main():
    suites=dict(transitions=transitions, fallback=fallback, safety=safety, generated=generated)
    parser=argparse.ArgumentParser()
    parser.add_argument('--bin', type=Path, default=ROOT/'out')
    parser.add_argument('--out', type=Path, required=True)
    parser.add_argument('--suite', choices=['all','baseline',*suites], default='all')
    args=parser.parse_args()
    args.out.mkdir(parents=True, exist_ok=True)
    dest=Path(tempfile.mkdtemp(prefix='jit-',dir=args.out.resolve()))
    print(dest,flush=True)
    t=Run(args.bin.resolve(),dest)
    env={'machine':platform.platform(),'tools':{f:digest(t.build/f) for f in ('dumletc','dumlet-jit','dvm')}}
    (dest/'environment.json').write_text(json.dumps(env,indent=2))
    passed=False
    try:
        if args.suite in ('all','baseline','generated'):
            t.host()
        if args.suite in ('all','baseline'):
            t.baseline()
        for name,fn in suites.items():
            if args.suite in ('all',name):
                fn(t)
                print(name,'passed',flush=True)
        passed=True
    finally:
        data=dict(checks=t.checks,total=sum(t.checks.values()),passed=passed)
        (dest/'summary.json').write_text(json.dumps(data,indent=2))
        print(data)


if __name__=='__main__':
    main()
