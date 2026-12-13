"""Compare observable ARC behavior with the new O2 passes on and off."""
import json
import re

from compare import ROOT, mode_flags, run, save
from ssa_matrix import execute, require


HEADER = """
import refcnt;
void printf(string fmt, int value);
class Pair { int left; int right; }
"""

# Name, expected stdout, heap allocations and source. Each case keeps at
# least one observable heap object, even with stack promotion enabled.
CASES = [
    ("choice", "1272", 4, """
        int pick(bool first) {
            Pair a=new Pair(); a.left=1;
            Pair b=new Pair(); b.left=7;
            Pair picked=first ? a : b;
            return picked.left * 10 + refcnt(picked);
        }
        int main() {
            printf("%d", pick(true));
            printf("%d", pick(false));
            return 0;
        }"""),
    ("fields", "335899115559", 1, """
        void change(Pair p) { p.left=9; clearmem(); }
        int readFields(Pair p, Pair alias, bool flag, int n) {
            int a=p.left;
            p.right=42;
            int b=p.left;
            alias.left=5;
            int c=p.left;
            if (flag) p.left=8;
            int d=p.left;
            for (int i=0; i<n; i++) p.left+=1;
            int e=p.left;
            change(p);
            return a*100000+b*10000+c*1000+d*100+e*10+p.left;
        }
        int main() {
            Pair p=new Pair();
            p.left=3;
            printf("%d", readFields(p,p,true,1));
            p.left=1;
            printf("%d", readFields(p,p,false,0));
            return 0;
        }"""),
    ("echo", "P2R1D5D4", 2, """
        class Cell {
            int n;
            ~Cell() { printf("D%d", n); }
        }
        Cell echo(Cell arg) { printf("P%d", refcnt(arg)); return arg; }
        int main() {
            Cell item=new Cell();
            item.n=4;
            item=item;
            item=echo(item);
            printf("R%d", refcnt(item));
            Cell other=new Cell();
            other.n=5;
            other=null;
            item=null;
            clearmem();
            return 0;
        }"""),
    ("manual", "R2R1R1", 1, """
        int main() {
            Pair p=new Pair();
            incref(p);
            printf("R%d", refcnt(p));
            decref(p);
            printf("R%d", refcnt(p));
            p=p;
            printf("R%d", refcnt(p));
            return 0;
        }"""),
    ("recursive", "6", 3, """
        int recurse(int n) {
            if (n==0) return 0;
            Pair p=new Pair();
            p.left=n;
            return p.left+recurse(n-1);
        }
        int main() { printf("%d", recurse(3)); return 0; }"""),
    ("loop", "3", 3, """
        int main() {
            int sum=0;
            for (int i=0; i<3; i++) {
                Pair p=new Pair();
                p.left=i;
                sum+=p.left;
            }
            printf("%d", sum);
            return 0;
        }"""),
]

ERRORS = [
    ("underflow", "ARC refcount underflow", "setref(p); decref(p);"),
    ("overflow", "ARC refcount overflow", "for (int i=0; i<65535; i++) incref(p);"),
    ("allocation", "Invalid heap allocation", "int[] bad=new int[40];"),
]


def expected_failure(folder, build, probe, source, expected, allocator, options):
    # Deliberate failures go through the probe's error handler so a native
    # abort, timeout or other runtime error cannot masquerade as success.
    folder.mkdir()
    vm = folder / "out.vm"
    comp = run(folder, "compile", [build / "dumlet.exe", *mode_flags("dvm", "2-" + allocator),
                                   *options, "-r", "-I", "test/lib", f"--dump-ir={folder / 'ir'}",
                                   source, "-o", vm])
    save(folder / "compile.json", comp)
    require(comp["exitCode"] == 0 and vm.is_file(), f"compilation failed in {folder}")
    result = run(folder, "execute", [probe, "--counts", "--expect-error", expected, "-r", vm])
    save(folder / "execute.json", result)
    messages = re.findall(r"^DVM_EXPECTED_ERROR (.+)$", result["stderr"], re.M)
    require(result["exitCode"] == 71 and not result["stdout"] and
            len(messages) == 1 and messages[0].startswith(expected),
            f"wrong failure in {folder}: {result}")

    def report(tag):
        records = re.findall(rf"^{tag} (.+)$", result["stderr"], re.M)
        require(len(records) == 1, f"missing or duplicate {tag} in {folder}")
        return json.loads(records[0])

    heap, counts = report("ARC_HEAP"), report("DVM_COUNTS")
    # Execution stops before cleanup. The first allocation must have
    # succeeded and remain live at the point of failure.
    require(heap == dict(alloc=1, free=0, live=1, peak=1, invalid=0), f"{folder}: {heap}")
    require(counts["incref"] == (65535 if source.stem == "overflow" else 1)
            and counts["decref"] == 0, f"wrong count at failure in {folder}")
    return [counts[k] for k in ("incref", "decref", "pin", "unpin")]


def trace(folder):
    # Compare allocation IDs instead of addresses, which vary with layout.
    return re.findall(r"^ARC_TRACE id=(\d+) offset=\d+ event=(\w+) before=(\d+) after=(\d+)",
                      (folder / "probe.stderr").read_text(), re.M)


def compare_trace(name, base, full, allocations):
    before, after = trace(base), trace(full)
    require(sum(event[1] == "alloc" for event in before) == allocations,
            f"incomplete trace in {base}")
    if name == "echo":
        # The one legal deletion, item=item, changes no other event.
        pair = [("1", "incref", "1", "2"), ("1", "decref", "2", "1")]
        require(any(before[i:i+2] == pair and before[:i] + before[i+2:] == after
                    for i in range(len(before))), f"unexpected ARC changes in {full}")
    else:
        require(before == after, f"ARC trace differs in {full}")


def check_ir(folder, name, full):
    ir = folder / "ir"
    text = (ir / "optimized.txt").read_text(encoding="utf-8")
    stats = {stage: int(n) for stage, n in re.findall(
        r"^\d+-([\w-]+) .*?\bapplied=(\d+)", (ir / "stats.txt").read_text(), re.M)}
    require("ownership=allocate" in text and "frameObject=" not in text,
            f"expected heap allocation in {folder}")
    require(not re.search(r"promoted (owned|manual)", text), f"promoted owner in {folder}")
    if not full:
        require(not {"ptr-ssa", "load-cse", "arc-opt", "stack-objects"}.intersection(stats),
                f"unexpected O2 pass in {folder}")
        return
    require(stats["stack-objects"] == 0 and stats["arc-opt"] == int(name == "echo"),
            f"unexpected ownership optimization in {folder}")
    if name == "choice":
        require(stats["ptr-ssa"] and "promoted borrowed" in text and ":Ptr = Phi" in text,
                f"missing borrowed pointer Phi in {folder}")
    elif name == "fields":
        memory = (ir / "memory-ssa.txt").read_text(encoding="utf-8")
        require(stats["load-cse"] and all(node in memory for node in
                ("MemoryUse", "MemoryDef", "MemoryPhi")), f"missing Memory SSA in {folder}")
    elif name == "echo":
        body = re.search(r"^function echo.*?(?=^function |\Z)", text, re.M | re.S)
        require(body and re.search(r"Call incref\.vo .*ownership=retain", body[0]),
                f"missing parameter retain in {folder}")
    elif name == "manual":
        require(all(re.search(call + r"\.vo .*ownership=manual", text) for call in ("incref", "decref")),
                f"manual operation lost in {folder}")


def check_ownership(build, out):
    probe = ROOT / "test/tmp/arc-probe" / build.name / "probe.exe"
    cases = CASES + [(name, error, None, "int main() { Pair p=new Pair(); p.left=7; "
                      + body + " return p.left; }") for name, error, body in ERRORS]
    for name, expected, allocations, code in cases:
        root = out / name
        root.mkdir(parents=True)
        source = root / (name + ".dum")
        source.write_text(HEADER + code + "\n", encoding="utf-8")
        for allocator in ("stack", "linear"):
            base, full = root / (allocator + "-base"), root / (allocator + "-full")
            failures = []
            for folder, options in [(base, ["--disable-pass=ssa-opt"]), (full, [])]:
                if allocations is None:
                    failures.append(expected_failure(folder, build, probe, source, expected,
                                                     allocator, options))
                else:
                    result = execute(folder, build, probe, source, expected, ["-r", "-I", "test/lib"],
                                     allocator, options)
                    require(result["heap"]["alloc"] == allocations, f"heap count in {folder}")
                check_ir(folder, name, folder == full)
            if failures:
                require(failures[0] == failures[1], f"changed failure in {full}")
            else:
                compare_trace(name, base, full, allocations)
    print(build.name, "O2 ownership", len(cases) * 4, "runs passed", flush=True)
