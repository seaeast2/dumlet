"""Exercise Studio's 32-bit PC ABI and the opt-in ARM player with the same ARC image."""
from pathlib import Path
from run import run, TARGETS


def main():
    src = "test/lightjit/game.dum"
    vm = Path("out/lightjit/studio.vm")
    vm.parent.mkdir(exist_ok=True,parents=True)
    opts = ["-r","-I","stdlib/core"]
    run("out/dumletc",*opts,"--parse-only",src)
    run("out/dumletc",*opts,"--verify-ir","--opt=2","--regalloc=linear","-o",vm,src)
    triple,qemu,cpu = TARGETS["arm926"]
    for name,cc,arch,prefix,expected in [
        ("pc32","gcc","-m32",[],"unsupported"),
        ("arm32",triple+"-gcc",cpu,[*qemu,"-L","/usr/"+triple],None),
    ]:
        root = vm.parent/name
        host = root/"host"
        run("make","-s","-j3",host,f"LJ_OUT={root}",f"CC={cc}",
            f"AR={triple+'-ar' if prefix else 'ar'}",
            f"CFLAGS={arch} -DDVM_FAST_MOV -DDVM_LARGE_BLOCK_SIZE=256",timeout=600)
        assert b"ELF32" in run("readelf","-h",host)
        off = run(*prefix,host,"game",vm,"off")
        auto = run(*prefix,host,"game",vm,*([expected] if expected else []))
        assert off == auto == b"D7S125984D125984"
        print(name,"64 callbacks, ARC order and result passed",flush=True)


if __name__ == "__main__":
    main()
