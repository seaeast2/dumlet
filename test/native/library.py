"""Replay existing language/library contracts through DVM and the Native C host."""
import argparse
from collections import Counter
from concurrent.futures import ThreadPoolExecutor
import importlib.util
import json
from pathlib import Path
import re
import sys

from native_tools import Toolchain, EXE

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / "backend"))
from compare import ROOT, run, save, digest
from test_core import (TESTS, OUTPUT, REJECT, compiler, player, fixture_flags, get_dl_option,
                       get_dvm_option, read_case, reject_reason, split_options)

FIXTURES = {"language": (TESTS, "*.dum"), "arc": (TESTS / "backend/arc", "*/*.dum"),
            "cross": (TESTS / "backend/acceptance/cross", "*.dum")}
GENERATORS = ("stdlib", "string", "reflection")
SUITES = (*FIXTURES, *GENERATORS)
# These DVM contracts intentionally cannot be run as standalone Native C.
# Require the original DVM result *and* the precise Native C diagnostic.
NATIVE_DIAGNOSTICS = {
    "import_01": "NC_ENTRY: missing global main()",  # library-only input
    "lib_engine_01": "unsupported external dumlet_Image.iis",  # engine binding absent
    "new_01": "unsupported external vmalloc.iii",  # direct numeric VM addresses
    "new_02": "unsupported external vmalloc.iii",  # fixed-pool address reuse
}


def cases(out, suites, seed):
    for group, (folder, pattern) in FIXTURES.items():
        if group not in suites:
            continue
        for path in sorted(folder.glob(pattern)):
            text = path.read_text(encoding="utf-8-sig")
            reject = read_case(path) if REJECT.search(text) else None
            yield group, path.relative_to(folder).with_suffix("").as_posix(), path, reject, None
    # Use the original generators, including their deterministic Python oracles,
    # rejection locations, and both manual/ARC variants of each guest program.
    for group in GENERATORS:
        if group not in suites:
            continue
        spec = importlib.util.spec_from_file_location(group + "_fixtures", TESTS / group / "run.py")
        suite = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(suite)
        selection = [] if group == "reflection" else seed
        for row in suite.inputs(out / group, selection):
            if group == "stdlib":
                memory, name, path, reject = row
                error = None
            else:
                name, memory, path, reject, error = row
            yield group, f"{memory}/{name.with_suffix('').as_posix()}", path, reject, error


def exercise(options, tools, case):
    group, key, src, reject, runtime = case
    folder = options.out / group / key
    folder.mkdir(parents=True)
    code = src.read_text(encoding="utf-8-sig")
    flags = fixture_flags(options.bin, split_options(get_dl_option(code)))
    flags = ["-init_once" if flag == "-c" else flag for flag in flags if flag != "-d"]
    # Reproduce dl's import search when invoking the compiler directly.
    flags.extend(["-I", str(src.parent)])
    if options.opt == "ssa":
        flags.extend(["--opt=0", "--ssa-roundtrip"])
    elif options.opt != "default":
        flags.append("--opt=" + options.opt)
    vm_flags = split_options(get_dvm_option(code))
    unsupported = NATIVE_DIAGNOSTICS.get(key) if group == "language" else None
    data = dict(suite=group, case=key, sha256=digest(src), commands={},
                expected="native-reject" if unsupported else
                "reject" if reject else "error" if runtime else "output")

    def call(stage, args):
        result = data["commands"][stage] = run(folder, stage, args, timeout=120)
        if result["error"]:
            raise ValueError(stage + " " + result["error"])
        return result

    def check():
        vm = folder / "reference.vm"
        generated, obj = folder / "program.c", folder / "program.o"
        exe = folder / ("program" + EXE)
        for target, artifact in [("dvm", vm), ("native-c", generated)]:
            result = call(target, [compiler(options.bin), "--backend=" + target, "--verify-ir",
                                   *flags, src, "-o", artifact])
            if reject:
                reason = reject_reason(result, artifact, src, reject)
                if reason:
                    raise ValueError(target + " " + reason)
            elif target == "native-c" and unsupported:
                if (result["exitCode"] != 1 or artifact.exists() or
                        unsupported not in result["stderr"] + result["stdout"]):
                    raise ValueError("incorrect Native C capability diagnostic")
            elif result["exitCode"] or not artifact.is_file():
                raise ValueError(target + " compile")
        if reject:
            return
        reference = call("reference", [player(options.bin), *vm_flags, vm])
        ref_output = reference["stdout"].replace("\r\n", "\n")
        if runtime:
            status = 73 if group == "reflection" else 72
            if reference["exitCode"] != status or runtime not in reference["stderr"].replace("\r\n", "\n"):
                raise ValueError("DVM diagnostic")
        elif reference["exitCode"] or ref_output != OUTPUT.search(code)[1]:
            raise ValueError("DVM output")
        if unsupported:
            return
        if call("compile", tools.compile(generated, obj, options.c_opt))["exitCode"]:
            raise ValueError("C compile")
        if call("link", tools.link([obj, options.out / "host.o"], exe))["exitCode"]:
            raise ValueError("C link")
        native = call("execute", [exe, "twice" if "-t" in vm_flags else "once"])
        if native["stdout"].replace("\r\n", "\n") != ref_output:
            raise ValueError("Native output")
        stderr = native["stderr"].replace("\r\n", "\n")
        if runtime:
            message = "GetType on null" if group == "reflection" else runtime
            if (native["exitCode"] != 1 or message not in stderr or
                    not re.search(r":\d+:\d+: .+\nDN_ERROR [1-9]\d*\n$", stderr)):
                raise ValueError("Native diagnostic")
        else:
            report = re.fullmatch(r"DN_REPORT (.+)\n", stderr)
            if native["exitCode"] or not report:
                raise ValueError("Native execution")
            stats = data["stats"] = json.loads(report[1])
            if stats["live"] != stats["alloc"] - stats["free"] or stats["bytes"] > stats["peak"]:
                raise ValueError("Native allocation counters")
            if group == "arc" and (stats["live"] or stats["bytes"]):
                raise ValueError("live ARC allocation after collection")

    try:
        check()
        data["stage"] = "passed"
    except ValueError as error:
        data["stage"] = str(error)
        print(group, key, data["stage"], flush=True)
    save(folder / "result.json", data)
    del data["commands"]
    return data


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--bin", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--cc")
    parser.add_argument("--sanitize", action="store_true")
    parser.add_argument("--suite", choices=SUITES, action="append")
    parser.add_argument("--case", action="append", help="fixture stem, repeatable")
    parser.add_argument("--seed", type=int, default=704)
    parser.add_argument("--opt", choices=["default", "0", "ssa", "1", "2"], default="2")
    parser.add_argument("--c-opt", type=int, choices=(0, 1, 2), default=2)
    parser.add_argument("--jobs", type=int, default=3)
    opts = parser.parse_args()
    opts.bin, opts.out = opts.bin.resolve(), opts.out.resolve()
    opts.out.mkdir(parents=True)
    tools = Toolchain(opts.cc, opts.sanitize)
    corpus = list(cases(opts.out, opts.suite or SUITES, opts.seed))
    if opts.case:
        missing = set(opts.case) - {row[2].stem for row in corpus}
        if missing:
            parser.error("no such cases: " + str(sorted(missing)))
        corpus = [row for row in corpus if row[2].stem in opts.case]
    memory = opts.out / ("memory" + EXE)
    obj = opts.out / "memory.o"
    commands = {}
    for stage, args in [
        ("memory-compile", tools.compile(HERE / "memory.c", obj, opts.c_opt, defines=["NDEBUG"])),
        ("memory-link", tools.link([obj], memory)),
        ("memory-test", [memory]),
        ("host", tools.compile(HERE / "host.c", opts.out / "host.o", opts.c_opt)),
    ]:
        commands[stage] = run(opts.out, stage, args)
        save(opts.out / "commands.json", commands)
        if commands[stage]["error"] or commands[stage]["exitCode"]:
            raise SystemExit(stage + " failed, see " + str(opts.out))
    with ThreadPoolExecutor(max_workers=opts.jobs) as pool:
        results = list(pool.map(lambda row: exercise(opts, tools, row), corpus))
    failed = sum(row["stage"] != "passed" for row in results)
    summary = dict(total=len(results), failed=failed, results=results, seed=opts.seed, opt=opts.opt,
                   c_opt=opts.c_opt, sanitize=opts.sanitize, compiler=digest(compiler(opts.bin)),
                   reference=digest(player(opts.bin)), suites=Counter(r["suite"] for r in results),
                   contracts=Counter(r["expected"] for r in results))
    save(opts.out / "summary.json", summary)
    print(f"Native memory checks passed. Contracts {len(results)-failed}/{len(results)} passed.")
    print(dict(summary["contracts"]))
    return int(bool(failed))


if __name__ == "__main__":
    raise SystemExit(main())
