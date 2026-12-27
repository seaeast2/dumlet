"""Rebuild instrumentation variants without reusing product objects."""
import json
from pathlib import Path
import subprocess
import sys
import tempfile
from run import loop, run


def build(root, name, flags):
    directory = root/name
    binary = directory/"dvm-lightjit"
    subprocess.run(["make","-s","-j3","lightjit-hosts",f"LJ_OUT={directory}",
                    f"LJ_BIN={binary}",f"CFLAGS={flags}"],check=True)
    return directory


def main(work):
    for name, flags in [
        ("fast","-DDVM_FAST_MOV"),
        ("unpaired","-DDVM_DISABLE_PAIRS"),
        ("both","-DDVM_FAST_MOV -DDVM_DISABLE_PAIRS -DDVM_LARGE_BLOCK_SIZE=256"),
        ("san","-fsanitize=address,undefined -fno-omit-frame-pointer -fno-sanitize-recover=all -no-pie"),
    ]:
        print(name,flush=True)
        directory = build(work,name,flags)
        subprocess.run([sys.executable,"test/lightjit/run.py","--variant",directory],check=True)
    for mask in (0,7):
        directory = build(work,f"audit{mask}",f"-DLJ_REC_AUDIT -DLJ_REC={mask}")
        subprocess.run([sys.executable,"test/lightjit/run.py","--variant",directory,
                        "--suite","recursion"],check=True)
    source = work/"guard.vm"
    source.write_text(loop(20,"\tmovi $128, %edi\n\tmovi %eax, slot\n\tmovi slot, %ecx\n")
                      .replace(".section .end",".data\n.balign 4\nslot:\n\t.int 0\n.section .end"))
    report = work/"result.json"
    # A special object resolves symbols before the corresponding archive
    # member. The ordinary executable never accepts injection options.
    directory = build(work,"product","")
    for file,macro,values in [("cache","LJ_TEST_FAILURE",[1,2]),
                              ("emit","LJ_TEST_EXIT",[3,4,5,8])]:
        for value in values:
            obj = work/"inject.o"
            run("gcc","-std=gnu99","-O2","-D_GNU_SOURCE","-DDVM_ENABLE_LIGHTJIT",
                "-Idvm/include","-Idvm/allocator","-Idvm_ffi/include",f"-D{macro}={value}",
                "-c","dvm/lightjit/"+file+".c","-o",obj)
            for main_obj in ("dvm/dvmi.o","test/lightjit/host.o"):
                exe = work/"check"
                run("gcc",directory/"obj"/main_obj,obj,directory/"libdvm-lightjit.a","-lm","-o",exe)
                if main_obj.startswith("dvm/"):
                    run(exe,"--lightjit=auto","--lightjit-backedges=1",f"--lightjit-stats={report}",source)
                    result = json.loads(report.read_text())
                    assert result["runs"][0]["eax"] == 20
                    s = result["stats"]
                    region = next(item for item in s["regions"] if item["kind"] == "loop")
                    if file == "cache":
                        assert region["fallback_reason"] == ("allocation" if value == 1 else "protection")
                        assert not s["hits"] and not s["live_pages"]
                    else:
                        assert s["hits"] and region["guard_exits"], result
                elif file == "emit":
                    run(exe,"state",source)
    print("cache fault injection and four forced exits passed")


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="ljvariants-") as folder:
        main(Path(folder))
