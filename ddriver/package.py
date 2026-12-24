"""Stage the Native C compiler, driver, C11 headers, CLI and scheduler. No DVM executable is needed."""
import argparse
import hashlib
import json
from pathlib import Path
import shutil

ROOT = Path(__file__).resolve().parents[1]


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--bin", type=Path, default=ROOT/"out")
    ap.add_argument("--out", type=Path, required=True, help="New package directory")
    args = ap.parse_args()
    suffix = ".exe" if (args.bin / "dl.exe").is_file() else ""
    binaries = ["dl"+suffix, "dumlet.exe" if suffix else "dumletc"]
    files = {name: args.bin/name for name in binaries}
    runtime = ROOT/"dvm"
    for path in [runtime/"dvm_task.c", runtime/"dvm_task.h", runtime/"dumlet_native.h",
                 runtime/"include/dvm_utf8.h", runtime/"native/cli.c", *sorted((runtime/"native").glob("*.h"))]:
        files[path.relative_to(ROOT).as_posix()] = path
    for path in files.values():
        if not path.is_file():
            ap.error(f"missing package file {path}")
    args.out.mkdir(parents=True, exist_ok=False)
    hashes = {}
    for name, path in files.items():
        dst = args.out/name
        dst.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(path, dst)
        hashes[name] = hashlib.sha256(dst.read_bytes()).hexdigest()
    manifest = dict(abi=2, compiler=binaries[1], driver=binaries[0], runtime="dvm",
                    sync_host="dvm/native/cli.c", async_runtime=["dvm/dvm_task.c"], sha256=hashes)
    (args.out/"native.json").write_text(json.dumps(manifest, indent=2)+"\n", encoding="utf8")


if __name__ == "__main__":
    main()
