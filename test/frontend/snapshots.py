"""Record syntax before generics and compare two independent dump directories."""
import argparse
from concurrent.futures import ThreadPoolExecutor
import json
from pathlib import Path
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from test_core import get_dl_option, split_options


def capture(build, out, source):
    dest = out / source.name
    dest.mkdir(exist_ok=True)
    options = split_options(get_dl_option(source.read_text(encoding="utf-8-sig")))
    options = ["-init_once" if flag == "-c" else flag for flag in options]
    # dl.exe appends the input directory after explicit -I entries.
    options.extend(["-I", source.parent])
    for kind in ("tokens", "ast"):
        flags = options if kind == "ast" else []
        result = subprocess.run([build, "--dump-" + kind, *flags, source], cwd=ROOT,
                                capture_output=True, timeout=90)
        if result.returncode:
            raise RuntimeError(f"{source.name} {kind} {result.returncode} {result.stderr[:300]!r}")
        try:
            data = json.loads(result.stdout)
        except ValueError as error:
            raise ValueError(f"{source.name} {kind} {result.stdout[:100]!r}") from error
        (dest / (kind + ".json")).write_text(
            json.dumps(data, ensure_ascii=False, separators=(",", ":")), encoding="utf-8")


def archived_locations(node):
    # Older snapshots refer to the same sources before the extension migration.
    # Never rewrite token text, string literals or arbitrary AST values.
    filename = node.get("file")
    if isinstance(filename, str) and filename.endswith(".cs"):
        node["file"] = filename[:-3] + ".dum"
    return node


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("compiler", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--reference", type=Path)
    parser.add_argument("--jobs", type=int, default=1)
    args = parser.parse_args()
    args.output.mkdir(exist_ok=True, parents=True)
    if args.reference and args.reference.resolve() == args.output.resolve():
        parser.error("Choose a separate output directory for this compiler")
    sources = sorted((ROOT / "test").glob("*.dum"))
    if not sources:
        parser.error("no source fixtures discovered")
    errors = []
    with ThreadPoolExecutor(max_workers=args.jobs) as pool:
        futures = {pool.submit(capture, args.compiler.resolve(), args.output, p): p.name for p in sources}
        for future, name in futures.items():
            if future.exception():
                print(future.exception())
                errors.append(name)
    print(f"Recorded {len(sources) - len(errors)}/{len(sources)} files")
    if args.reference:
        for kind in ("tokens.json", "ast.json"):
            changed = []
            for source in sources:
                path = Path(source.name) / kind
                reference_path = args.reference / path
                archived = not reference_path.parent.exists()
                if archived:
                    reference_path = args.reference / source.with_suffix(".cs").name / kind
                if source.name in errors or not reference_path.is_file():
                    changed.append(source.name)
                    continue
                reference = json.loads(reference_path.read_bytes(),
                                       object_hook=archived_locations if archived else None)
                current = json.loads((args.output / path).read_text(encoding="utf-8"))
                if reference != current:
                    changed.append(source.name)
            print(f"{kind} differences ({len(changed)}):", *changed)
            errors.extend(changed)
    return int(bool(errors))


if __name__ == "__main__":
    raise SystemExit(main())
