"""Confirm non-recursive regressions with balanced, interleaved triplets."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import random
import statistics
import tempfile
from run import run, build_vm, PERF, CASES


def compare(baseline, result, root):
    os.sched_setaffinity(0,{min(os.sched_getaffinity(0))})
    builds = {"base":baseline, "auto":Path(".")}
    for mode, path in builds.items():
        run("cc","-O3","-D_GNU_SOURCE","-DDVM_ENABLE_LIGHTJIT",
            *["-I"+str(path/d) for d in ("dvm","dvm/include","dvm/allocator","dvm_ffi/include")],
            "test/lightjit/recursion_pages.c",path/"out/lightjit/libdvm-lightjit.a",
            "-lm","-o",root/mode)
    images, digest = {}, {}
    for case in CASES:
        if case=="fib":
            continue
        vm=build_vm(Path("out/dumletc"),PERF/(case+".dum"),root/(case+".vm"))
        pages=[run(root/mode,vm) for mode in builds]
        assert pages[0] and pages[0]==pages[1],case
        images[case]=vm
        digest[case]=hashlib.sha256(pages[0]).hexdigest()
    builds["control"]=baseline
    stats=root/"runs.json"
    data={"code":digest, "sha256":{k:hashlib.sha256((p/"out/dvm-lightjit").read_bytes()).hexdigest()
                                  for k,p in builds.items()}, "runs":{}}
    for seed in (20261224,20261225):
        rng=random.Random(seed)
        rows={case:{m:[] for m in builds} for case in images}
        # Nine independent sets of five processes. Rotate first position,
        # and reverse the order on alternate triplets to control drift.
        for rep in range(45):
            order=list(builds)
            order=order[rep%3:]+order[:rep%3]
            if rep%2:
                order.reverse()
            for case in rng.sample(list(images),len(images)):
                for m in order:
                    run(builds[m]/"out/dvm-lightjit","--lightjit=auto","--repeat=16",
                        f"--lightjit-stats={stats}",images[case])
                    report=json.loads(stats.read_text())
                    samples=report["runs"]
                    assert all(s["eax"]==CASES[case] for s in samples)
                    assert all(s["hits"] for s in samples[7:])
                    assert not any(s["guard_exits"] for s in report["stats"]["regions"])
                    rows[case][m].append([s["ns"] for s in samples[7:]])
        for case,groups in rows.items():
            print(seed,case,{m:statistics.median(t for block in batches for t in block)
                             for m,batches in groups.items()},flush=True)
        data["runs"][seed]=rows
    result.write_text(json.dumps(data)+"\n")


if __name__=="__main__":
    parser=argparse.ArgumentParser()
    parser.add_argument("--baseline",required=True,type=Path)
    parser.add_argument("--out",required=True,type=Path)
    args=parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="rec-check-") as tmp:
        compare(args.baseline,args.out,Path(tmp))
