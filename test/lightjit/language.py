"""Run existing language oracles with early promotion and count actual hits."""
import collections
import json
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile


def main():
    with tempfile.TemporaryDirectory(prefix="dumlet-lj-") as folder:
        root = Path(folder)
        for name in ("dumletc","dl","arc-probe"):
            shutil.copy2(Path("out")/name,root/name)
        shutil.copy2("out/dvm-lightjit", root / "player")
        player = root / "dvm"
        player.write_text("""#!/bin/sh
dir=$(dirname "$0")
exec "$dir/player" --lightjit=auto --lightjit-calls=1 --lightjit-backedges=1 --lightjit-stats="$dir/$$.json" "$@"
""")
        player.chmod(0o755)
        scripts = [
            ("async/run", ["--bin", root, "--target", "dvm", "--all-modes", "--out", root/"async"]),
            ("grammar/run", [root / "dumletc"]),
            ("grammar/docs", ["--bin", root]),
            ("nested/run", ["--bin", root, "--backend", "dvm", "--out", root / "nested"]),
        ]
        scripts.append(("run_test",[root,"--jobs","4","--output-dir",root/"language"]))
        for name in ("reflection","string","stdlib"):
            scripts.append((name+"/run",["--bin",root,"--out",root/name,"--all-modes",
                                         "--probe",root/"arc-probe"]))
        for script,args in scripts:
            path = Path(script+".py") if script == "run_test" else Path("test")/(script+".py")
            subprocess.run([sys.executable,path,*args], check=True)
            counts = collections.Counter()
            for path in root.glob("*.json"):
                raw = path.read_text()
                # An expected DVM trap calls exit before the first dvm_run
                # returns. Its suite has already checked the exact diagnostic.
                if raw == '{"runs":[':
                    counts["terminated before return"] += 1
                else:
                    stats = json.loads(raw)["stats"]
                    counts["native" if stats["hits"] else "interpreted"] += 1
                path.unlink()
            if script == "async/run":
                assert counts["interpreted"] and not counts["native"], counts
            print(script, dict(counts), flush=True)


if __name__ == "__main__":
    main()
