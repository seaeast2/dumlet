"""Seeded programs with an independent integer oracle and a metamorphic pair."""
import argparse
import random
from pathlib import Path

from compare import capture, save


def program(seed, size):
    rng = random.Random(seed)
    return [(rng.randrange(1, 8), rng.randrange(1, 13), rng.randrange(1, 5),
             rng.randrange(1, 7), rng.randrange(2, 14)) for _ in range(size)]


def render(rows, transformed=False):
    # Each assignment reduces modulo 997. Intermediate values are nonnegative
    # and stay below 2^31, including the temporary introduced by the paired run.
    value = 17
    local = "counter" if transformed else "x"
    lines = ["void printf(string fmt, int n);",
             "int step(int x, int k) { int z = x * 3 + k; return z % 997; }",
             "int main() {", f"    int {local} = 17;"]
    for n, (count, delta, scale, bit, divisor) in enumerate(rows):
        for i in range(count):
            if value % divisor == 0:
                value = (3 * (value + i) + delta) % 997
            else:
                value = ((value * scale) ^ (i << bit)) % 997
        arg = f"{local} + i{n}"
        lines.append(f"    for (int i{n} = 0; i{n} < {count}; i{n}++) {{")
        if transformed:
            lines.append(f"        int temp{n} = {arg} + 0;")
            arg = f"temp{n}"
        lines += [f"        if ({local} % {divisor} == 0) {{",
                  f"            {local} = step({arg}, {delta});",
                  "        } else {",
                  f"            int shifted{n} = i{n} << {bit};",
                  f"            int value{n} = {local} * {scale} ^ shifted{n};",
                  f"            {local} = value{n} % 997;",
                  "        }", "    }"]
    lines += [f'    printf("%d", {local});', "    return 0;", "}", f"/* >>>{value}<<< */"]
    return "\n".join(lines) + "\n"


def minimize(rows, reproduces):
    """Delete blocks then simplify expressions, preserving the same failure."""
    for pos in reversed(range(len(rows))):
        reduced = rows[:pos] + rows[pos + 1:]
        if reproduces(reduced):
            rows = reduced
    for pos, row in enumerate(rows):
        for field, small in enumerate((1, 0, 1, 0, 1)):
            if row[field] == small:
                continue
            reduced = rows.copy()
            reduced[pos] = row[:field] + (small,) + row[field + 1:]
            if reproduces(reduced):
                rows, row = reduced, reduced[pos]
    return rows


def shrink(build, folder, source, mode, result, rows, transformed):
    # Do not trade a runtime mismatch for a compile error, crash or timeout.
    if result["stage"] not in ("output", "execute"):
        return
    folder.mkdir(parents=True)
    attempt = 0

    def reproduce(candidate):
        nonlocal attempt
        attempt += 1
        case = folder / str(attempt)
        case.mkdir()
        path = case / source.name
        path.write_text(render(candidate, transformed), encoding="utf-8")
        current = capture(build, case / "run", path, "dvm", mode, dump=True)
        return (current["stage"], current["exitCode"]) == (result["stage"], result["exitCode"])

    if reproduce(rows):
        rows = minimize(rows, reproduce)
        (folder / source.name).write_text(render(rows, transformed), encoding="utf-8")
        reproduce(rows)
        save(folder / "reduction.json", dict(rows=rows, attempt=attempt, mode=mode))


def fixtures(out, seed, count, size):
    if min(count, size) < 1:
        raise ValueError("count and size must be positive")
    out.mkdir(parents=True)
    originals = {}
    for n in range(seed, seed + count):
        rows = program(n, size)
        for pair in (False, True):
            source = out / f"seed{n}_{int(pair)}.dum"
            source.write_text(render(rows, pair), encoding="utf-8")
            originals[source] = (rows, pair)
    return originals


def expansion_program():
    """Combine call-side effects and constant-trip loops with a Python oracle."""
    helpers = ["""
void printf(string fmt, int n);
int twice(int x) { return x + x; }
int ignore(int x) { return 4; }
int trace(int x) { printf("T%d", x); return x; }
int even(int x) { if (x == 0) return 1; return odd(x-1); }
int odd(int x) { if (x == 0) return 0; return even(x-1); }
int maytrap(int x) { return 42 / x; }
int early(int n) {
    for (int i=0; i<7; i++) {
        if (i == n) break;
        if (i == 3) continue;
        if (i == 6) return 10;
    }
    return 9;
}
int swapValues(int x, int y) {
    for (int i=0; i<7; i++) { int tmp=x; x=y; y=tmp; }
    return x*10+y;
}
int overflow(int n) {
    for (int i=2147483646; i<=2147483647; i++) n+=i;
    return n;
}
int nearLimit(int n) {
    for (int i=2147483645; i<2147483647; i++) n+=3;
    return n;
}
"""]
    statements = ["""
    int n=3;
    printf("%d", twice(n++));
    printf(" %d", n);
    printf(" %d", ignore(trace(n++)));
    printf(" %d", n);
    printf(" %d", twice(21));
    printf(" %d", even(n));
    printf(" %d", maytrap(7));
    printf(" %d", early(n));
    printf(" %d", swapValues(3,7));
    printf(" %d", nearLimit(n));
"""]
    expected = "6 4T4 4 5 42 0 6 9 73 11"
    for count in (0, 1, 2, 3, 7, 8, 9, 11):
        for down in (False, True):
            name = ("down" if down else "up") + str(count)
            values = range(count, 0, -1) if down else range(count)
            control = f"int i={count}; i>0; i--" if down else f"int i=0; i<{count}; i++"
            helpers.append(f"int {name}(int x) {{ for ({control}) x+=i; return x; }}")
            statements.append(f'    printf(" %d", {name}(n));')
            expected += f" {5+sum(values)}"
    code = [*helpers, "int main() {", *statements, "    return 0;", "}"]
    return "\n".join(code) + "\n", expected


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--seed", type=int, default=704)
    parser.add_argument("--count", type=int, default=4)
    parser.add_argument("--size", type=int, default=8)
    parser.add_argument("--bin", type=Path, help="also run and shrink a failing program")
    parser.add_argument("--mode", default="2-linear")
    args = parser.parse_args()
    folder = args.out.resolve()
    cases = fixtures(folder, args.seed, args.count, args.size)
    if args.bin:
        for source, state in cases.items():
            build = args.bin.resolve()
            result = capture(build, folder / source.stem, source, "dvm", args.mode, dump=True)
            if result["stage"] != "passed":
                shrink(build, folder / "reduced", source, args.mode, result, *state)
                print(source, result)
                return 1
    print(len(cases), "programs", "verified" if args.bin else "generated")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
