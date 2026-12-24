"""Reproducible async acceptance tests with isolated outputs and a manual clock."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import platform
import re
import shlex
import subprocess
import sys
import tempfile

from native.toolchain import arm_tools

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
sys.path.insert(0, str(ROOT / "test/native"))
from native_tools import EXE, Toolchain
EXPECTED = json.loads((HERE / "ok/expected.json").read_text())
MODES = {"default": []}
for level in ("0", "1", "2", "ssa"):
    for alloc in ("stack", "linear"):
        MODES[f"{level}-{alloc}"] = [
            "--ssa-roundtrip" if level == "ssa" else "--opt=" + level,
            "--regalloc=" + alloc]
MODES.update(debug=["-d"], arc=["-r"], arc_opt=["-r", "--opt=2", "--regalloc=linear"])


# An interrupted or failed case keeps the exact invocation and both streams.
def run(args, expect=0, timeout=15):
    command = shlex.join(map(str,args))
    with (logdir / "commands.txt").open("a", encoding="utf8") as commands:
        print(command, file=commands)
    p = subprocess.run(args, cwd=ROOT, capture_output=True, timeout=timeout)
    with (logdir / "results.jsonl").open("a", encoding="utf8") as log:
        print(json.dumps(dict(command=command, status=p.returncode, expected=expect,
                              stdout=p.stdout.decode(errors="replace"),
                              stderr=p.stderr.decode(errors="replace"))), file=log)
    if p.returncode != expect:
        raise AssertionError(f"{args} returned {p.returncode}\n{p.stdout!r}\n{p.stderr!r}")
    return p


def reject(compiler, work):
    count = 0
    for source in sorted((HERE / "invalid").glob("*.dum")):
        category = source.read_text().split()[1]
        target = work / (source.stem + ".vm")
        debug = target.with_suffix(".obj.json")
        for previous in (False, True):
            if previous:
                for file in (target, debug):
                    file.write_bytes(b"previous")
            p = run([compiler, "-d", "-o", target, source], 1)
            message = (p.stdout + p.stderr).decode(errors="replace")
            assert source.name in message and re.search(r"2:\d+ .*" + category, message), message
            for file in (target, debug):
                assert file.read_bytes() == b"previous" if previous else not file.exists()
            count += 1
    return count


def trace_log(stderr, work):
    rows, ids = [], {}
    for line in stderr.decode().splitlines():
        frame, ms, event, task, kind, pc = line.split()
        ids.setdefault(task, len(ids) + 1)
        rows.append(dict(sequence=len(rows), frame=int(frame), gameTimeMs=int(ms),
                         event=event, task=ids[task], function=int(kind), pc=int(pc)))
    (work / "trace.jsonl").write_text("".join(json.dumps(r) + "\n" for r in rows))
    return rows


def check_pair(rows, work):
    resumes = [(r["frame"], r["task"], r["pc"]) for r in rows if r["event"] == "resume"]
    assert resumes == [(0, 1, 0), (0, 2, 0), (0, 3, 0), (2, 2, 1), (2, 3, 1),
                       (4, 2, 2), (4, 3, 2), (4, 1, 1), (5, 1, 3)], resumes
    assert rows[-1]["event"] == "finish" and rows[-1]["gameTimeMs"] == 1500
    before, frames, after = [(work / "ir" / ("async-" + key + ".txt")).read_text()
                             for key in ("before", "frames", "after")]
    assert before.count("Await ") == 5 and before.count("TaskComplete") == 2
    assert frames.count("damage@") == 2 and "first@" in frames
    assert not any(op in after for op in ("TaskCreate", "Await ", "TaskComplete"))
    assert after.count("function main.v(") == 1


EXTENDED = {"array": "18", "result": "46", "method": "11", "generic": "10", "closure": "19",
            "string_args": "abc37", "cancel_managed": "20", "multi_string": "hello51hello52",
            "reflect": "21"}


def dvm_suite(build, work, modes, embedded, sanitize):
    compiler = build / ("dumlet.exe" if os.name == "nt" else "dumletc")
    count = 0
    if embedded:
        run(["make", "-f", "test/async/runtime/tests.mk", f"OUT={work}",
             f"SANITIZE={int(sanitize)}", "scheduler", "async-embed"], timeout=120)
        run([work / "scheduler"])
        count += 1
    else:
        count += reject(compiler, work)
    for mode, options in modes.items():
        for name, expected in EXPECTED.items():
            case = work / mode / name
            case.mkdir(parents=True)
            vm = case / "script.vm"
            clock = HERE / "traces" / ("attack_pair.clock" if name == "attack_pair" else "default.clock")
            dump = ["--dump-ir=" + str(case / "ir")] if name == "attack_pair" else []
            run([compiler, "--verify-ir", *options, *dump, "-o", vm, HERE / "ok" / (name + ".dum")])
            assert vm.read_bytes().startswith(b"!async_v1\n")
            if embedded:
                result = run([work / "async-embed", vm, clock, name])
            else:
                result = run([build / "dvm", "--async-trace", "--async-clock=" + str(clock), vm])
                rows = trace_log(result.stderr, case)
                if name == "attack_pair":
                    check_pair(rows, case)
            assert result.stdout == expected.encode(), (name, mode, result.stdout, expected)
            count += 1
    for name, expected in EXTENDED.items():
        for option in (["--opt=0"], ["--opt=2", "--regalloc=linear"]):
            vm = work / (name + option[0][-1] + ".vm")
            run([compiler, "--verify-ir", *option, "-I", "test/lib", "-r", "-o", vm,
                 HERE / "extended" / (name + ".dum")])
            clock = HERE / "traces/default.clock"
            cmd = [work / "async-embed", vm, clock, name] if embedded else [
                build / "dvm", "-r", "--async-clock=" + str(clock), vm]
            result = run(cmd)
            assert result.stdout == expected.encode(), (name, result.stdout)
            count += 1
    for name in (("empty", "once", "event", "events", "instances", "limit", "instant_limit", "chain_limit", "callback", "stress", "sync") if embedded else ("negative", "limit", "cancelled", "invalid_key", "event")):
        vm = work / (name + ".vm")
        run([compiler, "--verify-ir", "-d", "-o", vm, HERE / "runtime" / (name + ".dum")])
        if embedded:
            run([work / "async-embed", vm, "-", name])
        else:
            result = run([build / "dvm", vm], 1)
            assert {"event": b"embedded host", "invalid_key": b"invalid event key", "limit": b"instruction limit", "negative": b"invalid delay", "cancelled": b"awaited task cancelled"}[name] in result.stderr
        count += 1
    if embedded:
        run([work / "async-embed", work / "sync.vm", work / "reflect0.vm", "mixed"])
        count += 1
    else:
        for header in (b"!async_v1", b"!async_v2\n", b"!async_v1\n!async_v1\n", b"!async_v1\n!bogus\n"):
            vm = work / "invalid-header.vm"
            vm.write_bytes(header)
            assert b"invalid async header" in run([build / "dvm", vm], 1).stderr
            count += 1
        for bad in ("", "-1 0\n", "2 20\n1 10\n", "0 0\n1 1000\n", "0 0 extra\n", "0 18446744073709551616\n", "0+0\n"):
            clock = work / "bad.clock"
            clock.write_text(bad)
            run([build / "dvm", "--async-clock=" + str(clock), work / "default/attack_pair/script.vm"], 1)
            count += 1
        vm = work / "default/attack_pair/script.vm"
        twice = run([build / "dvm", "-t", "--async-clock=" + str(HERE / "traces/attack_pair.clock"), vm])
        assert twice.stdout == b"220220"
        count += 1
    return count


def portable_suite(build, work, target, modes, cc, sanitize):
    backend = "wasm" if target == "wasm" else "native-c"
    compiler = build / ("dumlet.exe" if EXE else "dumletc")
    tools = Toolchain(cc, sanitize)
    programs = dict(EXPECTED)
    if backend == "wasm":
        del programs["task_string"]
    else:
        programs.update(EXTENDED)
    count = 0
    for mode, options in modes.items():
        failures = {"negative":"invalid delay", "invalid_key":"invalid event key",
                    "cancelled":"awaited task cancelled", "limit":"instruction limit"}
        for name, expected in {**programs, **failures, "event":"123"}.items():
            case = work / mode / name
            case.mkdir(parents=True)
            group = "extended" if name in EXTENDED else "ok" if name in EXPECTED else "runtime"
            source = HERE / group / (name + ".dum")
            arc = ["-r"] if group == "extended" else []
            scenario = expected if name in failures else "event" if name == "event" else "ok"
            clock = HERE / "traces" / ("attack_pair.clock" if name == "attack_pair" else "default.clock")
            output = case / ("program.wasm" if backend == "wasm" else "program.c")
            compile_args = [compiler, "--verify-ir", *options, *arc, "-I", "test/lib"]
            run([*compile_args, "--backend=" + backend, "-o", output, source])
            run([*compile_args, "-o", case / "reference.vm", source])
            if name != "event":
                reference = run([build / ("dvm"+EXE), *arc, "--async-trace", "--async-clock=" + str(clock),
                                 case / "reference.vm"], int(name in failures))
                if name in failures:
                    assert expected.encode() in reference.stderr
            if backend == "wasm":
                run(["wasm-validate", output])
                result = run(["node", HERE / "wasm/host.mjs", output, clock, scenario])
            else:
                exe = case / ("program" + EXE)
                runner = []
                level = 0 if mode == "default" else 2
                inputs = [output, ROOT / "dvm/dvm_task.c", HERE / "native/host.c"]
                if target in ("arm", "arm926"):
                    cmd, runner = arm_tools(build, target)
                    run([*cmd, "-std=c11", f"-O{level}", "-ffp-contract=off", "-Idvm", *inputs, "-o", exe],
                        timeout=90)
                else:
                    objects = []
                    for src in inputs:
                        obj = (case if src == output else case.parent) / (src.stem+".obj")
                        if not obj.exists():
                            run(tools.compile(src, obj, level, defines=["NDEBUG"] if level else []), timeout=90)
                        objects.append(obj)
                    run(tools.link(objects, exe), timeout=90)
                result = run([*runner, exe, clock, scenario])
            if name in failures or name == "event":
                if name == "event":
                    assert result.stdout == b"123"
                count += 1
                continue
            rows = trace_log(result.stderr, case)
            assert rows and reference.stderr.splitlines() == result.stderr.splitlines(), (name, mode, reference.stderr[:300], result.stderr[:300])
            assert result.stdout == reference.stdout == expected.encode(), (name, mode, result.stdout)
            count += 1
    for name in (("task_string", "external") if backend == "wasm" else ("external",)):
        path = HERE / "ok/task_string.dum" if name == "task_string" else HERE / "runtime/callback.dum"
        output = work / ("bad.wasm" if target == "wasm" else "bad.c")
        p = run([compiler, "--backend=" + backend, "-o", output, path], 1)
        assert b"portable backend" in p.stderr + p.stdout and not output.exists()
        count += 1
    return count


def vulkan_suite(build, work, nested=False):
    tools = build / "async-tools/sysroot/usr"
    include = Path(os.getenv("VULKAN_INCLUDE", tools / "include" if tools.is_dir() else "/usr/include"))
    if tools.is_dir():
        os.environ["PATH"] = str(tools / "bin") + os.pathsep + os.environ["PATH"]
        if (tools / "share/vulkan/explicit_layer.d").is_dir():
            os.environ.setdefault("VK_LAYER_PATH", str(tools / "share/vulkan/explicit_layer.d"))
            os.environ["LD_LIBRARY_PATH"] = str(tools / "lib/x86_64-linux-gnu") + os.pathsep + os.environ.get("LD_LIBRARY_PATH", "")
    os.environ["VK_INSTANCE_LAYERS"] = "VK_LAYER_KHRONOS_validation"
    compiler = build / ("dumlet.exe" if os.name == "nt" else "dumletc")
    base = HERE / "vulkan"
    host = work / "async-gpu"
    run(["make", "-f", "test/async/runtime/tests.mk", f"OUT={work}", f"VULKAN_INCLUDE={include}", "async-gpu"], timeout=120)
    if nested:
        sys.path.insert(0, str(HERE.parent))
        from nested.control import kernels
        return check_kernels(compiler, host, work, kernels())
    run([compiler, "--verify-ir", "-o", work / "submit.vm", base / "submit.dum"])
    run([build / "dvm", work / "submit.vm"], 1)
    count = 1
    for name in ("reference", "increment", "frames"):
        spv = work / (name + ".spv")
        if name == "reference":
            run(["glslangValidator", "-V", "--target-env", "vulkan1.2", "-o", spv, base / "reference.comp"])
        else:
            run([compiler, "--backend=spirv", "--verify-ir", "--dump-ir=" + str(work / name),
                 "-o", spv, base / (name + ".dum")])
            layout = json.loads(spv.with_suffix(".layout.json").read_text())
            assert layout["elementBytes"] == 4 and layout["localSize"] == 64 and layout["entry"] == "main"
            assert layout["stateWords"] == (6 if name == "frames" else 0)
            assert layout["bindings"] == ([0,1,2] if name == "frames" else [0,1])
        run(["spirv-val", "--target-env", "vulkan1.2", spv])
        asm = run(["spirv-dis", spv]).stdout
        spv.with_suffix(".spvasm").write_bytes(asm)
        assert b"LocalSize 64 1 1" in asm and b"Binding 1" in asm and b"ArrayStride 4" in asm
        log = run([host, spv, "frames" if name == "frames" else work / "submit.vm"], timeout=40)
        (work / (name + ".log")).write_bytes(log.stdout + log.stderr)
        print(log.stdout.decode(), end="")
        assert b"Validation Error" not in log.stdout + log.stderr and not log.stderr, log.stderr
        count += 1
    # Failure writing the layout must preserve an already published shader.
    previous = work / "previous.spv"
    previous.write_bytes(b"previous")
    previous.with_suffix(".layout.json").mkdir()
    run([compiler,"--backend=spirv","-o",previous,base / "increment.dum"],1)
    assert previous.read_bytes()==b"previous"
    count += 1
    signature = "(int[] x, int[] y, int i, int n)"
    for source, error in [
        ("@compute void bad(int i){}", "COMPUTE_LAYOUT"),
        ("int f(int x) { return f(x); } @compute void bad" + signature + "{ y[i]=f(x[i]); }", "recursive"),
        ("@computeFrames async Task bad" + signature + "{ await delay(1); }", "unsupported call"),
        ("void host(); @compute void bad" + signature + "{ host(); }", "unsupported call"),
        ("@compute void bad" + signature + "{ await nextFrame(); }", "ASYNC_CONTEXT"),
    ]:
        path = work / "invalid.dum"
        path.write_text(source)
        p = run([compiler, "--backend=spirv", "-o", work / "invalid.spv", path], 1)
        assert error.encode() in p.stderr + p.stdout and not (work / "invalid.spv").exists()
        count += 1
    return count

def check_kernels(compiler, host, work, cases):
    entry = """
@compute void transform(int[] src, int[] dst, int index, int count) {
    if (index < count) dst[index] = calc(src[index]);
}
"""
    count = 0
    for name, kernel, expected in cases:
        source, spv = work / (name + ".dum"), work / (name + ".spv")
        source.write_text(kernel + entry, encoding="utf8")
        run([compiler, "--backend=spirv", "--verify-ir", "-o", spv, source])
        run(["spirv-val", "--target-env", "vulkan1.2", spv])
        # With 64 threads per group, the last group has only one active lane.
        inputs = [i % 9 for i in range(65)]
        vectors = work / (name + ".txt")
        vectors.write_text("".join(f"{n} {expected(n)}\n" for n in inputs))
        p = run([host, spv, "vectors", vectors], timeout=40)
        if b"vectors 65 passed" not in p.stdout or p.stderr or b"Validation Error" in p.stdout:
            raise AssertionError((name, p.stdout, p.stderr))
        if count == 0:
            print(p.stdout.decode().splitlines()[0], flush=True)
        count += 1
    if count != 160:
        raise AssertionError(f"Expected 160 kernels, got {count}")
    return count


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--bin", type=Path, default=ROOT / "out")
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--target", choices=["dvm", "embedded", "native-c", "wasm", "arm", "arm926", "vulkan"], default="dvm")
    parser.add_argument("--all-modes", action="store_true")
    parser.add_argument("--nested", action="store_true", help="Run the nested control kernels on Vulkan")
    parser.add_argument("--sanitize", action="store_true")
    parser.add_argument("--cc", help="C compiler for the native-c suite")
    args = parser.parse_args()
    if args.nested and args.target != "vulkan":
        parser.error("--nested requires --target vulkan")
    if args.nested and args.all_modes:
        parser.error("use either --nested or --all-modes")
    if args.sanitize and args.target not in ("embedded", "native-c"):
        parser.error("--sanitize requires --target embedded or native-c")
    args.out.mkdir(parents=True, exist_ok=True)
    work = Path(tempfile.mkdtemp(prefix=args.target + "-", dir=args.out.resolve()))
    print(work, flush=True)
    global logdir
    logdir = work
    settings = dict(platform=platform.platform(), python=sys.version, arguments=sys.argv,
                    compiler=str(args.bin.resolve()), target=args.target, sanitize=args.sanitize)
    (work / "environment.json").write_text(json.dumps(settings, indent=2))
    modes = MODES if args.all_modes else {"default": []}
    if args.target == "vulkan":
        count = vulkan_suite(args.bin.resolve(), work, args.nested)
    elif args.target in ("dvm", "embedded"):
        count = dvm_suite(args.bin.resolve(), work, modes, args.target == "embedded", args.sanitize)
    else:
        modes = {k: v for k, v in modes.items() if k in ("default", "1-stack", "2-stack")}
        count = portable_suite(args.bin.resolve(), work, args.target, modes, args.cc, args.sanitize)
    report = dict(target=args.target, passed=count, modes=list(modes))
    if args.nested:
        report.update(suite="nested", lanes=65)
    digests = {str(p.relative_to(work)): hashlib.sha256(p.read_bytes()).hexdigest()
               for p in sorted(work.rglob("*")) if p.is_file()
               and (p.suffix in (".vm",".c",".spv",".wasm",".txt") or p.name=="program")}
    (work / "sha256.json").write_text(json.dumps(digests, indent=2) + "\n")
    for name in ("summary.json", "results.json"):
        (work / name).write_text(json.dumps(report, indent=2) + "\n")
    print(f"{args.target}: {count} passed")


if __name__ == "__main__":
    main()
