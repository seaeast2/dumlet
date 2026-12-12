"""Exercise overloaded operators and diagnostics in every DVM codegen mode."""
import argparse
import json
import re
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

from compare import capture, mode_flags, run, save
from integration import MODES


FIXTURES = Path(__file__).resolve().with_suffix("")
SPELLINGS = "+ - * / && || == != += -= *= /= [] & | ^ ~ << >> &= |= ^= <<= >>=".split()


def check_debug_symbols(folder, fixture):
    info = json.loads((folder / "out.obj.json").read_text(encoding="utf-8"))
    prefix = "Word.operator." if fixture == "members" else "operator.local."
    methods = {symbol: entry for file in info["debug_infos"].values()
               for symbol, entry in file.items() if symbol.startswith(prefix)}
    names = sorted(item[".name"] for item in methods.values())
    # Both + and - have a unary and a binary overload.
    if fixture == "members":
        expected = sorted("operator" + op for op in SPELLINGS + ["+", "-"])
    else:
        # Generic instantiations append the concrete type to the source name.
        expected = sorted(["operator&", "operator|", "operator^"])
        names = sorted(name.split(".")[0] for name in names)
    if names != expected:
        raise AssertionError((folder, names, expected))
    for symbol, entry in methods.items():
        if (entry[".mangled_name"] != symbol
                or not re.fullmatch(r"[A-Za-z_.][A-Za-z0-9_.$]{0,69}", symbol)):
            raise AssertionError((folder, symbol, entry))


def check_case(build, folder, source, mode):
    if source.parent.name == "invalid":
        text = source.read_text(encoding="utf-8")
        diagnostic = re.search(r"^// error: (.+)$", text, re.MULTILINE).group(1)
        flags = mode_flags("dvm", mode) if mode != "default" else []
        folder.mkdir(parents=True)
        base = folder / "out"
        proc = run(folder, "compile", [build / "dl.exe", *flags, source, "-o", base])
        save(folder / "result.json", proc)
        if (proc["error"] or proc["exitCode"] not in range(1, 256) or base.with_suffix(".vm").exists()
                or diagnostic not in proc["stderr"] + proc["stdout"]):
            raise AssertionError((source, mode, diagnostic, proc))
    else:
        result = capture(build, folder, source, "dvm", mode, dump=True)
        if result["stage"] != "passed":
            raise AssertionError((source, mode, result["stage"], result["stdout"],
                                  result["stderr"], result["expected"]))
        if source.stem in ("members", "symbols") and not result["debugDisabled"]:
            check_debug_symbols(folder, source.stem)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--bin", type=Path, required=True, nargs="+")
    parser.add_argument("--modes", choices=MODES, nargs="+", default=MODES)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--jobs", type=int, default=4)
    args = parser.parse_args()
    out = args.out.resolve()
    out.mkdir(parents=True)
    sources = sorted(FIXTURES.rglob("*.dum"))
    if not sources:
        raise AssertionError(f"Missing operator fixtures in {FIXTURES}")
    with ThreadPoolExecutor(max_workers=args.jobs) as pool:
        for binary in args.bin:
            for mode in args.modes:
                work = [pool.submit(check_case, binary.resolve(), out / binary.name / mode / source.stem,
                                    source, mode) for source in sources]
                for case in work:
                    case.result()
                print(binary.name, mode, len(sources), "passed", flush=True)


if __name__ == "__main__":
    main()
