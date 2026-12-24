"""Cross-link a static Linux binary against unpacked Ubuntu packages."""
import os
from pathlib import Path


def arm_tools(build, target):
    tools = Path(os.getenv("DUMLET_ARM_TOOLS", build / "async-tools/sysroot/usr")).resolve()
    soft = target == "arm926"
    triple = "arm-linux-gnueabi" if soft else "arm-linux-gnueabihf"
    compiler = [os.getenv("DUMLET_CLANG", "clang"), "--target=" + triple, "-static",
                "--sysroot=" + str(tools / triple), "--gcc-toolchain=" + str(tools),
                "-fuse-ld=" + str(tools / "lib/llvm-21/bin/ld.lld")]
    runner = [str(tools / "bin/qemu-arm")]
    if soft:
        compiler += ["-mcpu=arm926ej-s", "-mfloat-abi=soft"]
        runner += ["-cpu", "arm926"]
    return compiler, runner
