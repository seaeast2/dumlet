"""Check generated fixed loops and observable arguments in both O2 allocators."""
import argparse
from pathlib import Path
import re

from bench import metadata, profile
from compare import TESTS, mode_flags, run, save
from generate import expansion_program


def check_ir(folder, variant):
    ir = (folder / "optimized.txt").read_text(encoding="utf-8")
    functions = {s.split("(", 1)[0].split(".")[0]: s for s in ir.split("function ")[1:]}
    for name in ("trace", "even", "odd", "maytrap", "printf"):
        if f"Call {name}" not in ir:
            raise AssertionError((folder, "lost protected call", name))
    for name in ("twice", "ignore"):
        if (f"Call {name}" in ir) != (variant == "base"):
            raise AssertionError((folder, name))
    if variant == "base":
        return
    if "ConstI32 42" not in functions["main"]:
        raise AssertionError((folder, "constant actual did not fold"))
    if "Branch" not in functions["overflow"] or "Branch" not in functions["early"]:
        raise AssertionError((folder, "unsafe expansion"))
    if variant == "full":
        for name, body in functions.items():
            match = re.fullmatch(r"(up|down)(\d+)", name)
            if match and ("Branch" in body) != (int(match[2]) > 8):
                raise AssertionError((folder, name))
        for name in ("swapValues", "nearLimit"):
            if "Branch" in functions[name]:
                raise AssertionError((folder, name))
    stats = (folder / "stats.txt").read_text(encoding="utf-8")
    if "rejected.overflow=" not in stats or "rejected.recursive=" not in stats:
        raise AssertionError((folder, "missing rejection evidence"))


def exercise(build, out):
    out.mkdir(parents=True)
    source = out / "expansion.dum"
    program, expected = expansion_program()
    source.write_text(program, encoding="utf-8")
    probe = TESTS / "tmp/arc-probe" / build.name / "probe.exe"
    for allocator in ("stack", "linear"):
        backedges = {}
        for variant, options in (("base", ["--disable-pass=ssa-opt"]), ("full", []),
                                 ("partial2", ["--unroll-factor=2"]), ("partial4", ["--unroll-factor=4"])):
            folder = out / allocator / variant
            folder.mkdir(parents=True)
            dump, vm = folder / "ir", folder / "expansion.vm"
            command = [build / "dumlet.exe", *mode_flags("dvm", "2-" + allocator), *options,
                       f"--dump-ir={dump}", source, "-o", vm]
            compiled = run(folder, "compile", command)
            if compiled["exitCode"] != 0:
                raise AssertionError(compiled)
            execute = [build / "dvm.exe", vm]
            result = run(folder, "execute", execute)
            if result["exitCode"] != 0 or result["stdout"] != expected:
                raise AssertionError((expected, result))
            check_ir(dump, variant)
            info = metadata(vm, dump)
            info.update(profile(probe, execute, expected))
            backedges[variant] = info["dynamic"]["backedges"]
            save(folder / "metrics.json", info)
        if any(backedges[k] >= backedges["base"] for k in ("full", "partial2", "partial4")):
            raise AssertionError(backedges)
        print(build.name, allocator, "expansion OK", backedges, flush=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--bin", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    exercise(args.bin.resolve(), args.out.resolve())
