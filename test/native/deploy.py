"""End-to-end checks of the source driver, packaged CLI and publication failures."""
from pathlib import Path
import sys

from native_tools import EXE
from cases import PERF, TEST


def deployment(test):
    folder = test.work / "경로 with spaces"
    folder.mkdir()
    sdk = folder / "SDK"
    test.run(sys.executable, "ddriver/package.py", "--bin", test.build, "--out", sdk)
    dl = sdk / ("dl"+EXE)
    runtime = sdk / "dvm"
    env = {"DUMLET_CC": test.tools.cc, "DUMLET_RUNTIME": str(runtime)}
    source = folder/"입력 script.dum"
    source.write_bytes((TEST/"arr_01.dum").read_bytes().replace(b"\r\n",b"\n").replace(b"\n",b"\r\n"))
    flags = ["--backend=native-c", "--opt=2", "--regalloc=linear", "--verify-ir"]
    if b"--native-exe" not in test.run(dl, "--help").stdout:
        raise AssertionError("missing driver usage")
    base = folder/"출력 $test"
    deps = folder/"source deps"
    test.run(dl, *flags, source, "-o", base, env=env)
    generated = base.with_suffix(".c")
    direct = folder/"direct.c"
    test.run(test.compiler, "--backend=native-c", "--opt=2", "-o", direct, source)
    if generated.read_bytes() != direct.read_bytes():
        raise AssertionError("driver and direct compiler disagree")
    dump = test.emit(folder, source, flags[1:-1])
    if dump.read_bytes() != direct.read_bytes():
        raise AssertionError("verification or IR dump changed generated C")
    args = [dl, *flags, "--native-exe", "--depfile", deps]
    app = Path(str(base)+EXE)
    for n in range(2):
        test.run(*args, source, "-o", base, env=env)
        if test.run(app).stdout != b"100" or source.name.encode() not in deps.read_bytes():
            raise AssertionError("incorrect output or dependency list")
    success = app.read_bytes()

    def reject(cmd, expected, **changes):
        result = test.run(*cmd, status=1, env={**env, **changes})
        if expected not in result.stderr+result.stdout:
            raise AssertionError((cmd, result.stderr, result.stdout))
        if app.read_bytes() != success or list(folder.glob(".dumlet-*")):
            raise AssertionError("failed build changed executable or left staging files")

    cmd = [*args, source, "-o", base]
    reject([dl, "--native-exe", source, "-o", base], b"--backend=native-c")
    reject([*cmd, "--native-exe"], b"duplicate")
    reject([*cmd, "-d"], b"requires --backend=dvm")
    reject([*cmd, "--native-allow=callback"], b"custom Native C host")
    reject([*cmd, "--disable-pass=dvm-call"], b"requires --backend=dvm")
    reject([test.compiler, *flags, "--native-exe", "-o", app, source], b"unknown option")
    reject([*args, TEST/"async/ok/attack_pair.dum", "-o", base], b"async host")
    reject([*args, source, "-o", base.parent/"bad", "--depfile", app], b"duplicate")
    reject([dl, *flags, "--native-exe", "--depfile", app, source, "-o", base], b"conflicting")
    reject(cmd, b"missing-compiler", DUMLET_CC=str(folder/"missing-compiler"))
    reject(cmd, b"failed", DUMLET_RUNTIME=str(folder/"missing-runtime"))
    clash = folder / ("directory"+EXE)
    clash.mkdir()
    reject([*args, source, "-o", folder/"directory"], b"regular output")
    if EXE:
        with app.open("rb"):
            reject(cmd, b"Error")
    else:
        original = source.read_bytes()
        reject([*args, source, "-o", source], b"conflicting")
        if source.read_bytes() != original:
            raise AssertionError("output replaced input")
        reject(cmd, b"Missing or empty", DUMLET_CC="true")
    # A successful process code is not enough to identify a newly built file.
    header = runtime/"native/dumlet_program.h"
    old = header.read_bytes()
    header.write_bytes(old.replace(b"DN_ABI_VERSION 2", b"DN_ABI_VERSION 123"))
    try:
        reject(cmd, b"failed")
    finally:
        header.write_bytes(old)
    error = folder/"trap.dum"
    error.write_text("int main(){ int z=0; return 9/z; }")
    test.run(*args, error, "-o", base, env=env)
    if b"Native C error" not in test.run(app, status=1).stderr:
        raise AssertionError("missing runtime diagnostic")
    return 19 if EXE else 20
