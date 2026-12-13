"""Run source-level O2 experiments with independent pass controls and VM evidence."""
import argparse
from concurrent.futures import ThreadPoolExecutor
from hashlib import sha256
from pathlib import Path
import re
from subprocess import TimeoutExpired

from bench import TARGETS, USES_MEMORY, effect, metadata, optimization_workloads, profile
from compare import ROOT, digest, mode_flags, run, save

PASSES = {"ptr-ssa", "memory-ssa", *TARGETS.values()}


def cases():
    yield from optimization_workloads()
    output = "void printf(string fmt, int n);\n"
    pair = "class Pair { int left; int right; }\n"
    arc = ["-r", "-I", "test/lib"]
    header = "import refcnt;\n" + output + pair
    # After inlining the second index is exactly the first. The aliased
    # write must invalidate the cached field even across the array access.
    yield "inline_alias", output + pair + """
        int identity(int n) { return n; }
        int main() {
            Pair p = new Pair();
            Pair[] items = new Pair[1];
            items[0] = p;
            p.left = 4;
            int before = items[0].left;
            items[identity(0)].left = 7;
            printf("%d", before * 10 + items[0].left);
            delete items;
            delete p;
            return 0;
        }""", "47", []
    yield "escape_alias", header + """
        int observe(Pair value) { return value.left; }
        int main() {
            Pair p = new Pair();
            p = p;
            p.left = 11;
            printf("%d", observe(p));
            return 0;
        }""", "11", arc
    yield "inline_loop", "import refcnt;\n" + output + """
        class Watch {
            int n;
            ~Watch() { printf("D%d", n); }
        }
        int twice(int n) { return n + n; }
        int main() {
            Watch watch = new Watch();
            watch.n = 9;
            int visits = 0;
            int s = 0;
            for (int i = 0; i < 7; i++) s += twice(visits++);
            printf("N%d", visits);
            printf("S%d", s);
            return 0;
        }""", "N7S42D9", arc
    yield "returned", header + """
        Pair make(int n) {
            Pair p = new Pair();
            p.left = n + p.right;
            p.right = n * 3;
            return p;
        }
        int main() {
            Pair result = make(5);
            printf("%d", result.left + result.right);
            return 0;
        }""", "20", arc
    yield "captured", header + """
        ()->int make(int n) {
            Pair p = new Pair();
            p.left = n + p.right;
            p.right = n * 3;
            return ()->int { return p.left + p.right; };
        }
        int main() {
            ()->int read = make(5);
            clearmem();
            printf("%d", read());
            return 0;
        }""", "20", arc
    yield "manual", header + """
        int main() {
            Pair p = new Pair();
            incref(p);
            decref(p);
            incref(p);
            printf("R%d", refcnt(p));
            decref(p);
            printf("R%d", refcnt(p));
            return 0;
        }""", "R2R1", arc
    yield "partial", output + """
        int sum(int n) {
            for (int i = 0; i < 9; i++) n += i;
            return n;
        }
        int tiny(int n) {
            for (int i = 0; i < 1; i++) n += i + 2;
            return n;
        }
        int main() { printf("%d", sum(5) + tiny(3)); return 0; }
        """, "46", []


def variants(name):
    yield "base", ["--disable-pass=ssa-opt"]
    yield "full", []
    targets = [TARGETS[name]] if name in TARGETS else []
    if name == "fields":
        targets.append("memory-ssa")
    if name == "local_object":
        targets.append("ptr-ssa")
    for target in targets:
        active = {target}
        if target in USES_MEMORY:
            active.add("memory-ssa")
        yield "only-" + target, ["--disable-pass=" + p for p in sorted(PASSES - active)]
        yield "without-" + target, ["--disable-pass=" + target]
    if name == "partial":
        for factor in (2, 4):
            yield f"factor-{factor}", [f"--unroll-factor={factor}"]


def require(condition, message):
    if not condition:
        raise ValueError(message)


def execute(folder, build, probe, source, expected, flags, allocator, options):
    folder.mkdir()
    vm = folder / "out.vm"
    dump = folder / "ir"
    command = [build / "dumlet.exe", *mode_flags("dvm", f"2-{allocator}"),
               *options, *flags, f"--dump-ir={dump}", source, "-o", vm]
    compile_result = run(folder, "compile", command)
    save(folder / "compile.json", compile_result)
    require(not compile_result["error"] and compile_result["exitCode"] == 0, "compile failed")
    command = [build / "dvm.exe", *(["-r"] if flags else []), vm]
    proc = run(folder, "execute", command)
    save(folder / "execute.json", proc)
    require(not proc["error"] and proc["exitCode"] == 0 and proc["stdout"] == expected,
            f"expected {expected!r}, got {proc['stdout']!r}, exit {proc['exitCode']}")
    result = metadata(vm, dump)
    trace = folder / "probe.stderr"
    result.update(profile(probe, command, expected, trace))
    # Allocation serials survive address changes. Self-assignment removal may
    # change increments and decrements but never the candidate queue, pinning,
    # collection or destructor order. Keep the full trace for diagnosis.
    lifecycle = sha256()
    for line in trace.read_bytes().splitlines():
        if line.startswith(b"ARC_TRACE ") and not re.search(rb" event=(incref|decref) ", line):
            lifecycle.update(re.sub(rb" offset=\d+ ", b" ", line) + b"\n")
    result["lifecycleHash"] = lifecycle.hexdigest()
    result["bytecodeHash"] = digest(vm)
    result["options"] = options
    result["flags"] = flags
    result["expected"] = expected
    save(folder / "metrics.json", result)
    return result


def check(name, variant, folder, result, base):
    stats = {stage.split("-", 1)[1]: data for stage, data in result["passChanges"].items()}
    activated = PASSES.intersection(stats)
    if variant == "base":
        require(not activated, "new pass ran in the baseline")
        if "-r" in result["flags"]:
            require(result["heap"]["alloc"] > 0, "baseline has no heap activity")
        return
    blocked = {opt.split("=", 1)[1] for opt in result["options"] if opt.startswith("--disable-pass=")}
    require(activated == PASSES - blocked, f"unexpected pass list: {activated}")
    if not result["objectBytes"]:
        require(result["lifecycleHash"] == base["lifecycleHash"], "ARC lifetime trace differs")
    for stage in activated:
        require({"candidates", "applied", "instructionDelta", "blockDelta"} <= stats[stage].keys(),
                f"incomplete statistics: {stage}")
    dump = folder / "ir"
    ir = (dump / "optimized.txt").read_text(encoding="utf-8")
    if variant == "only-memory-ssa":
        memory = (dump / "memory-ssa.txt").read_text(encoding="utf-8")
        require(all(k in memory for k in ("MemoryUse", "MemoryDef", "MemoryPhi")), "missing memory nodes")
        require(result["bytecodeHash"] == base["bytecodeHash"], "analysis changed emitted VM")
    if variant == "without-memory-ssa":
        for stage in USES_MEMORY:
            require(stats[stage].get("rejected.analysis-disabled") and not stats[stage]["applied"],
                    f"missing dependency rejection: {stage}")
    if variant == "only-ptr-ssa":
        require(stats["ptr-ssa"]["applied"] and re.search(r":Ptr .* promoted borrowed", ir),
                "no borrowed pointer promoted")
        require("promoted owned" not in ir, "owner incorrectly promoted")
    if name in TARGETS and (TARGETS[name] in blocked or
                            ("memory-ssa" in blocked and TARGETS[name] in USES_MEMORY)):
        evidence = effect(name, base, result)
        require(evidence["before"] == evidence["after"], f"disabled effect changed: {evidence}")
    if name in TARGETS and variant in ("full", "only-" + TARGETS[name]):
        target = TARGETS[name]
        require(stats[target]["applied"] > 0, f"{target} had no applications")
        evidence = effect(name, base, result)
        require(evidence["passed"], f"missing {target} effect: {evidence}")
        if name == "fixed_loop":
            require(result["dynamic"]["backedges"] == 32768, "inner loop still branches backwards")
        elif name == "self_assign":
            lowered = (dump / "lowered.txt").read_text(encoding="utf-8")
            for kind in ("retain", "release"):
                token = "ownership=" + kind
                require(lowered.count(token) > ir.count(token) > 0, f"missing {token} provenance")
        elif name == "local_object":
            require(result["maxFrameBytes"] >= 8, "frame too small")
            require(re.search(r"^function pair\..*\bobjectBytes=8\b",
                              (dump / "allocated.txt").read_text(encoding="utf-8"), re.M),
                    "missing object region in pair frame")
    if name in ("inline_loop", "inline_alias"):
        require(stats["inline"]["applied"] and stats["inline"]["instructionDelta"] <= 32,
                "inline did not run within the caller budget")
        require(result["dynamic"]["directCalls"] < base["dynamic"]["directCalls"], "call remained")
    if name == "inline_loop":
        require(stats["unroll"]["applied"] and
                stats["inline"]["instructionDelta"] + stats["unroll"]["instructionDelta"] <= 32,
                "combined inline and unroll growth exceeded the caller budget")
    if name == "escape_alias":
        require(stats["arc-opt"]["applied"] and
                result["dynamic"]["decref"] < base["dynamic"]["decref"], "alias was not optimized")
    if name in ("escape_alias", "returned", "captured", "manual"):
        require(result["heap"] == base["heap"] and result["heap"]["alloc"] > 0 and
                not result["objectBytes"], "escaped or observable object left the heap")
    if name == "manual":
        require(result["dynamic"]["incref"] == base["dynamic"]["incref"] and
                result["dynamic"]["decref"] == base["dynamic"]["decref"], "manual reference counts changed")
        require(ir.count("ownership=manual") >= 4, "missing manual provenance")
    if name == "partial":
        if variant == "full":
            require(result["dynamic"]["backedges"] == 9, "unexpected default expansion beyond 8")
        else:
            require(stats["unroll"]["applied"] and 0 < result["dynamic"]["backedges"] < 9,
                    "partial unroll did not reduce loop branches")


def exercise(args, allocator, case):
    name, code, expected, flags = case
    folder = args.out / allocator / name
    folder.mkdir(parents=True)
    source = folder / f"{name}.dum"
    source.write_text(code, encoding="utf-8")
    results = {}
    base = None
    for variant, options in variants(name):
        target = folder / variant
        try:
            metrics = execute(target, args.bin, args.probe, source, expected, flags, allocator, options)
            if variant == "base":
                base = metrics
            require(base, "baseline missing")
            check(name, variant, target, metrics, base)
            results[variant] = "passed"
        except (OSError, ValueError, RuntimeError, KeyError, TimeoutExpired) as error:
            results[variant] = str(error)
            print(allocator, name, variant, error, flush=True)
    save(folder / "summary.json", results)
    return f"{allocator}/{name}", results


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--bin", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--probe", type=Path)
    parser.add_argument("--jobs", type=int, default=3)
    parser.add_argument("--allocators", nargs="+", choices=["stack", "linear"], default=["stack", "linear"])
    parser.add_argument("--cases", nargs="+", choices=[case[0] for case in cases()])
    args = parser.parse_args()
    if args.jobs < 1 or len(set(args.allocators)) != len(args.allocators):
        parser.error("jobs must be positive and allocators must be distinct")
    args.bin = args.bin.resolve(strict=True)
    args.probe = (args.probe or ROOT / "test/tmp/arc-probe" / args.bin.name / "probe.exe").resolve(strict=True)
    args.out = args.out.resolve()
    args.out.mkdir(parents=True)
    unit = run(args.out, "unit", [args.probe, "--self-test"])
    require(unit["exitCode"] == 0 and unit["stdout"].strip() == "ARC_VM_OK", "probe self-test failed")
    with ThreadPoolExecutor(args.jobs) as pool:
        jobs = [pool.submit(exercise, args, alloc, case)
                for alloc in args.allocators for case in cases()
                if not args.cases or case[0] in args.cases]
        results = dict(job.result() for job in jobs)
    passed = sum(status == "passed" for values in results.values() for status in values.values())
    total = sum(map(len, results.values()))
    save(args.out / "matrix.json", dict(passed=passed, total=total, results=results))
    print(f"{args.bin.name} SSA matrix {passed}/{total}")
    return int(passed != total)


if __name__ == "__main__":
    raise SystemExit(main())
