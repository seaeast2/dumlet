"""Interleave recursive codegen variants on identical bytecode (Linux x86-64)."""
import argparse
import collections
import gzip
import hashlib
import json
import math
import os
import random
import re
import statistics
import tempfile
from pathlib import Path

from bench import trials
from recursion import tree
from run import run, build_vm, CASES, PERF, TARGETS


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def variant(root, mask, source, target="x86_64"):
    if target=="x86_64":
        cc, flags, lib, prefix = "cc", [], Path("out/lightjit"), []
    else:
        triple,qemu,options = TARGETS[target]
        cc,flags,lib = triple+"-gcc",options.split(),Path("out")/target
        prefix = [*qemu,"-L","/usr/"+triple]
    # Only the emitter reads LJ_REC. Keep the decoder, driver and flags fixed.
    obj = root / "emit.o"
    run(cc, *flags, "-std=gnu99", "-D_GNU_SOURCE", "-fno-strict-aliasing",
        "-Idvm/include", "-Idvm/allocator", "-Idvm_ffi/include", "-I.", "-Idvm",
        "-DDVM_ENABLE_LIGHTJIT", "-O3", "-ffp-contract=off", "-fwrapv",
        f"-DLJ_REC={mask}", "-c", "dvm/lightjit/emit.c", "-o", obj)
    runner = root / f"v{mask}"
    run(cc,*flags,lib/"obj/dvm/dvmi.o",obj,lib/"libdvm-lightjit.a","-lm","-o",runner)
    run(cc,*flags,lib/"obj/test/lightjit/host.o","test/lightjit/abi.S",obj,
        lib/"libdvm-lightjit.a","-lm","-o",root/"host")
    dump = root/"body.bin"
    info = run(*prefix,root/"host","recursion",source,dump).decode().splitlines()
    if prefix:
        return runner,dump.stat().st_size
    # Count static memory instructions, including spills. LEA computes an
    # address and never touches memory. The final ret includes exit stubs.
    pcs = [tuple(map(int,line.split()[1:])) for line in info if line.startswith("pc ")]
    dis = run("objdump","-b","binary","-m","i386:x86-64","-D","-Mintel",
              "--no-show-raw-insn",dump).decode()
    accesses = []
    for line in dis.splitlines():
        m = re.match(r"\s*([0-9a-f]+):\s+(\w+)\s*(.*)",line)
        if m and (m[2] in ("push","pop","ret") or ("[" in m[3] and m[2]!="lea")):
            accesses.append(int(m[1],16))
    ranges = []
    pcs.insert(0,(-1,0,0))
    for i,(pc,op,start) in enumerate(pcs):
        end = pcs[i+1][2] if i+1<len(pcs) else dump.stat().st_size
        ranges.append(dict(pc=pc,op=op,begin=start,end=end,
                           memory=sum(start<=a<end for a in accesses)))
    return runner, ranges


def latency(root):
    os.sched_setaffinity(0,{min(os.sched_getaffinity(0))})
    vm=build_vm(Path("out/dumletc"),PERF/"fib.dum",root/"fib.vm")
    exe=root/"latency"
    run("cc","-O3","-D_GNU_SOURCE","-DDVM_ENABLE_LIGHTJIT","-Idvm","-Idvm/include",
        "-Idvm/allocator","-Idvm_ffi/include","test/lightjit/first_entry.c",
        "out/lightjit/libdvm-lightjit.a","-Wl,--wrap=lj_publish","-lm","-o",exe)
    rows=[list(map(int,run(exe,vm).split())) for _ in range(45)]
    return {name:dict(median=statistics.median(samples), samples=samples)
            for name,samples in zip(("entry_ns","compile_ns","first_run_ns"),zip(*rows))}


def counters(root):
    vm=build_vm(Path("out/dumletc"),PERF/"fib.dum",root/"fib.vm")
    result={}
    os.sched_setaffinity(0,{min(os.sched_getaffinity(0))})
    for mask in [0,1,2,3,4,5,6,7,9,15]:
        variant(root,mask,vm)
        exe=root/"counters"
        run("cc","-O3","-D_GNU_SOURCE","-DDVM_ENABLE_LIGHTJIT","-Idvm","-Idvm/include",
            "-Idvm/allocator","-Idvm_ffi/include","test/lightjit/counters.c",root/"emit.o",
            "out/lightjit/libdvm-lightjit.a","-lm","-o",exe)
        events = {name:[] for name in ("cycles","instructions","branches","misses")}
        for line in run(exe,vm).decode().splitlines():
            i,n=map(int,line.split())
            events[list(events)[i]].append(n/32)
        assert all(len(values)==5 for values in events.values())
        result[mask]=events
        print(mask,{k:statistics.median(v) for k,v in events.items()},flush=True)
    return result


def arm(root,target):
    # Verify the generic return path first. Time only the guest VM body.
    # These are emulator measurements and must never gate hardware rollout.
    triple,qemu,_ = TARGETS[target]
    vm = build_vm(Path("out/dumletc"),PERF/"fib.dum",root/"fib.vm")
    report = root/"stats.json"
    result = {}
    for mask in (0,7):
        exe,size = variant(root,mask,vm,target)
        samples = []
        for _ in range(5):
            run(*qemu,"-L","/usr/"+triple,exe,"--lightjit=auto","--repeat=16",
                f"--lightjit-stats={report}",vm)
            data=json.loads(report.read_text())
            assert all(row["eax"]==46368 and row["hits"] for row in data["runs"])
            region=data["stats"]["regions"][0]
            assert not region["guard_exits"] and region["code_bytes"]==size
            samples.extend(row["ns"] for row in data["runs"][7:])
        assert len(samples)==45
        result[mask]=dict(code=size,sha256=digest(exe),samples=samples,median=statistics.median(samples))
        print(target,mask,size,result[mask]["median"],flush=True)
    return result


def benchmark(options, root):
    os.sched_setaffinity(0,{min(os.sched_getaffinity(0))})
    options.out.mkdir(parents=True,exist_ok=False)
    tests = {case:(build_vm(Path("out/dumletc"),PERF/(case+".dum"),root/(case+".vm")),answer)
             for case,answer in CASES.items()}
    for name,sites,n,answer in [("unary",1,24,24),("deep",1,1024,1024),
                                 ("binary",2,17,65536),("ternary",3,11,59049),
                                 ("four",4,9,65536)]:
        path = root/(name+".vm")
        path.write_text(tree(sites,n))
        tests[name] = path,answer
    report = root/"stats.json"
    bins = {"base":options.base, "control":options.base, "auto":Path("out/dvm-lightjit")}
    maps = {}
    for mask in [0,1,2,3,4,5,6,7,9,15]:
        key = str(mask)
        bins[key],maps[key] = variant(root,mask,tests["fib"][0])
    summary = dict(cpu=min(os.sched_getaffinity(0)), compiler=run("cc","--version").decode().splitlines()[0],
                   sha256={k:digest(v) for k,v in bins.items()},
                   vm_sha256={k:digest(v[0]) for k,v in tests.items()},
                   layout=maps, runs={})
    with gzip.open(options.out/"samples.jsonl.gz","wt") as raw:
        for seed in (20261224,20261225):
            jobs = []
            for case in tests:
                modes = ["base","control","auto"]
                if case=="fib":
                    modes += ["luajit"]
                if case=="fib" or case not in CASES:
                    modes += list(maps)
                jobs.extend((case,mode,rep) for mode in modes for rep in range(5))
            random.Random(seed).shuffle(jobs)
            times = collections.defaultdict(list)
            for case, mode, rep in jobs:
                vm,answer = tests[case]
                if mode=="luajit":
                    rows,stats = trials(mode,root,case,16)
                else:
                    run(bins[mode],"--lightjit=auto","--repeat=16",f"--lightjit-stats={report}",vm)
                    stats = json.loads(report.read_text())
                    rows = stats.pop("runs")
                    assert len(rows)==16 and all(s["eax"]==answer for s in rows)
                    assert all(s["hits"] for s in rows[7:]), (mode,case,stats)
                    assert not any(s["guard_exits"] for s in stats["stats"]["regions"]), (mode,case,stats)
                print(json.dumps(dict(seed=seed,case=case,mode=mode,rep=rep,
                                      samples=rows,stats=stats)),file=raw)
                times[case,mode].extend(s["ns"] for s in rows[7:])
            result = {k:{} for k in tests}
            for (case,mode),values in sorted(times.items()):
                assert len(values)==45
                result[case][mode] = dict(median=statistics.median(values),
                    p95=sorted(values)[math.ceil(.95*len(values))-1])
            for case,modes in result.items():
                print(seed,case,{m:d["median"] for m,d in modes.items()},flush=True)
            summary["runs"][seed] = result
            (options.out/"results.json").write_text(json.dumps(summary,indent=2)+"\n")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--base",type=Path)
    parser.add_argument("--arm",action="store_true")
    parser.add_argument("--counters",action="store_true")
    parser.add_argument("--latency",action="store_true")
    parser.add_argument("--out",type=Path,required=True)
    with tempfile.TemporaryDirectory(prefix="lj-rec-") as tmp:
        opts=parser.parse_args()
        if opts.latency:
            opts.out.write_text(json.dumps(latency(Path(tmp)),indent=2)+"\n")
        elif opts.counters:
            opts.out.write_text(json.dumps(counters(Path(tmp)),indent=2)+"\n")
        elif opts.arm:
            opts.out.write_text(json.dumps({t:arm(Path(tmp),t) for t in ("aarch64","arm926")},indent=2)+"\n")
        elif opts.base:
            benchmark(opts,Path(tmp))
        else:
            parser.error("--base is required for x86-64")
