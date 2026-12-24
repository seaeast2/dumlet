"""Run Dumlet's executable grammar examples and check coverage against the EBNF."""
import argparse
from collections import Counter
import importlib
import json
from pathlib import Path
import re
import subprocess
import tempfile


HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
SECTIONS = ("declarations", "expressions", "lexical", "flags")


def documented_rules():
    text = (ROOT / "docs/2026-12-12_Dumlet_문법_completed.md").read_text(encoding="utf-8")
    blocks = re.findall(r"```ebnf\s*\n(.*?)```", text, re.S)
    names = re.findall(r"^([A-Za-z]\w*)\s*::=", "\n".join(blocks), re.M)
    repeated = [name for name, count in Counter(names).items() if count > 1]
    if repeated or not names:
        raise ValueError(f"missing EBNF or duplicate rules: {repeated}")
    parser = [name for name in names if name[0].islower()]
    boundary = parser.index("block")
    return dict(declarations=set(parser[:boundary]), expressions=set(parser[boundary:]),
                lexical=set(names) - set(parser))


def invoke(work, command, rejection=None):
    proc = subprocess.run(command, cwd=work, capture_output=True, timeout=60)
    if rejection is not None:
        # A crash, missing executable or an unrelated syntax error cannot pass.
        raw = proc.stderr + proc.stdout
        if (not rejection or proc.returncode not in range(1, 256)
                or not any(rejection in raw.decode(codec, errors="replace")
                           for codec in ("utf-8", "cp949"))):
            raise AssertionError(f"expected diagnostic {rejection!r}, got {proc!r}")
    elif proc.returncode:
        raise AssertionError(f"{proc.args} exited {proc.returncode}\n"
                             + (proc.stderr + proc.stdout).decode(errors="replace"))
    return proc.stdout


def check_case(compiler, work, case):
    if ("source" in case) == ("file" in case):
        raise ValueError("choose exactly one of source and file")
    if sum(k in case for k in ("output", "error", "unsupported")) > 1:
        raise ValueError("conflicting case expectations")
    if "file" in case:
        path = HERE / case["file"]
    else:
        path = work / "example.dum"
        path.write_text(case["source"], encoding="utf-8")
    if path.suffix != ".dum" or not path.is_file():
        raise ValueError(f"missing .dum fixture {path}")
    flags = ["-I", path.parent, path]
    if "error" in case:
        invoke(work, [compiler, "--parse-only", *flags], case["error"])
        return
    raw = invoke(work, [compiler, "--dump-ast", *flags])
    tree = json.dumps(json.loads(raw), ensure_ascii=False, separators=(",", ":"))
    for item in case.get("ast", []):
        if item not in tree:
            raise AssertionError(f"missing {item!r} in AST\n{tree[:1600]}")
    if "unsupported" in case or "output" in case:
        vm = work / "out.vm"
        invoke(work, [compiler, "--verify-ir", *flags, "-o", vm], case.get("unsupported"))
        if "unsupported" in case:
            if vm.exists():
                raise AssertionError("rejected program produced a VM")
        else:
            if not vm.is_file() or not vm.stat().st_size:
                raise AssertionError("missing VM")
            output = invoke(work, [compiler.with_name("dvm" if compiler.name == "dumletc" else "dvm.exe"), vm])
            if output != case["output"].encode("utf-8"):
                raise AssertionError(f"expected {case['output']!r}, got {output!r}")


def parser_cases(module, compiler, work, expected):
    covered, names, fixtures = set(), set(), set()
    for index, case in enumerate(module.CASES):
        name = case["name"]
        try:
            if name in names:
                raise ValueError("duplicate case")
            names.add(name)
            rules = set(case["rules"].split())
            if not rules or rules - expected:
                raise ValueError(f"empty or unexpected rule list: {rules - expected}")
            folder = work / str(index)
            folder.mkdir()
            check_case(compiler, folder, case)
            if "error" not in case:
                covered.update(rules)
            if "file" in case:
                path = HERE / case["file"]
                fixtures.add(path)
                fixtures.update(path.parent / x for x in case.get("imports", []))
        except Exception as exc:
            raise RuntimeError(f"{module.__name__}/{name}: {exc}") from exc
    untested = set((HERE / module.__name__).rglob("*.dum")) - fixtures
    if untested:
        raise AssertionError(f"unregistered grammar files: {untested}")
    return len(names), covered


def run(compiler, sections=SECTIONS):
    compiler = compiler.resolve(strict=True)
    rules = documented_rules()
    total = 0
    with tempfile.TemporaryDirectory(prefix="dumlet grammar ") as folder:
        for section in sections:
            module = importlib.import_module(section)
            work = Path(folder) / section
            work.mkdir()
            # The flags examples combine declaration and expression rules.
            # They supplement the per-rule coverage checks above.
            if section == "flags":
                expected = rules["declarations"] | rules["expressions"]
                count, covered = parser_cases(module, compiler, work, expected)
                if not count:
                    raise AssertionError("missing flag examples")
                print(f"flags: {count} cases", flush=True)
                total += count
                continue
            expected = rules[section]
            if section == "lexical":
                count, covered = module.run(compiler, work)
            else:
                count, covered = parser_cases(module, compiler, work, expected)
            if not count or covered != expected:
                raise AssertionError(f"{section}: missing {sorted(expected - covered)}, "
                                     f"unknown {sorted(covered - expected)}")
            print(f"{section}: {count} cases, {len(covered)}/{len(expected)} rules", flush=True)
            total += count
    print(f"{compiler.parent.name}: {total} grammar cases passed")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("compiler", type=Path, nargs="?", default=ROOT / "x64Debug/dumlet.exe")
    parser.add_argument("--section", nargs="+", choices=SECTIONS, default=SECTIONS)
    args = parser.parse_args()
    run(args.compiler, args.section)
