"""Build the generated module separately from its host and check the public ABI."""
import argparse
from concurrent.futures import ThreadPoolExecutor
import hashlib
import json
import os
from pathlib import Path
import platform
import re
import subprocess
import sys
import tempfile
import threading
import time

import cases
from bindings import binding_suite
from objects import object_suite
from native_tools import EXE, Toolchain
from deploy import deployment

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
MODES = {"default": [], "o0": ["--opt=0"], "ssa": ["--ssa-roundtrip"],
         "o1": ["--opt=1"], "o2": ["--opt=2", "--regalloc=linear"]}
SUITES = ("sync", "numeric", "array", "object", "text", "managed", "ffi", "deploy")


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def check(condition, detail):
    if not condition:
        raise AssertionError(detail)


def save(path, value):
    path.write_text(json.dumps(value, indent=2, default=str)+"\n", encoding="utf8")


def lf(raw):
    return raw.replace(b"\r\n", b"\n")


class Run:
    def __init__(self, args):
        self.args = args
        self.tools = Toolchain(args.cc, args.sanitize)
        self.build = args.bin.resolve()
        self.compiler = self.build / ("dumlet.exe" if EXE else "dumletc")
        self.dl = self.build / ("dl"+EXE)
        self.vm = self.build / ("dvm"+EXE)
        args.out.mkdir(parents=True, exist_ok=True)
        self.work = Path(tempfile.mkdtemp(prefix="native-", dir=args.out.resolve()))
        print(self.work, flush=True)
        self.counts = {}
        self.objects = {}
        self.results = []
        self.cache_lock = threading.Lock()
        self.log_lock = threading.Lock()
        self.env = dict(os.environ)
        if args.sanitize:
            self.env.update(ASAN_OPTIONS="detect_leaks=1", UBSAN_OPTIONS="halt_on_error=1")
        meta = dict(options=vars(args), platform=platform.platform(), command=sys.argv)
        headers = [ROOT/"dvm/dvm_task.c", ROOT/"dvm/dvm_task.h", ROOT/"dvm/dumlet_native.h",
                   ROOT/"dvm/include/dvm_utf8.h", *(ROOT/"dvm/native").glob("*.h")]
        meta["inputs"] = {str(p): digest(p) for p in [self.compiler, self.dl, self.vm, *headers]}
        if (ROOT/".git").exists():
            meta["commit"] = self.run("git", "rev-parse", "HEAD").stdout.decode().strip()
            meta["changes"] = self.run("git", "status", "--short", "-uall").stdout.decode()
        for tool in {self.tools.cc, self.tools.cxx}:
            version = self.run(tool, "/?" if self.tools.msvc else "--version")
            meta[tool] = (version.stdout+version.stderr).decode(errors="replace").splitlines()[:3]
        save(self.work/"environment.json", meta)

    def run(self, *argv, status=0, env=None, timeout=120):
        cmd = list(map(str, argv))
        record = {"cmd": cmd, "expected": status}
        if env:
            record["env"] = env
        start = time.monotonic_ns()
        try:
            p = subprocess.run(cmd, cwd=ROOT, env={**self.env, **(env or {})}, capture_output=True, timeout=timeout)
            record.update(status=p.returncode, stdout=p.stdout.decode(errors="replace"),
                          stderr=p.stderr.decode(errors="replace"))
            check(p.returncode == status, (cmd, p.returncode, p.stdout[:500], p.stderr[:1800]))
            return p
        finally:
            record["elapsed_ns"] = time.monotonic_ns()-start
            with self.log_lock, (self.work/"commands.jsonl").open("a", encoding="utf8") as f:
                print(json.dumps(record), file=f)

    def source(self, folder, src):
        if isinstance(src, Path):
            return src
        path = folder / "input.dum"
        path.write_text(src, encoding="utf8")
        return path

    def emit(self, folder, src, flags):
        script = self.source(folder, src)
        output = folder / "program.c"
        ir = folder / "ir"
        self.run(self.compiler, "--backend=native-c", *flags, "--verify-ir", "--dump-ir="+str(ir),
                 "-o", output, script)
        for name in ("native-layout", "native-input", "stats", "timings"):
            check((ir/(name+".txt")).is_file(), (folder, name))
        return output

    def build_exe(self, src, host, level, *, asynchronous=False, fixed=False):
        folder = src.parent
        cpp = host.suffix == ".cpp"
        tag = f"{level}" + ("-fixed" if fixed else "")
        obj = folder/f"program{tag}.obj"
        defs = ["NDEBUG"] if level else []
        if asynchronous:
            defs.append("DUMLET_NATIVE_CONTEXT_ONLY")
        if fixed:
            defs.extend(["DUMLET_FIXED_POOL", "DUMLET_TASK_LIMIT=512"])
        self.run(*self.tools.compile(src, obj, level, defines=defs))
        objs = [obj]
        for path in [host] + ([ROOT/"dvm/dvm_task.c"] if asynchronous else []):
            key = (path, level)
            with self.cache_lock:
                if key not in self.objects:
                    cached = self.work/f"{path.stem}{level}.obj"
                    self.run(*self.tools.compile(path, cached, level, cpp=path.suffix == ".cpp",
                                                 defines=["NDEBUG"] if level else []))
                    self.objects[key] = cached
            objs.append(self.objects[key])
        exe = folder / (f"app{tag}"+EXE)
        self.run(*self.tools.link(objs, exe, cpp=cpp))
        return exe

    def answer(self, exe, expected, stdout, settings=None):
        p = self.run(exe, "once", *(settings or []))
        check(lf(p.stdout) == stdout.encode(), (exe, p.stdout[:200], stdout[:200]))
        check(p.stderr.startswith(b"DN_REPORT "), (exe, p.stderr))
        stats = json.loads(p.stderr[len(b"DN_REPORT "):])
        check(stats["result"] == expected, (exe, expected, stats))
        return stats

    def failure(self, exe, code, settings):
        p = self.run(exe, "once", *settings, status=1)
        check(not p.stdout and f"DN_ERROR {code}".encode() in p.stderr, (exe, p.stdout, p.stderr))
        check(re.search(rb"\.dum:[1-9]\d*:[1-9]\d*:", p.stderr), (exe, p.stderr))

    def program(self, folder, name, mode, ok, bad):
        if name in ok:
            src, expected, stdout, flags = ok[name]
        else:
            src, code, settings = bad[name]
            flags = []
        if name == "unordered":
            # DVM uses the equality and greater-than flags for all six
            # predicates, including unordered float operands. Compare its
            # printed mask to the full int32 returned by the native program.
            probe = folder / "predicates.dum"
            probe.write_text('void printf(string fmt, int bits);\n' + src.replace(
                'return test(z/z);', 'printf("%d", test(z/z)); return 0;'), encoding="utf8")
            vm = folder / "predicates.vm"
            self.run(self.compiler, "--backend=dvm", *MODES[mode], "--verify-ir", "-o", vm, probe)
            mask = self.run(self.vm, vm).stdout
            check(mask == str(expected).encode(), (mode, mask, expected))
        generated = self.emit(folder, src, [*MODES[mode], *flags])
        for level in ([0,2] if self.args.matrix else [0 if mode in ("default", "o0") else 2]):
            exe = self.build_exe(generated, HERE/"host.c", level)
            if name in bad:
                self.failure(exe, code, settings)
                continue
            stats = self.answer(exe, expected, stdout)
            if name == "array":
                check((stats["alloc"], stats["free"], stats["live"]) == (1,1,0), stats)
            if name == "fib":
                for metric, pos, kind in (("blocks",0,cases.LIMIT), ("depth",1,cases.DEPTH),
                                          ("frame",2,cases.FRAME)):
                    check(stats[metric] > 1, stats)
                    for delta in (-1,0,1):
                        limits = [0]*4
                        limits[pos] = stats[metric]+delta
                        if delta == -1:
                            self.failure(exe, kind, limits)
                        else:
                            self.answer(exe, expected, stdout, limits)
            self.results.append(dict(path=exe.relative_to(self.work), stats=stats))

    def reject(self, name, source, flags=()):
        folder = self.work / ("reject-"+name)
        folder.mkdir()
        script = self.source(folder, source)
        output = folder/"previous.c"
        for existed in (False,True):
            if existed:
                output.write_bytes(b"previous")
            p = self.run(self.compiler, "--backend=native-c", *flags, "-o", output, script, status=1)
            check((p.stderr or p.stdout) and not list(folder.glob("*.tmp.*")), p)
            check(output.read_bytes() == b"previous" if existed else not output.exists(), output)
            if name in cases.BAD_ENTRY:
                check(b"NC_ENTRY" in p.stderr+p.stdout, p)
            if name == "binding":
                check(b"callback" in p.stderr+p.stdout and b"input.dum" in p.stderr+p.stdout, p)
        return 1

    def context(self, scenario):
        folder = self.work / scenario
        folder.mkdir()
        if scenario == "event":
            src = self.emit(folder, cases.TEST/"async/runtime/event.dum", ["--opt=2"])
            exe = self.build_exe(src, HERE/"instance.cpp", 2, asynchronous=True)
        elif scenario == "binding":
            src = self.emit(folder, cases.FFI, ["--opt=2","--native-allow=callback"])
            exe = self.build_exe(src, HERE/"ffi.c", 2)
        else:
            flags = ["-init_once"] if scenario == "init_once" else []
            src = self.emit(folder, cases.INIT, flags)
            exe = self.build_exe(src, HERE/"instance.cpp", 2)
        self.run(exe, scenario)
        return 1

    def pools(self):
        folder = self.work / "pools"
        folder.mkdir()
        array = (cases.PERF / "array.dum").read_text().partition("int main()")[0]
        wrapped = ('void printf(string fmt, int n);\n' + array +
                   'async Task main(){ printf("%d", calc(100000)); }')
        answers = {"task_string": "value42value42", "multi_string": "hello51hello52",
                   "array": "18", "cancel_managed": "20", "result": "46", "closure": "19",
                   "generic": "10", "string_args": "abc37", "reflect": "21", "method": "11",
                   "wrapper": "12822969"}
        count = 0
        for name, answer in answers.items():
            path = folder / name
            path.mkdir()
            if name == "wrapper":
                src, flags = wrapped, []
            elif name == "task_string":
                src, flags = cases.TEST / "async/ok/task_string.dum", []
            else:
                src, flags = cases.TEST / "async/extended" / (name+".dum"), ["-r", "-I", "test/lib"]
            generated = self.emit(path, src, ["--opt=2", *flags])
            for fixed in (False, True):
                exe = self.build_exe(generated, HERE/"managed.c", 2, asynchronous=True, fixed=fixed)
                self.run(exe, "fixed" if fixed else "dynamic", answer, name)
                count += 1
        return count

    def suite(self, name):
        if name == "deploy":
            return deployment(self)
        if name == "managed":
            stages = self.context("event") + self.pools()
            self.run(sys.executable, ROOT/"test/async/run.py", "--bin", self.build, "--out", self.work/"async",
                     "--target", "native-c", "--cc", self.tools.cc,
                     *(["--sanitize"] if self.args.sanitize else []), "--all-modes", timeout=1800)
            summary, = (self.work/"async").glob("*/summary.json")
            return stages + json.loads(summary.read_text())["passed"]
        if name == "ffi":
            return self.reject("binding", cases.FFI) + self.context("binding") + binding_suite(self)
        count = object_suite(self) if name == "object" else 0
        if name == "sync":
            for bad, src in cases.BAD_ENTRY.items():
                count += self.reject(bad, src)
            count += self.context("repeat") + self.context("init_once")
        ok = getattr(cases, name.upper())
        bad = getattr(cases, "BAD_"+name.upper(), {})
        def execute(pair):
            case, mode = pair
            folder = self.work/name/case/mode
            folder.mkdir(parents=True)
            self.program(folder, case, mode, ok, bad)
            return 2 if self.args.matrix else 1
        modes = MODES if self.args.matrix else ("default","o2")
        with ThreadPoolExecutor(max_workers=self.args.jobs) as pool:
            return count + sum(pool.map(execute, [(case, mode) for case in [*ok, *bad] for mode in modes]))

    def finish(self, failed):
        self.results.sort(key=lambda row: row["path"])
        save(self.work/"summary.json", dict(passed=self.counts, failed=failed, samples=self.results))
        save(self.work/"sha256.json", {str(p.relative_to(self.work)): digest(p)
             for p in sorted(self.work.rglob("*")) if p.is_file() and p.suffix not in (".jsonl",".json")})


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--bin", type=Path, default=ROOT/"out")
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--cc")
    parser.add_argument("--jobs", type=int, default=1)
    parser.add_argument("--suite", choices=(*SUITES, "all"), default="all")
    parser.add_argument("--matrix", action="store_true", help="Dumlet default/O0/SSA/O1/O2 × C O0/O2")
    parser.add_argument("--sanitize", action="store_true")
    args = parser.parse_args()
    test = Run(args)
    failed = True
    try:
        for suite in SUITES if args.suite == "all" else [args.suite]:
            test.counts[suite] = test.suite(suite)
            print(suite, test.counts[suite], "passed", flush=True)
        failed = False
    finally:
        test.finish(failed)


if __name__ == "__main__":
    main()
