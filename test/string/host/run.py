"""Run in an x64 VS Developer Command Prompt after building x64Release."""
import argparse
from pathlib import Path
import shutil
import subprocess

ROOT = Path(__file__).resolve().parents[3]
HERE = Path(__file__).resolve().parent


def verify(out):
    out.mkdir(parents=True, exist_ok=False)
    build = ROOT / "x64Release"
    shutil.copy2(build / "dvm_ffi.dll", out)
    subprocess.run(["cl", "/nologo", "/MT", "/O2", "/DNDEBUG", "/I", "dvm/include",
                    "/I", "dvm/allocator", "/I", "dvm_ffi/include", f"/Fo{out / 'host.obj'}",
                    f"/Fe{out / 'host.exe'}", HERE / "host.c", build / "dvm.lib",
                    build / "dvm_ffi.lib", "user32.lib"], cwd=ROOT, check=True)
    subprocess.run([build / "dl.exe", "-c", "--verify-ir", "--opt=2", "--regalloc=linear",
                    HERE / "callback.dum", "-o", out / "callback"], cwd=ROOT, check=True)
    proc = subprocess.run([out / "host.exe", out / "callback.vm"], capture_output=True, timeout=20)
    (out / "host.stdout").write_bytes(proc.stdout)
    (out / "host.stderr").write_bytes(proc.stderr)
    if proc.returncode or proc.stdout != b"Aimg1/Atmp Bimg1/Btmp Aimg142 Bimg142 ":
        raise RuntimeError((proc.returncode, proc.stdout, proc.stderr))
    for mode, error in (("boundaries", None), ("overflow", "length overflow"),
                        ("nul", "invalid UTF-8 or embedded NUL"),
                        ("utf8", "invalid UTF-8 or embedded NUL")):
        proc = subprocess.run([out / "host.exe", "--test", mode], capture_output=True, timeout=20)
        expected = f"DVM string error: {error}".encode() if error else b""
        if proc.returncode != (72 if error else 0) or proc.stdout or proc.stderr.strip() != expected:
            raise RuntimeError((mode, proc.returncode, proc.stdout, proc.stderr))
    print("Arena limit, reuse, host UTF-8 and special float values passed.")
    print("Two interleaved VMs retained independent host results and image arguments.")


if __name__ == "__main__":
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--out", type=Path, required=True)
    verify(ap.parse_args().out.resolve())
