"""Compare the full guest allocation, ARC and destructor histories of the same VMs."""
import argparse
import json
from pathlib import Path
import subprocess
import sys
import tempfile


def failures(work, probe):
    from run import loop
    source = work / "error.vm"
    for tail, message in [
        ("call decref", "ARC refcount underflow"),
        ("call arc_unpin", "ARC unbalanced unpin"),
        ("call vmfree\n\tcall incref", "ARC invalid or freed reference"),
        ("call arc_pin\n\tcall vmfree", "ARC invalid or protected free"),
        ("movi $9, %esi\n\tcall arc_array", "ARC invalid reference array"),
    ]:
        # Execute the very same native store loop before the failing host call.
        vm = loop(30, "\tmovi %eax, (%ebx)\n").replace(
            "\tmovi $0, %eax", "\tmovi $8, %edi\n\tmovi $0, %esi\n\tcall vmalloc\n"
            "\tmovi %eax, %ebx\n\tmovi $0, %eax")
        source.write_text("!arc_v2\n" + vm.replace("\tleave", "\tmovi %ebx, %edi\n\t"+tail+"\n\tleave"))
        history = []
        for exe, flags in [("out/arc-probe",[]),(probe,["--lightjit=auto","--lightjit-backedges=1"])]:
            p = subprocess.run([exe,"--trace","--expect-error",message,*flags,"-r",source],
                               timeout=10,capture_output=True)
            assert p.returncode == 71 and message.encode() in p.stderr, (message,p)
            history.append((p.stdout,p.stderr))
        assert history[0] == history[1], history
    print("ARC: five identical failure diagnostics and heap histories")


def audit(work, probe):
    failures(work, probe)
    cases = work / "matrix"
    subprocess.run([sys.executable, "test/backend/arc/run.py", "--bin", "out",
                    "--out", cases, "--probe", "--all-modes"], check=True)
    report = work / "stats.json"
    executions = hits = events = 0
    for vm in sorted(cases.rglob("out.vm")):
        def run(exe, *flags):
            return subprocess.run([exe, "--trace", *flags, "-r", vm], capture_output=True,
                                  timeout=20, check=True)
        base = run("out/arc-probe")
        native = run(probe, "--lightjit=auto", "--lightjit-calls=1", "--lightjit-backedges=1",
                     f"--lightjit-stats={report}")
        assert base.stdout == native.stdout and base.stderr == native.stderr, vm
        assert b"ARC_HEAP " in base.stderr and b"ARC_TRACE " in base.stderr, vm
        events += base.stderr.count(b"ARC_TRACE ")
        stats = json.loads(report.read_text())["stats"]
        hits += bool(stats["hits"])
        executions += 1
    assert executions >= 72*9 and hits
    print(f"ARC: {executions} identical histories, {events} events, {hits} with native entries")


if __name__ == "__main__":
    args = argparse.ArgumentParser()
    args.add_argument("--probe", type=Path, required=True)
    with tempfile.TemporaryDirectory(prefix="lj-arc-") as folder:
        audit(Path(folder), args.parse_args().probe)
