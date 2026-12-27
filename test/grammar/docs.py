"""Run the Markdown samples and compare real Dumlet inputs with GRAMMAR.md."""
import argparse
import json
import os
from pathlib import Path
import re
import subprocess
import tempfile

import ebnf
from ebnf import ROOT
from run import invoke

GUIDES = ("README.md", "LANGUAGE.md", "STDLIB.md", "EXAMPLES.md", "GRAMMAR.md", "AGENTS.md")
MARKER = re.compile(r"<!-- dumlet (\{.*\}) -->")
INCLUDES = ("test/lib", "test/test_import", "test/Engine", "test/Engine/engine",
            "test/Engine/toolcomponents", "stdlib/core", "stdlib/collections",
            "stdlib/algorithms", "stdlib/math", "stdlib/text")
# Parse-only failures in the repository corpus. Keep semantic rejections in
# the positive EBNF check, and catch regressions instead of quietly skipping.
PARSE_FAILURES = {
    "test/async/invalid/sync_await.dum",
    "test/backend/acceptance/cross/reject_assignment_in_do_condition.dum",
    "test/backend/acceptance/cross/reject_assignment_in_for_initializer.dum",
    "test/backend/acceptance/cross/reject_assignment_in_short_circuit.dum",
    "test/grammar/lexical/adjacent.dum",
    "test/grammar/lexical/comments.dum",
    "test/reflection/negative/chain.dum",
    "test/reflection/negative/collision.dum",
    "test/reflection/negative/expression.dum",
    "test/reflection/negative/old.dum",
    "test/reflection/negative/pattern.dum",
    "test/reflection/negative/shadow.dum",
    "test/stdlib/negative/missing_module.dum",
}


def examples(path):
    lines = path.read_text(encoding="utf-8").splitlines()
    for i, line in enumerate(lines):
        if line.startswith("<!-- dumlet "):
            if not MARKER.fullmatch(line) or lines[i+1:i+2] != ["```dum"]:
                raise ValueError(f"{path}:{i+1}: expected metadata followed by a dum block")
        if line.strip() != "```dum":
            continue
        marker = MARKER.fullmatch(lines[i-1]) if i else None
        if not marker:
            raise ValueError(f"{path}:{i+1}: missing dumlet metadata")
        spec = json.loads(marker[1])
        if set(spec) - {"args", "vm_args", "output", "error"} or len({"output", "error"} & spec.keys()) != 1:
            raise ValueError(f"{path}:{i+1}: specify exactly one of output or error")
        end = lines.index("```", i+1)
        yield i+1, spec, "\n".join(lines[i+1:end]) + "\n"


def run_example(compiler, runtime, work, spec, source):
    src, vm = work / "sample.dum", work / "sample.vm"
    src.write_text(source, encoding="utf-8")
    args = list(spec.get("args", []))
    # Allow module paths and ARC, never arbitrary driver or file output options.
    rest = iter(args)
    for option in rest:
        if option == "-I":
            folder = (ROOT / next(rest)).resolve(strict=True)
            if not folder.is_dir() or not folder.is_relative_to(ROOT):
                raise ValueError(f"invalid include directory {folder}")
        elif option != "-r":
            raise ValueError(f"unexpected compiler option {option}")
    vm_args = spec.get("vm_args", [])
    if any(a != "-r" and not re.fullmatch(r"--async-clock=test/async/traces/[\w-]+\.clock", a)
           for a in vm_args):
        raise ValueError(f"unexpected runtime options {vm_args}")
    if "-r" in args and "-r" not in vm_args:
        vm_args = ["-r", *vm_args]
    cmd = [compiler, "--verify-ir", *args, "-o", vm, src]
    if "error" in spec:
        result = subprocess.run(cmd, cwd=ROOT, capture_output=True, timeout=30)
        raw = result.stdout + result.stderr
        if (result.returncode != 1 or vm.exists() or not spec["error"]
                or not any(spec["error"] in raw.decode(codec, errors="replace")
                           for codec in ("utf-8", "cp949"))):
            raise AssertionError(f"expected {spec['error']!r}, got {result!r}")
        return
    invoke(ROOT, cmd)
    ebnf.recognize(json.loads(invoke(ROOT, [compiler, "--dump-tokens", src])), src)
    output = invoke(ROOT, [runtime, *vm_args, vm])
    if output != spec["output"].encode("utf-8"):
        raise AssertionError(f"expected {spec['output']!r}, got {output!r}")


def sources(folder):
    # Generated test trees can contain many thousands of temporary files.
    # Prune the already excluded directories before traversing them.
    for root, dirs, files in os.walk(folder):
        dirs[:] = [d for d in dirs if d != "tmp"]
        for name in files:
            if name.endswith(".dum"):
                yield Path(root) / name


def check_sources(compiler, folder, expected=None):
    checked = 0
    rejected = set()
    for path in sorted(sources(folder)):
        options = [arg for d in (path.parent, *INCLUDES) for arg in ("-I", d)]
        p = subprocess.run([compiler, "--parse-only", *options, path],
                           cwd=ROOT, capture_output=True, timeout=30)
        if p.returncode == 1 and p.stderr:
            # Includes syntax errors and lexer-only fixtures. Their individual
            # test suites own the expected diagnostics, not this inclusion check.
            if expected is not None and path not in expected:
                raise AssertionError(f"{path}: unexpected rejection: {p.stderr!r}")
            rejected.add(path)
            continue
        if p.returncode:
            raise AssertionError(f"{path}: compiler exited {p.returncode}: {p.stderr!r}")
        ebnf.recognize(json.loads(invoke(ROOT, [compiler, "--dump-tokens", path])), path)
        checked += 1
    if not checked:
        raise ValueError(f"{folder}: no parsed .dum inputs")
    if expected is not None and rejected != expected:
        raise AssertionError(f"missing rejections: {expected - rejected}")
    print(f"{folder}: EBNF matched {checked} files, parser rejected {len(rejected)}", flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--bin", type=Path, default=ROOT / "out")
    parser.add_argument("--corpus", type=Path, nargs="+", help="scan additional directories of .dum inputs")
    options = parser.parse_args()
    compiler = options.bin / "dumletc"
    if not compiler.is_file():
        compiler = options.bin / "dumlet.exe"
    compiler = compiler.resolve(strict=True)
    runtime = compiler.with_name("dvm" + compiler.suffix).resolve(strict=True)
    ebnf.load()
    with tempfile.TemporaryDirectory(prefix="dumlet docs ") as temp:
        for guide in GUIDES:
            passed = errors = 0
            for line, spec, source in examples(ROOT / guide):
                work = Path(temp) / f"{guide}-{line}"
                work.mkdir()
                try:
                    run_example(compiler, runtime, work, spec, source)
                except Exception as e:
                    raise RuntimeError(f"{guide}:{line}: {e}") from e
                if "error" in spec:
                    errors += 1
                else:
                    passed += 1
            if not passed and guide not in ("GRAMMAR.md", "AGENTS.md"):
                raise ValueError(f"{guide}: no runnable examples")
            if errors or passed:
                print(f"{guide}: {passed} outputs, {errors} diagnostics", flush=True)
    for name in ("test", "stdlib", "samples"):
        expected = {ROOT / p for p in PARSE_FAILURES if p.startswith(name + "/")}
        check_sources(compiler, ROOT / name, expected)
    for folder in options.corpus or []:
        check_sources(compiler, folder.resolve(strict=True))


if __name__ == "__main__":
    main()
