"""Compile and execute standard library cases in both ownership modes."""
import argparse
from collections import deque
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import random
import sys

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent / "backend"))
from acceptance import MODES, check_reject, read_case
from arc.run import audit
from compare import ROOT, capture, digest, save

GROUPS = ("collections", "math", "algorithms", "integration", "negative")
IMPORTS = " ".join(f"-I stdlib/{name}" for name in ("core", "collections", "math", "algorithms"))
SIZES = (0, 1, 7, 8, 9, 16, 17, 20)


def oracle(size, seed):
    """Create a replayable Dumlet input and independent Python output."""
    rng = random.Random(seed + size)
    xs, stack, queue = [], [], deque()
    code = [
        "// 테스트 목적: 경계 크기와 고정 시드 연산을 Python 참조 결과와 비교한다.",
        "import Algorithms;", "import Stack;", "import Queue;",
        "void printf(string fmt, int n);", "int main() {",
        "    local List<int> xs = new List<int>();",
        "    local Stack<int> s = new Stack<int>();",
        "    local Queue<int> q = new Queue<int>();",
    ]
    expected = []

    def emit(expr, value):
        code.append(f'    printf("%d,", {expr});')
        expected.append(f"{value},")

    def snapshot():
        emit("xs.GetSize()", len(xs))
        code.append('    for (int i = 0; i < xs.GetSize(); i++) printf("%d,", xs.Get(i));')
        expected.extend(f"{v}," for v in xs)

    def push(v):
        code.append(f"    s.Push({v}); q.Enqueue({v});")
        stack.append(v)
        queue.append(v)

    def pop():
        emit("s.PopOr(-99)", stack.pop() if stack else -99)
        emit("q.DequeueOr(-99)", queue.popleft() if queue else -99)

    for _ in range(size):
        value = rng.randrange(-5, 6)
        code.append(f"    xs.Add({value});")
        xs.append(value)
        push(value)
    snapshot()
    emit("xs.GetAllocSize()", 8 if size <= 8 else 16 if size <= 16 else 32)
    emit("s.PeekOr(-99)", stack[-1] if stack else -99)
    emit("q.PeekOr(-99)", queue[0] if queue else -99)
    for _ in range(18):
        value = rng.randrange(-5, 6)
        op = rng.choice(["insert", "set", "remove", "add"])
        if op == "insert":
            i = rng.randrange(len(xs) + 1)
            code.append(f"    xs.Insert({i}, {value});")
            xs.insert(i, value)
        elif op == "add" or not xs:
            code.append(f"    xs.Add({value});")
            xs.append(value)
        else:
            i = rng.randrange(len(xs))
            if op == "set":
                code.append(f"    xs.Set({i}, {value});")
                xs[i] = value
            else:
                code.append(f"    xs.RemoveAt({i});")
                xs.pop(i)
        if rng.randrange(2):
            push(value)
        else:
            pop()
    snapshot()
    code.append("    Sort(xs);")
    xs.sort()
    snapshot()
    emit("Sum(xs)", sum(xs))
    for key in range(-6, 7):
        emit(f"BinarySearch(xs, {key})", xs.index(key) if key in xs else -1)
    code.append('    while (!s.IsEmpty()) printf("%d,", s.PopOr(-99));')
    code.append('    while (!q.IsEmpty()) printf("%d,", q.DequeueOr(-99));')
    expected.extend(f"{v}," for v in reversed(stack))
    expected.extend(f"{v}," for v in queue)
    return "\n".join([*code, "    return 0;", "}", "/* >>>" + "".join(expected) + "<<< */"])


def inputs(out, seed):
    cases = {}
    for group in GROUPS:
        paths = sorted((HERE / group).glob("*.dum"))
        if not paths:
            raise ValueError(f"missing fixtures in {group}")
        for path in paths:
            cases[path.relative_to(HERE)] = path.read_text(encoding="utf-8-sig")
    for size in SIZES:
        cases[Path(f"oracle/size_{size}.dum")] = oracle(size, seed)
    for rel, body in cases.items():
        for memory in ("manual", "arc"):
            if rel.name.endswith(".arc.dum") and memory == "manual":
                continue
            arc = memory == "arc"
            dl = [IMPORTS]
            vm = []
            if arc:
                dl.append("-r")
                vm.append("-r")
            if rel.stem == "repeat_once":
                dl.append("-c")
            if rel.stem.startswith("repeat_"):
                vm.append("-t")
            src = out / "inputs" / memory / rel
            src.parent.mkdir(parents=True, exist_ok=True)
            options = f"/* @>> {' '.join(dl)} @<<\n>>@ {' '.join(vm)} <<@ */\n"
            src.write_text(("import refcnt;\n" if arc else "") + body + "\n" + options, encoding="utf-8")
            yield memory, rel, src, read_case(src)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--bin", type=Path, required=True)
    parser.add_argument("--out", type=Path, required=True, help="new output directory")
    parser.add_argument("--probe", type=Path, required=True, help="matching arc/probe.exe")
    parser.add_argument("--all-modes", action="store_true")
    parser.add_argument("--case", action="append", default=[], help="fixture stem, repeatable")
    parser.add_argument("--seed", type=int, default=704)
    parser.add_argument("--jobs", type=int, default=3)
    args = parser.parse_args()
    build, probe, out = args.bin.resolve(), args.probe.resolve(), args.out.resolve()
    tools = [build / name for name in ("dl.exe", "dumlet.exe", "dvm.exe")] + [probe]
    modules = sorted((ROOT / "stdlib").rglob("*.dum"))
    for name in ("boxing.dum", "refcnt.dum"):
        if digest(ROOT / "stdlib/core" / name) != digest(ROOT / "test/lib" / name):
            parser.error(f"outdated compatibility copy of {name}")
    modes = MODES if args.all_modes else ("0-stack", "2-linear")
    out.mkdir(parents=True, exist_ok=False)
    cases = list(inputs(out, args.seed))
    if args.case:
        missing = set(args.case) - {rel.stem for _, rel, _, _ in cases}
        if missing:
            parser.error(f"unknown cases: {sorted(missing)}")
        cases = [row for row in cases if row[1].stem in args.case]
    save(out / "manifest.json", {
        "seed": args.seed, "sizes": SIZES, "modes": modes,
        "tools": {str(p): digest(p) for p in tools},
        "modules": {str(p.relative_to(ROOT)): digest(p) for p in modules},
        "inputs": {str(p.relative_to(out)): digest(p) for _, _, p, _ in cases},
    })

    def check(task):
        mode, memory, rel, src, rejection = task
        folder = out / memory / mode / rel.with_suffix("")
        result = (check_reject(build, folder, src, mode, rejection) if rejection
                  else capture(build, folder, src, "dvm", mode))
        stage, heap = result["stage"], None
        if not rejection and stage == "passed":
            flags = result["execute"]["argv"][1:-1]
            heap, errors = audit(probe, folder, result, vm_flags=flags,
                                 require_alloc=rel.stem != "scalars")
            if errors:
                stage = ",".join(errors)
        return dict(mode=mode, memory=memory, case=rel.as_posix(), stage=stage, heap=heap)

    tasks = [(mode, *case) for mode in modes for case in cases]
    with ThreadPoolExecutor(max_workers=args.jobs) as pool:
        rows = list(pool.map(check, tasks))
    failures = [row for row in rows if row["stage"] != "passed"]
    save(out / "summary.json", dict(seed=args.seed, total=len(rows), failed=len(failures), results=rows))
    for row in failures:
        print(row["mode"], row["memory"], row["case"], row["stage"])
    print(f"{build.name}: {len(rows)-len(failures)}/{len(rows)} passed, seed {args.seed}")
    return int(bool(failures))


if __name__ == "__main__":
    raise SystemExit(main())
