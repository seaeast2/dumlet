"""Pinned Linux measurements. Run without other test jobs."""
import argparse
import hashlib
import json
import math
import os
from pathlib import Path
import platform
import random
import shutil
import statistics
import subprocess
import tempfile
from run import run, build_vm, PERF, CASES


def trials(mode, folder, case, count):
    vm = folder / (case + ".vm")
    report = folder / "timing.json"
    meta = {}
    if mode in ("base", "control", "native", "luajit"):
        if mode == "luajit":
            cmd = ["luajit", "test/lightjit/reference.lua", case, count]
        elif mode == "native":
            cmd = [folder / case, 0, 0, count]
        else:
            cmd = [folder / "base", vm, 0, count]
        samples = []
        process = subprocess.run(list(map(str,cmd)),check=True,capture_output=True,timeout=90)
        for line in process.stderr.splitlines():
            if line.startswith(b"BENCH_LIFETIME "):
                meta["peak_kib"] = int(line.split()[-1])
            if line.startswith(b"BENCH_NS "):
                meta["load_ns"] = int(line.split()[3])
        for line in process.stdout.splitlines():
            ns, answer = map(int,line.split())
            samples.append(dict(ns=ns,eax=answer))
    else:
        if mode == "llvm":
            run(folder/"dumlet-jit", "--jit=auto", f"--repeat={count}",
                f"--jit-stats={report}", PERF/(case+".dum"))
            samples = json.loads(report.read_text())["runs"]
            for sample in samples:
                sample["eax"] = sample["answer"]
        else:
            run(folder/"dvm-lightjit", f"--lightjit={mode}", f"--repeat={count}",
                f"--lightjit-stats={report}", vm)
            result = json.loads(report.read_text())
            samples, meta = result["runs"], result["stats"]
            meta.update(load_ns=result["load_ns"],peak_kib=result["peak_kib"])
            if mode == "auto" and count > 1:
                assert samples[-1]["hits"], (case,mode,result)
    assert len(samples) == count and all(s["eax"] == CASES[case] for s in samples), (case,mode,samples)
    return samples, meta


def main(args, folder):
    cpu = min(os.sched_getaffinity(0)) if args.cpu is None else args.cpu
    os.sched_setaffinity(0,{cpu})
    args.out.mkdir(parents=True,exist_ok=False)
    modes = ["base","control","off","profile","auto","luajit","native"]
    if (args.bin/"dumlet-jit").exists():
        modes.append("llvm")
        shutil.copy2(args.bin/"dumlet-jit",folder)
    shutil.copy2(args.bin/"dvm-lightjit",folder)
    run("make","-f","test/lightjit/base.mk","base",f"WORK={folder}")
    run("strip","-o",folder/"base.strip",folder/"dvm")
    run("strip","-o",folder/"lj.strip",folder/"dvm-lightjit")
    sizes = {name:(folder/(name+".strip")).stat().st_size for name in ("base","lj")}
    info = dict(cpu=cpu, system=platform.platform(), abi=platform.machine(), stripped_bytes=sizes,
                machine=next(line.split(":",1)[1].strip() for line in Path("/proc/cpuinfo").read_text().splitlines()
                             if line.startswith(("model name","Hardware"))),
                jit_sha256=hashlib.sha256((folder/"dvm-lightjit").read_bytes()).hexdigest(),
                source=run("git","rev-parse","HEAD").decode().strip(),
                compiler=run("gcc","--version").decode().splitlines()[0],
                luajit=run("luajit","-v").decode().strip(), vm_sha256={},
                options="--opt=2 --regalloc=linear --verify-ir", runs={},
                flags="-O3 -ffp-contract=off -fwrapv", code_kib=256, memory_kib=2048)
    info["sections"] = {name:run("size",folder/name).decode().splitlines()[1].split()[:3]
                        for name in ("dvm","dvm-lightjit")}
    info["libraries"] = {name:[row.split()[0] for row in run("ldd",folder/name).decode().splitlines()]
                         for name in ("dvm","dvm-lightjit")}
    for case in CASES:
        vm = build_vm(args.bin/"dumletc",PERF/(case+".dum"),folder/(case+".vm"))
        info["vm_sha256"][case] = hashlib.sha256(vm.read_bytes()).hexdigest()
        c = vm.with_suffix(".c")
        run(args.bin/"dumletc","--backend=native-c","--verify-ir","--opt=2",PERF/(case+".dum"),"-o",c)
        run("gcc","-O3","-DNDEBUG","-ffp-contract=off","-fwrapv","-Idvm","-DUSE_SYNC",
            PERF/"run.c",c,"-lm","-o",folder/case)
    with (args.out/"samples.jsonl").open("w") as log:
        for seed in (20261224,20261225):
            jobs = [(case,mode,i) for case in CASES for mode in modes for i in range(5)]
            random.Random(seed).shuffle(jobs)
            times = {(case,mode):[] for case in CASES for mode in modes}
            for case,mode,i in jobs:
                samples,meta = trials(mode,folder,case,16)
                print(json.dumps(dict(seed=seed,case=case,mode=mode,process=i,
                                      samples=samples,stats=meta)),file=log)
                times[case,mode].extend(s["ns"] for s in samples[7:])
            summary = {}
            for case in CASES:
                rows = {}
                for mode in modes:
                    t = sorted(times[case,mode])
                    rows[mode] = dict(median=statistics.median(t),p95=t[math.ceil(len(t)*.95)-1])
                summary[case] = rows
                print(seed,case,{k:v["median"] for k,v in rows.items()},flush=True)
            ratios = {mode:statistics.geometric_mean(summary[c][mode]["median"] /
                                                     summary[c]["auto"]["median"] for c in CASES)
                      for mode in modes}
            print("time / auto",ratios,flush=True)
            info["runs"][seed] = dict(ns=summary, time_over_auto=ratios)
            (args.out/"results.json").write_text(json.dumps(info,indent=2))
        if args.crossover:
            info["crossover"] = {}
            for case in CASES:
                elapsed = {}
                for mode in ("off","auto"):
                    samples,meta = trials(mode,folder,case,1000)
                    print(json.dumps(dict(case=case,mode=mode,samples=samples,stats=meta)),file=log)
                    elapsed[mode] = [s["ns"] for s in samples]
                delta = last = 0
                for i,(a,b) in enumerate(zip(elapsed["auto"],elapsed["off"]),1):
                    delta += a-b
                    if delta >= 0:
                        last = i
                info["crossover"][case] = last+1 if last < 1000 else None
            (args.out/"results.json").write_text(json.dumps(info,indent=2))


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--bin",type=Path,default=Path("out"))
    parser.add_argument("--out",type=Path,required=True)
    parser.add_argument("--cpu",type=int)
    parser.add_argument("--crossover",action="store_true")
    with tempfile.TemporaryDirectory(prefix="ljbench-") as tmp:
        main(parser.parse_args(),Path(tmp))
