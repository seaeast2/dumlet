"""Experimental single-path recording versus unpaired CFG lowering."""
import json
from pathlib import Path
import statistics
import tempfile
from run import loop, run


def main(tmp):
    images = {}
    for name, extra in [("cfg",""),("trace"," -DLJ_TRACE_EXPERIMENT")]:
        directory = tmp/name
        binary = directory/"player"
        run("make","-s","-j3","lightjit",f"LJ_BIN={binary}",f"LJ_OUT={directory}",
            "CFLAGS=-DDVM_DISABLE_PAIRS"+extra,timeout=300)
        images[name] = binary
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
            print(name, "rare I/O" if rare else "integer", "median ns",
                  statistics.median(row["ns"] for row in data["runs"]),region)


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="ljtrace-") as work:
        main(Path(work))
