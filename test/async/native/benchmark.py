"""Measure generated C on x86 and ARM user-mode emulation. No device timing claims."""
import argparse
import json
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


def call(args):
    return subprocess.check_output(args, cwd=ROOT, text=True, timeout=90)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--out", type=Path, required=True)
    options = parser.parse_args()
    options.out.mkdir(parents=True, exist_ok=True)
    work = Path(tempfile.mkdtemp(dir=options.out.resolve(), prefix="bench-"))
    print(work, flush=True)
    targets = [("host", ["clang"], [])]
    for arch in ("arm", "arm926"):
        targets.append((arch, *arm_tools(ROOT / "out", arch)))
    config = dict(platform=platform.platform(), compiler=call(["clang","--version"]).splitlines()[0],
                  targets=targets, warmup=1, ram_cap_bytes=16 << 20, max_records=2000, tick_target_ms=16, trials=21)
    (work / "config.json").write_text(json.dumps(config, indent=2))
    with (work / "results.jsonl").open("w") as results:
        for mode, body in BODY.items():
            for n in ([1001] if mode == "overflow" else [10,100,1000]):
                src = work / f"{mode}-{n}.dum"
                src.write_text(TEMPLATE.replace("BODY",body).replace("COUNT",str(n)))
                output = src.with_suffix(".c")
                call(["out/dumletc","--backend=native-c","--verify-ir","-o",output,src])
                for arch,compiler,runner in targets:
                    for fixed in (False,True):
                        exe = work / f"bench-{arch}"
                        flags = ["-DDUMLET_TASK_LIMIT=2000"] + (["-DDUMLET_FIXED_POOL"] if fixed else [])
                        call([*compiler,"-std=c11","-O2","-pthread","-fno-optimize-sibling-calls","-Idvm",*flags,output,
                              HERE / "benchmark.c","dvm/dvm_task.c","-o",exe])
                        row = json.loads(call([*runner,exe,"-1" if mode=="overflow" else "1"]))
                        row.update(arch=arch, fixed=fixed, mode=mode, jobs=n)
                        print(json.dumps(row),file=results,flush=True)
    print("78 benchmark configurations passed")


if __name__ == "__main__":
    main()
