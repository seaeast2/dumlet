"""Experimental single-path recording versus unpaired CFG lowering."""
import json
import math
import os
from pathlib import Path
import statistics
import tempfile
from run import loop, run, build_vm, PERF


def frames(images, tmp):
    vm = build_vm(Path("out/dumletc"), PERF/"real/resume.dum", tmp/"resume.vm")
    report = tmp/"timings.json"
    samples = {name: [] for name in images}
    for i in range(10):
        for name in sorted(images,reverse=bool(i%2)):
            host = images[name].parent/"host"
            assert run(host,"timed",vm,report) == b"125984"
            data = json.loads(report.read_text())
            stats = data["stats"]
            assert len(data["frames"]) == 64 and stats["peak_bytes"] <= 2048*1024
            assert stats["hits"] and stats["code_bytes"] <= 256*1024
            assert not any(s["guard_exits"] for s in stats["regions"])
            samples[name].append(data)
    for name, runs in samples.items():
        intervals = sorted(ns for row in runs for ns in row["frames"])
        sites = [row["stats"]["regions"] for row in runs]
        print(name,"64-frame replay",dict(
            samples=len(intervals),p95_ns=intervals[math.ceil(.95*len(intervals))-1],
            median_total_ns=statistics.median(row["ns"] for row in runs),
            median_compile_ns=statistics.median(sum(s["compile_ns"] for s in siteset)
                                                for siteset in sites),
            exits=sum(s["guard_exits"] for siteset in sites for s in siteset),
            peak_bytes=max(row["stats"]["peak_bytes"] for row in runs)))
    return samples


def exits(images,tmp):
    report = tmp/"exits.json"
    vm = tmp/"exit.vm"
    # The taken and untaken edges can share a successor later on the path.
    # Vary the direction and retain a store, FLAGS and remainder at the exit.
    for op in ("je","jne","jg","jle","jge","jl"):
        body = ("\tmovi %eax, slot\n\tmodi $7, %eax\n\tcmpi $500, %eax\n"
                f"\t{op} .Lmerge\n\taddi $3, %ecx\n.Lmerge:\n\trem %edx\n"
                "\taddi %edx, %ebx\n\tmovi slot, %edi\n\taddi %edi, %ebx\n")
        vm.write_text(loop(505,body).replace("\tleave","\taddi %ecx, %eax\n\taddi %ebx, %eax\n\tleave")
                      .replace(".section .end",".data\n.balign 4\nslot:\n\t.int 0\n.section .end"))
        host = images["trace"].parent/"host"
        run(host,"state",vm)
        value = "501" if op in ("jg","jle") else "500"
        target = "8" if op in ("je","jg","jge") else "7"
        run(host,"trace-exit",vm,value,target)
        run(images["trace"],"--lightjit=auto","--lightjit-backedges=2",
            f"--lightjit-stats={report}",vm)
        stats = json.loads(report.read_text())["stats"]
        assert any(s["hits"] and s["guard_exits"] for s in stats["regions"]), op
    vm.write_text(loop(2000, "\tmovi %eax, %edx\n\tand $1, %edx\n\tcmpi $0, %edx\n"
                        "\tje .Ljoin\n\tinc %ecx\n.Ljoin:\n")
                  .replace("\tleave","\taddi %ecx, %eax\n\tleave"))
    run(images["trace"],"--lightjit=auto","--lightjit-backedges=2",
        f"--lightjit-stats={report}",vm)
    data = json.loads(report.read_text())
    region = next(s for s in data["stats"]["regions"] if s["kind"]=="loop")
    assert data["runs"][0]["eax"] == 3000
    assert region["attempts"] == 3 and region["guard_exits"] == 24
    assert region["fallback_reason"] == "repeated-guard" and not data["stats"]["live_pages"]
    print("six direction changes and bounded re-recording passed")


def main(tmp):
    os.sched_setaffinity(0,{min(os.sched_getaffinity(0))})
    images = {}
    for name, extra in [("cfg",""),("trace"," -DLJ_TRACE_EXPERIMENT")]:
        directory = tmp/name
        binary = directory/"player"
        run("make","-s","-j3","lightjit",directory/"host",f"LJ_BIN={binary}",f"LJ_OUT={directory}",
            "CFLAGS=-DDVM_DISABLE_PAIRS"+extra,timeout=300)
        images[name] = binary
    exits(images,tmp)
    samples = frames(images,tmp)
    samples["branches"] = {}
    vm = tmp/"branch.vm"
    report = tmp/"branch.json"
    for rare in (False,True):
        # The rare path has a visible effect before rejoining the loop.
        op = "\tprn $65\n" if rare else "\taddi $11, %ecx\n"
        vm.write_text(loop(100000,"\tcmpi $50000, %eax\n\tjne .Ljoin\n"+op+".Ljoin:\n")
                      .replace("\tleave","\taddi %ecx, %eax\n\tleave")
                      .replace("\tmovi $0, %eax","\tmovi $0, %ecx\n\tmovi $0, %eax"))
        for name,binary in images.items():
            output = run(binary,"--repeat=5","--lightjit=auto","--lightjit-backedges=2",
                         f"--lightjit-stats={report}",vm)
            data = json.loads(report.read_text())
            assert output == (b"AAAAA" if rare else b"")
            assert all(row["eax"] == (100000 if rare else 100011) for row in data["runs"])
            region = next(s for s in data["stats"]["regions"] if s["kind"] == "loop")
            if name == "trace":
                assert region["guard_exits"] and region["hits"]
            elif rare:
                assert region["fallback_reason"] == "opcode"
            samples["branches"][name + ("-io" if rare else "-integer")] = data
            print(name, "rare I/O" if rare else "integer", "median ns",
                  statistics.median(row["ns"] for row in data["runs"]),region)
    if "LJ_TRACE_RESULTS" in os.environ:
        Path(os.environ["LJ_TRACE_RESULTS"]).write_text(json.dumps(samples))


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="ljtrace-") as work:
        main(Path(work))
