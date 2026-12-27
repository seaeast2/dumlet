"""Differential tests for native Linux and ARM guests."""
import argparse
import json
from pathlib import Path
import random
import subprocess
import tempfile

CASES = dict(integer=15354269, primes=3908641, motion=6080752, fib=46368, array=12822969)
PERF = Path("test/backend/perf")
TARGETS = {
    "arm926": ("arm-linux-gnueabi", ["qemu-arm", "-cpu", "arm926"],
               "-mcpu=arm926ej-s -mfloat-abi=soft"),
    "aarch64": ("aarch64-linux-gnu", ["qemu-aarch64"], ""),
}


def run(*cmd, timeout=90, status=0):
    p = subprocess.run(cmd, capture_output=True, timeout=timeout)
    if p.returncode != status:
        raise RuntimeError(f"{cmd[:8]} status {p.returncode}\n{p.stdout[-800:]!r}\n"
                           + p.stderr[-1600:].decode(errors="replace"))
    return p.stdout


def build_vm(compiler, source, vm):
    run(compiler, "--parse-only", source)
    run(compiler, "--verify-ir", "--backend=dvm", "--opt=2", "--regalloc=linear", "-o", vm, source)
    return vm


def loop(n, body=""):
    return (".text\n.globl main.i\nmain.i:\n\tpush %ebp\n\tmovi %esp, %ebp\n"
            "\tmovi $0, %eax\n.Ltop:\n" + body + "\taddi $1, %eax\n"
            f"\tcmpi ${n}, %eax\n\tjl .Ltop\n\tleave\n\tret\n.section .end\n")


def differential(folder, hardware_fp):
    rng = random.Random(20261224)
    regs = ["%ebx", "%ecx", "%edx", "%esi", "%edi"] + [f"%r{i}" for i in range(8,16)]
    ops = "movi addi subi muli xor and or inc dec not neg shl shr".split()
    for index in range(160):
        body = []
        for _ in range(24):
            a, b = rng.sample(regs, 2)
            op = rng.choice(ops)
            if op in ("inc", "dec", "not", "neg"):
                body.append(f"\t{op} {a}")
            else:
                if op in ("shl", "shr"):
                    a = f"${rng.randrange(32)}"
                elif rng.randrange(2):
                    a = f"${rng.randrange(-100000,100000)}"
                body.append(f"\t{op} {a}, {b}")
        if hardware_fp:
            body.extend(["\tmodi $17, %edx", "\trem %ebx", "\tdivi $-3, %ecx"])
        path = folder / f"random{index}.vm"
        path.write_text(loop(20, "\n".join(body)+"\n"))
        yield path
    for op in "je jne jg jge jl jle jz jnz ja jae jb jbe".split():
        for value in [-1, 0, 1]:
            path = folder / f"{op}{value}.vm"
            path.write_text(loop(20, f"\tcmpi ${value}, %ebx\n\taddi $42, %edi\n"
                                     f"\t{op} .Lskip\n\taddi $17, %ecx\n.Lskip:\n"))
            yield path
    for offset in (0,1,2,3,524284):
        path = folder / f"mem{offset}.vm"
        path.write_text(loop(20, f"\tmovi ${offset}, %esi\n\tmovi (%esi), %edx\n"
                                 "\tmovi %eax, (%esi)\n\tmovi (%esi), %ecx\n\tmovi %edx, (%esi)\n"))
        yield path
    if hardware_fp:
        for bits in [0, -2147483648, 1, 8388607, 8388608, 1065353216, -1082130432,
                     2139095039, 2139095040, -8388608, 2143289344, 2143289379]:
            for op in ["addf","subf","mulf","divf"]:
                path = folder / f"{op}{bits}.vm"
                path.write_text(loop(20, f"\tmovi ${bits}, %xmm0\n\t{op} $1056964608, %xmm0\n"
                                     "\tcmpf $0, %xmm0\n\tjge .Lok\n\tinc %ecx\n.Lok:\n"))
                yield path
        for val in [0, 1, -1, 16777215, 16777216, 16777217, -16777217, 2147483647, -2147483648]:
            path = folder / f"i2f{val}.vm"
            path.write_text(loop(20, f"\tmovi ${val}, %ebx\n\ti2f %ebx, %xmm1\n"))
            yield path
        for bits in [0, -2147483648, 1, 1065353215, 1065353216, -1077936128, 1325400063, -822083584]:
            path = folder / f"f2i{bits}.vm"
            path.write_text(loop(20, f"\tmovi ${bits}, %xmm1\n\tf2i %xmm1, %ecx\n"))
            yield path
        for bits in [0, -2147483648, 1, 1065353216, 2139095040, -8388608, 2143289344]:
            path = folder / f"fp{bits}.vm"
            path.write_text(loop(20, f"\tmovi ${bits}, %xmm0\n\tcmpf $0, %xmm0\n"
                                 "\tjl .Lless\n\taddi $1, %edi\n.Lless:\n\taddf $1065353216, %xmm0\n"))
            yield path


def suite(args, work):
    x64 = args.target == "x86_64"
    root = Path("out/lightjit") if x64 else Path("out") / args.target
    player = Path("out/dvm-lightjit") if x64 else root / "dvm-lightjit"
    if args.variant:
        root = args.variant
        player = root / "dvm-lightjit"
    prefix = []
    if not x64:
        triple, qemu, flags = TARGETS[args.target]
        prefix = [*qemu, "-L", "/usr/" + triple]
        run("make", "-s", "-j4", "lightjit-hosts", "out/dumletc", f"CC={triple}-gcc",
            f"AR={triple}-ar", f"CFLAGS={flags}", f"LJ_OUT={root}", f"LJ_BIN={player}", timeout=600)
        if args.suite in ("build","all"):
            run("make","-s","-f","test/lightjit/base.mk","base",f"WORK={root}",
                f"CC={triple}-gcc {flags}",timeout=300)
            vm = build_vm(Path("out/dumletc"),PERF/"integer.dum",work/"baseline.vm")
            assert not run(*prefix,root/"dvm",vm)
            lines = run(*prefix,root/"base",vm,"0","3").splitlines()
            assert [int(line.split()[1]) for line in lines] == [CASES["integer"]]*3
        attrs = run("readelf", "-Ah", player)
        if args.target == "arm926":
            assert b"soft-float ABI" in attrs and b"v5TE" in attrs, attrs
    assert b"LLVM" not in run("readelf", "-d", player)
    assert b"LLVM" not in run("nm", "-u", root / "libdvm-lightjit.a")
    stats = work / "report.json"

    def execute(vm, *options, mode="auto", count=1):
        stats.unlink(missing_ok=True)
        run(*prefix, player, f"--lightjit={mode}", f"--repeat={count}",
            f"--lightjit-stats={stats}", *options, vm)
        result = json.loads(stats.read_text())
        assert result["stats"]["peak_bytes"] <= 2*1024*1024
        return result

    def selected(name):
        return args.suite in ("all", name)

    compiler = Path("out/dumletc")
    test = work / "main.vm"
    if selected("build"):
        for opt in ("--lightjit=bad", "--lightjit-memory-kib=4294967296", "--repeat=0",
                    "--lightjit-calls=-1", "--lightjit-code-kib=4097", "--strange"):
            run(*prefix, player, opt, test, status=2)
        run(*prefix, player, "--lightjit=auto", "--lightjit=off", test, status=2)
    if selected("integer"):
        for name, answer in CASES.items():
            vm = build_vm(compiler, PERF / (name+".dum"), work / (name+".vm"))
            for mode in ("off", "profile", "auto"):
                output = execute(vm, mode=mode, count=3)
                data = output["stats"]
                assert [s["eax"] for s in output["runs"]] == [answer]*3, output
                hits = [s["hits"] for s in output["runs"]]
                if mode != "auto":
                    assert hits == [0,0,0] and not data["live_pages"]
                elif name == "integer":
                    assert hits == [0,1,1] and data["regions"][0]["compiled"] == 1, output
                elif name in ("array","fib") or x64 or (args.target == "aarch64" and name in ("motion","primes")):
                    assert data["hits"], output
                if mode == "auto":
                    if args.target == "arm926" and name == "motion":
                        assert not data["hits"]
                    print(name, answer, "native entries", hits, flush=True)
                    if name == "fib":
                        assert hits == [21,1,1] and data["regions"][0]["guard_exits"] == 0, output
                        run(*prefix,root/"host","state",vm)
    if selected("recursion"):
        from recursion import exercise
        fib = build_vm(compiler, PERF/"fib.dum", work/"tree.vm")
        exercise(work,fib.read_text(),execute,(*prefix,root/"host"),run)
    if selected("loops"):
        once = build_vm(compiler,Path("test/lightjit/once.dum"),work/"once.vm")
        result = execute(once)
        expected = sum((i*13)&255 for i in range(120007) if i&7 != 3)
        assert result["runs"][0]["eax"] == expected and result["stats"]["hits"], result
        assert any(s["kind"] == "loop" and s["hits"] for s in result["stats"]["regions"])
        for n in [1,2,3,4,5,100000]:
            test.write_text(loop(n))
            result = execute(test, "--lightjit-backedges=2")
            assert result["runs"][0]["eax"] == n
            assert result["stats"]["hits"] == int(n >= 4), result
        for option in ("--lightjit-code-kib=0", "--lightjit-memory-kib=0",
                       "--lightjit-memory-kib=128", "--lightjit-backedges=0"):
            result = execute(test, option)
            assert result["runs"][0]["eax"] == n and not result["stats"]["hits"]
        test.write_text(loop(10).replace("\tleave", "\tmovi $0, %ecx\n.Ltwo:\n"
                            "\tinc %ecx\n\tcmpi $12, %ecx\n\tjl .Ltwo\n\tleave"))
        result = execute(test, "--lightjit-backedges=1", "--lightjit-code-kib=4")
        assert result["stats"]["evictions"] == 1 and result["stats"]["hits"] == 2, result
        test.write_text(loop(20).replace(".Ltop:", "\tjmp .Ldone\n.Ltop:")
                        .replace("\tleave", ".Ldone:\n\tleave"))
        result = execute(test,"--lightjit-backedges=1")
        assert not result["stats"]["hits"] and not result["runs"][0]["eax"]
        test.write_text(loop(20,"\tinc %ebx\n.Lside:\n").replace(".Ltop:","\tjmp .Lside\n.Ltop:"))
        result = execute(test,"--lightjit-backedges=1")
        assert not result["stats"]["hits"] and result["runs"][0]["eax"] == 20
        assert any(s["fallback_reason"] == "multiple-entries" for s in result["stats"]["regions"])
    if selected("decode"):
        for body, why in [
            (loop(10).replace(".Ltop:", ".Ltop:\n.Ltop:"), "invalid-label"),
            (loop(10).replace(".globl main.i", ".globl wrong"), "function-boundary"),
            (loop(10).replace("\tleave", "\tjmp .Lok\n\tjmp .Lmissing\n.Lok:\n\tleave"), "unresolved-branch"),
        ]:
            test.write_text(body)
            assert execute(test)["stats"]["disabled"] == why
        test.write_text(loop(10,"\tmovi %eip, %edi\n"))
        result = execute(test,"--lightjit-backedges=1")
        assert execute(test,mode="profile")["runs"][0]["eax"] == 10
        assert not result["stats"]["hits"] and any(s["fallback_reason"] == "operand"
                                                   for s in result["stats"]["regions"]), result
        # A placeholder and the first real scalar can both resolve to offset 0.
        # Test the operand's identity and the size and kind of its definition.
        for symbol, declaration, writable in [
            ("slot", ".int 0", True),
            ("missing", ".int 0", False),
            ("slot", '.ascii "ab"', False),
            ("slot", ".quad 0", False),
            ("slot", ".int 0\n\t.int 0", False),
        ]:
            code = loop(10,f"\tmovi {symbol}, %ecx\n")
            test.write_text(code.replace(".section .end",
                            f".data\n.balign 4\nslot:\n\t{declaration}\n.section .end"))
            result = execute(test,"--lightjit-backedges=1")
            assert result["runs"][0]["eax"] == 10, result
            assert bool(result["stats"]["hits"]) == writable, result
            if not writable:
                assert any(s["fallback_reason"] == "operand" for s in result["stats"]["regions"]), result
        for reserve in (0, 4):
            code = loop(10,"\tmovi -4(%ebp), %ecx\n")
            test.write_text(code.replace(".Ltop:",f"\tsubi ${reserve}, %esp\n.Ltop:"))
            result = execute(test,"--lightjit-backedges=1")
            assert result["runs"][0]["eax"] == 10 and bool(result["stats"]["hits"]) == bool(reserve), result
    if selected("state"):
        if args.target != "arm926":
            test.write_text(loop(1,"\tf2i %xmm0, %ecx\n"))
            run(*prefix,root/"host","float-guards",test)
        files = list(differential(work,args.target != "arm926"))
        print(run(*prefix,root/"host","state",*files).decode().strip())
    if selected("lifetime"):
        paths = [work / "a.vm", work / "b.vm"]
        for n, path in enumerate(paths):
            path.write_text(loop(100+n))
        print(run(*prefix,root/"host","lifetime",*paths,timeout=180).decode().strip())
    if selected("arc-host") or selected("embedded"):
        vm = build_vm(compiler, PERF/"real/resume.dum", work/"resume.vm")
        if selected("arc-host"):
            assert run(*prefix,root/"host","frame",vm) == b"125984"
            test.write_text(loop(1,"\tmovi %eax, (%edi,%ecx,4)\n\tmovi (%esi), %ebx\n"
                                   "\tmovi %ebx, 4(%edx)\n"))
            run(*prefix,root/"host","payload",test)
            test.write_text(loop(1,"\tmovi (%edx), %edi\n\tmuli $4, %ecx\n"
                                   "\taddi %ecx, %edi\n\tmovi %eax, (%edi)\n"))
            run(*prefix,root/"host","scaled",test)
            game = work/"game.vm"
            src = Path("test/lightjit/game.dum")
            opts = ["-r","-I","stdlib/core"]
            run(compiler,*opts,"--parse-only",src)
            run(compiler,*opts,"--verify-ir","--opt=2","--regalloc=linear","-o",game,src)
            for flags in (["off"], []):
                assert run(*prefix,root/"host","game",game,*flags) == b"D7S125984D125984"
            events = Path("test/lightjit/events.dum")
            run(compiler,*opts,"--parse-only",events)
            run(compiler,*opts,"--verify-ir","--opt=2","--regalloc=linear","-o",game,events)
            for flags in (["off"], []):
                assert run(*prefix,root/"host","events",game,*flags) == b"S1184D1184"*8
            print("ARC: live ranges, aliases, reuse, 64 input and sound pairs passed")
        if selected("embedded"):
            recursive = build_vm(compiler, PERF/"fib.dum", work/"embedded-fib.vm")
            recursive.write_text(recursive.read_text().replace("$24, %edi","$10, %edi"))
            print(run(*prefix,root/"embed-test",vm,recursive).decode().strip())
    print(args.target, args.suite, "passed")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--target", choices=["x86_64",*TARGETS], default="x86_64")
    parser.add_argument("--suite", choices=["all","build","decode","integer","state","loops",
                                          "lifetime","arc-host","embedded","recursion"], default="all")
    parser.add_argument("--variant",type=Path)
    with tempfile.TemporaryDirectory(prefix="lightjit-") as folder:
        suite(parser.parse_args(),Path(folder))
