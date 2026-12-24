"""Measure generated C on x86 and ARM user-mode emulation. No device timing claims."""
import argparse
import hashlib
import json
import os
import platform
from pathlib import Path
import subprocess
import tempfile

from toolchain import arm_tools

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[2]
BODY = {
    "waiting": "await delay(5000);",
    "burst": "await delay(1);",
    "frames": "for (int i=0;i<16;i++) await nextFrame();",
    "depth": "int value = depth(16); await delay(value);",
    "overflow": "await nextFrame();",
}
TEMPLATE = """
int depth(int n) { if (n==0) return 1; return 1 + depth(n-1); }
async Task worker() { BODY }
async Task main() { for (int i=0;i<COUNT;i++) worker(); }
"""


def execute(work_dir, args):
    result = subprocess.run(args, cwd=ROOT, text=True, capture_output=True, timeout=90)
    with (work_dir / "commands.jsonl").open("a") as log:
        print(json.dumps(dict(argv=list(map(str, args)), status=result.returncode,
                              stdout=result.stdout, stderr=result.stderr)), file=log)
    if result.returncode:
        raise RuntimeError(f"{args} failed: {result.stderr}")
    return result.stdout


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--cpu", type=int)
    options = parser.parse_args()
    if options.cpu is not None:
        os.sched_setaffinity(0, {options.cpu})
    options.out.mkdir(parents=True, exist_ok=True)
    work = Path(tempfile.mkdtemp(dir=options.out.resolve(), prefix="bench-"))
    def call(args):
        return execute(work, args)
    print(work, flush=True)
    targets = [("host", ["clang"], [])]
    for arch in ("arm", "arm926"):
        targets.append((arch, *arm_tools(ROOT / "out", arch)))
    sources = [ROOT/"out/dumletc", ROOT/"dvm/dvm_task.c", ROOT/"dvm/dvm_task.h",
               ROOT/"dvm/dumlet_native.h", ROOT/"dvm/include/dvm_utf8.h",
               *sorted((ROOT/"dvm/native").glob("*.h")), HERE/"benchmark.c", Path(__file__).resolve()]
    config = dict(platform=platform.platform(), compiler=call(["clang","--version"]).splitlines()[0],
                  cpu=options.cpu, sha256={str(p.relative_to(ROOT)): digest(p) for p in sources},
                  targets=targets, warmup=1, ram_cap_bytes=16 << 20, max_records=2000, tick_target_ms=16, trials=21)
    (work / "config.json").write_text(json.dumps(config, indent=2))
    with (work / "results.jsonl").open("w") as results:
        for mode, body in BODY.items():
            for n in ([1001] if mode == "overflow" else [10,100,1000]):
                src = work / f"{mode}-{n}.dum"
                src.write_text(TEMPLATE.replace("BODY",body).replace("COUNT",str(n)))
                output = src.with_suffix(".c")
                call(["out/dumletc","--backend=native-c","--opt=2","--verify-ir","-o",output,src])
                for arch,compiler,runner in targets:
                    for fixed in (False,True):
                        exe = work / f"bench-{arch}-{mode}-{n}-{int(fixed)}"
                        flags = ["-DDUMLET_TASK_LIMIT=2000"] + (["-DDUMLET_FIXED_POOL"] if fixed else [])
                        call([*compiler,"-std=c11","-O2","-ffp-contract=off","-pthread","-fno-optimize-sibling-calls","-Idvm",*flags,output,
                              HERE / "benchmark.c","dvm/dvm_task.c","-o",exe])
                        row = json.loads(call([*runner,exe,"-1" if mode=="overflow" else "1"]))
                        row.update(arch=arch, fixed=fixed, mode=mode, jobs=n,
                                   exe_sha256=digest(exe), c_sha256=digest(output), source_sha256=digest(src))
                        if row["result"] == 1:
                            row["jobs_per_second"] = n * config["trials"] * 1e9 / row["total_ns"]
                        print(json.dumps(row),file=results,flush=True)
    print("78 benchmark configurations passed")


if __name__ == "__main__":
    main()
