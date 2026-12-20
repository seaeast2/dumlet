"""Distinguish parser restrictions from ARC behavior with the same source in both modes."""
import argparse
from pathlib import Path
import sys

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parent))
from compare import ROOT, run, save
from test_core import compiler as build_compiler, player

# The marker is removed before compilation and identifies the exact token at
# which the current compiler should stop. The values describe successful runs.
GROUP = "Expected ')' after grouped expression."
CONDITION = "expected ')' after condition"
UPDATE = "expected ')' after for clauses"
CASES = [
    ("if_body", "if (true) { x = new Box(1); n = x.id; }", "1", 1, None),
    ("for_declaration", "for (int i = 0; i < 3; i++) n += 1;", "3", 0, None),
    ("for_body", "for (int i = 0; i < 3; i++) { x = new Box(i); n += x.id; }", "3", 3, None),
    ("if_boolean", "if (flag @= true) n++;", "1", 0, CONDITION),
    ("if_object", "if ((x @= new Box(7)) != null) n = x.id;", "7", 1, GROUP),
    ("if_null", "x = new Box(1); if ((x @= null) == null) n++;", "1", 1, GROUP),
    ("if_compound", "if ((n @+= 2) > 0) n++;", "3", 0, GROUP),
    ("while_assignment", "while ((x @= next(n)) != null) n++;", "3", 3, GROUP),
    ("do_assignment", "do { n++; } while (flag @= n < 3);", "3", 0, CONDITION),
    ("for_init", "for (n @= 1; n < 3; n++) {}", "3", 0, "expected ';' after for initializer"),
    ("for_condition", "for (; (x @= next(n)) != null; n++) {}", "3", 3, GROUP),
    ("for_step", "for (; n < 3; n @= n + 1) {}", "3", 0, UPDATE),
    ("for_compound_step", "for (; n < 3; n @+= 1) {}", "3", 0, UPDATE),
    ("for_object_step", "for (; n < 3; x @= new Box(n)) n++;", "3", 3, UPDATE),
    ("for_multi", "for (n @= 0, flag = true; n < 3; n += 1, flag = false) {}", "3", 0,
     "expected ';' after for initializer"),
    ("short_and", "if (false && (x @= new Box(4)) != null) n++;", "0", 0, GROUP),
    ("short_or", "if (true || (x @= new Box(4)) != null) n++;", "1", 0, GROUP),
    ("non_bool", "if (x @= new Box(9)) n++;", None, 0, CONDITION),
]

PROGRAM = """import refcnt;
void printf(string format, int n);
int destroyed;
class Box {
    int id;
    Box(int v) { id = v; }
    ~Box() { destroyed++; }
}
Box next(int i) {
    if (i < 3) return new Box(i);
    return null;
}
int exercise() {
    int n = 0;
    bool flag = false;
    Box x = null;
    BODY
    return n;
}
int main() {
    printf("V%d", exercise());
    CLEAR
    printf("D%d", destroyed);
    return 0;
}
"""


def check(build, out, case, arc, candidate):
    name, body, value, destroyed, diagnostic = case
    folder = out / build.name / ("on" if arc else "off") / name
    folder.mkdir(parents=True)
    # clearmem() also works without ARC, but would not describe automatic cleanup.
    marked = PROGRAM.replace("BODY", body).replace("CLEAR", "clearmem();" if arc else "")
    source = folder / (name + ".dum")
    source.write_text(marked.replace("@", ""), encoding="utf-8")
    compiler = candidate or build_compiler(build)
    options = ["-I", ROOT / "test/lib", *(["-r"] if arc else []), source]
    vm = folder / "out.vm"
    parsed = run(folder, "parse", [compiler, "--parse-only", *options])
    compiled = run(folder, "compile", [compiler, "--verify-ir", *options, "-o", vm])
    record = dict(case=name, arc=arc, parse=parsed, compile=compiled)
    save(folder / "result.json", record)
    if diagnostic and not candidate:
        prefix = marked.split("@")[0]
        location = f"{prefix.count(chr(10)) + 1}:{len(prefix.splitlines()[-1])}"
        for proc in (parsed, compiled):
            message = proc["stderr"] + proc["stdout"]
            if (proc["error"] or proc["exitCode"] not in range(1, 256)
                    or f"{source.name} : {location} syntax error: {diagnostic}" not in message or vm.exists()):
                raise AssertionError((folder, diagnostic, location, proc))
        return "parser-rejection"
    if parsed["error"] or parsed["exitCode"]:
        raise AssertionError((folder, parsed))
    if value is None:
        if (compiled["error"] or compiled["exitCode"] not in range(1, 256)
                or "bool" not in compiled["stderr"] + compiled["stdout"] or vm.exists()):
            raise AssertionError((folder, compiled))
        return "type-rejection"
    if compiled["error"] or compiled["exitCode"] or not vm.is_file():
        raise AssertionError((folder, compiled))
    result = run(folder, "execute", [player(build), *(["-r"] if arc else []), vm])
    expected = f"V{value}D{destroyed if arc else 0}"
    save(folder / "result.json", dict(record, execute=result, expected=expected))
    if result["error"] or result["exitCode"] or result["stdout"] != expected:
        raise AssertionError((folder, expected, result))
    return "executed"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--bin", type=Path, nargs="+", required=True)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--candidate", type=Path, help="test a compiler with assignment expressions enabled")
    args = parser.parse_args()
    out = args.out.resolve()
    out.mkdir(parents=True)
    failures = []
    for b in args.bin:
        for arc in (False, True):
            results = {}
            for case in CASES:
                try:
                    results[case[0]] = check(b.resolve(), out, case, arc,
                                             args.candidate.resolve() if args.candidate else None)
                except (AssertionError, OSError, ValueError) as exc:
                    failures.append((b.name, arc, case[0]))
                    results[case[0]] = "failed"
                    print(str(exc)[:800], flush=True)
            save(out / b.name / ("on" if arc else "off") / "summary.json", results)
            print(b.name, "ARC", arc, {s: list(results.values()).count(s) for s in sorted(set(results.values()))},
                  flush=True)
    if failures:
        raise SystemExit(f"Failed conditions: {failures}")


if __name__ == "__main__":
    main()
