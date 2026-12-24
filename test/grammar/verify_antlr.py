"""Compare ANTLR 4 with the documented EBNF and the production lexer."""
import argparse
from base64 import b64encode
import json
import os
from pathlib import Path
import subprocess
import tempfile

import declarations
import docs
import ebnf
import expressions
import flags
import sync_antlr
from ebnf import ROOT

HERE = Path(__file__).resolve().parent


def sources(work):
    # The regular grammar and docs suites validate which inputs must parse.
    for folder in ("test", "stdlib", "samples"):
        for path in sorted((ROOT / folder).rglob("*.dum")):
            relative = path.relative_to(ROOT)
            if "tmp" not in relative.parts:
                yield path, relative.as_posix() in docs.PARSE_FAILURES
    for suite in (declarations, expressions, flags):
        for case in suite.CASES:
            if "source" in case:
                path = work / f"{suite.__name__}-{case['name']}.dum"
                path.write_bytes(case["source"].encode())
                yield path, "error" in case
    for guide in docs.GUIDES:
        for line, spec, source in docs.examples(ROOT / guide):
            path = work / f"{guide}-{line}.dum"
            path.write_bytes(source.encode())
            yield path, "error" in spec


def expectation(compiler, path, negative):
    result = subprocess.run([compiler, "--dump-tokens", path], capture_output=True, timeout=30)
    if result.returncode:
        # The production lexer rejects this spelling before returning any tokens.
        if negative and result.returncode == 1 and b"replace 'instanceof' with 'is'" in result.stderr:
            return "obsolete", []
        result.check_returncode()
    tokens = json.loads(result.stdout)
    try:
        ebnf.recognize(tokens, path)
    except ebnf.NoMatch:
        if not negative:
            raise
        return "reject", tokens
    # Some negative cases require context, range checks or import resolution.
    return "accept", tokens


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--jar", type=Path, required=True, help="ANTLR 4 complete JAR")
    parser.add_argument("compiler", type=Path, nargs="?", default=ROOT / "out/dumletc")
    args = parser.parse_args()
    sync_antlr.check()
    jar = args.jar.resolve(strict=True)
    compiler = args.compiler.resolve(strict=True)
    with tempfile.TemporaryDirectory(prefix="dumlet-antlr-") as directory:
        work = Path(directory)
        subprocess.run(["java", "-jar", jar, "-Werror", "-encoding", "UTF-8",
                        "-o", work, sync_antlr.G4], check=True, timeout=60)
        subprocess.run(["javac", "-encoding", "UTF-8", "-cp", jar, "-d", work,
                        *work.glob("*.java"), HERE / "CheckAntlr.java"], check=True, timeout=60)
        manifest = work / "tokens.txt"
        with manifest.open("w", encoding="utf-8") as output:
            for path, negative in sources(work):
                verdict, tokens = expectation(compiler, path, negative)
                print(verdict, path, file=output)
                for token in tokens:
                    kind, text = token["kind"], token["text"]
                    if kind == "Identifier" and text in ebnf.CONTEXTUAL:
                        kind = repr(text)
                    print(kind, token["line"], token["column"], b64encode(text.encode()).decode(), file=output)
        subprocess.run(["java", "-cp", os.pathsep.join([str(work), str(jar)]),
                        "CheckAntlr", manifest], check=True, timeout=120)


if __name__ == "__main__":
    main()
