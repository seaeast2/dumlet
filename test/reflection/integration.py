"""Run in an x64 VS Developer Command Prompt after building x64Release."""
import argparse
from pathlib import Path
import shutil
import subprocess

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
BUILD = ROOT / "x64Release"


def check(command, expected=b"", error=None):
    proc = subprocess.run(command, capture_output=True, cwd=ROOT, timeout=20)
    stderr = f"DVM reflection error: {error}".encode() if error else b""
    if (proc.returncode, proc.stdout, proc.stderr.strip()) != (73 if error else 0, expected, stderr):
        raise RuntimeError((command, proc.returncode, proc.stdout, proc.stderr))


def compile_vm(src, output, *flags):
    subprocess.run([BUILD / "dl.exe", "--verify-ir", "--opt=0", "--regalloc=stack",
                    *flags, src, "-o", output], cwd=ROOT, check=True, timeout=20)
    return output.with_suffix(".vm")


def corruptions(data):
    header, payload = data.split(b"\n", 1)
    size = int(header.split()[-1])
    table, code = payload[:size], payload[size:]
    if not code.startswith(b".text"):
        raise ValueError("wrong byte count")
    for before, after, reason in (
        (b".reflection 1 ", b".reflection 2 ", "unsupported type table version"),
        (b"1 5 ", b"1 x ", "expected unsigned integer"),
        (b"1 5 ", b"1 2147483648 ", "integer overflow"),
        (b"1 5 ", b"1 0 ", "invalid type table length"),
        (b"2 c", b"1 c", "invalid or duplicate type ID"),
        (b"2 c", b"0 c", "invalid or duplicate type ID"),
        (b"2 c", b"9 c", "invalid or duplicate type ID"),
        (b"2 c", b"2 z", "invalid type kind"),
        (b"2 c 1", b"2 c 2", "invalid or cyclic parent"),
        (b"2 c 1", b"2 c 9", "invalid or cyclic parent"),
        (b"2 3 4 Both", b"2 3 5 Both", "invalid or cyclic interface"),
        (b"2 3 4 Both", b"2 3 9 Both", "invalid or cyclic interface"),
        (b"2 3 4 Both", b"2 3 2 Both", "invalid or cyclic interface"),
        (b"Base", b"\xffase", "invalid type name"),
    ):
        if before not in header + b"\n" + table:
            raise ValueError(before)
        yield data.replace(before, after, 1), reason
    yield data[:-len(code)-1], "invalid type table length"
    yield header + b"\n" + table + data, "invalid type table length"


def verify(out):
    out.mkdir(parents=True, exist_ok=False)
    runner = BUILD / "dvm.exe"
    legacy = out / "legacy.vm"
    shutil.copyfile(HERE / "legacy.vm.txt", legacy)
    check([runner, legacy], b"mymy")
    for name, flags in (("normal", []), ("debug", ["-d"])):
        folder = out / name
        folder.mkdir()
        vm = compile_vm(HERE / "ok/interfaces.dum", folder / "app", *flags)
        if bool(list(folder.glob("*.obj.json"))) != bool(flags):
            raise RuntimeError("unexpected debug sidecar")
        standalone = out / (name + ".vm")
        shutil.copyfile(vm, standalone)
        check([runner, standalone], b"LRBoth")
    data = (out / "normal.vm").read_bytes()
    for i, (bad, reason) in enumerate(corruptions(data), 1):
        file = out / f"bad-{i}.vm"
        file.write_bytes(bad)
        check([runner, file], error=reason)
    print(f"Legacy, standalone +/-debug and {i} corrupt tables passed.")

    shutil.copy2(BUILD / "dvm_ffi.dll", out)
    subprocess.run(["cl", "/nologo", "/MT", "/O2", "/DNDEBUG", "/I", "dvm/include",
                    "/I", "dvm/allocator", "/I", "dvm_ffi/include", f"/Fo{out / 'host.obj'}",
                    f"/Fe{out / 'host.exe'}", HERE / "host.c", BUILD / "dvm.lib",
                    BUILD / "dvm_ffi.lib", "user32.lib"], cwd=ROOT, check=True)
    programs = []
    for name in ("Alpha", "Beta"):
        src = out / (name + ".dum")
        src.write_text("""void printf(string fmt, string value);
class CLASS {}
class Second {}
int main() {
    CLASS instance = new CLASS();
    if (instance.GetType() != typeof(Second)) printf("%s ", instance.GetType().Name);
    delete instance;
    return 0;
}
""".replace("CLASS", name), encoding="utf8")
        vm = compile_vm(src, out / name, "-c")
        rows = vm.read_text().splitlines()
        if rows[2:4] != [f"2 c 1 0 {name}", "3 c 1 0 Second"]:
            raise ValueError(rows[:4])
        programs.append(vm)
    check([out / "host.exe", *programs], b"Alpha Beta Alpha Beta ")
    print("Reused blocks and two independent VM type tables passed.")


if __name__ == "__main__":
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--out", type=Path, required=True)
    verify(ap.parse_args().out.resolve())
