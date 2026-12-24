"""Small independent ABI, FFI, option, artifact and debugger checks."""
import argparse
import json
import re
from pathlib import Path

from compare import TESTS, capture, run, save
from test_core import compiler, driver, player

MODES = ("default", "0-stack", "0-linear", "ssa-stack", "ssa-linear",
         "1-stack", "1-linear", "2-stack", "2-linear")


def calls():
    yield "mix", """
void printf(string fmt, int n, float x);
float mix(int a, float x, int b, float y) {
    return (float)a + x + (float)b + y;
}
int main() {
    printf("%d %f", 7, mix(1, 0.5f, 2, 0.25f));
    return 0;
}
""", "7 3.750000"
    yield "calls", """
void printf(string fmt, int n);
int trace(int x) {
    printf("%d", x);
    return x + 1;
}
int both(int x, int y) { return x * 100 + y; }
int recurse(int n) {
    if (n < 2) return 1;
    return n * recurse(n - 1);
}
int main() {
    int value = both(trace(2), trace(7));
    if (false && trace(8) > 0) value = 0;
    printf("=%d", value + recurse(5));
    return 0;
}
""", "27=428"
    yield "ffi", """
void printf(string fmt, int a, float x, int b, float y, int c,
            float z, int d, float w, int e, float v);
int main() {
    printf("%d%f%d%f%d%f%d%f%d%f", 1, 1.5f, 2, 2.5f, 3,
           3.5f, 4, 4.5f, 5, 5.5f);
    return 0;
}
""", "".join(f"{x}{x}.500000" for x in range(1, 6))
    yield "recursive", """
void printf(string fmt, int value);
int recurse(int depth, int a, int b, int c, int d, int e, int last,
            float f, float g, float h, float i, float j, float k, float l, float m, float n) {
    if (depth == 0) return last + (int)n;
    int child = recurse(depth - 1, a, b, c, d, e, last + 1,
                        f, g, h, i, j, k, l, m, n + 2.0f);
    return child + last + (int)n;
}
int main() {
    printf("%d", recurse(4, 1, 2, 3, 4, 5, 6,
                         7.0f, 8.0f, 9.0f, 10.0f, 11.0f, 12.0f, 13.0f, 14.0f, 15.0f));
    return 0;
}
""", "135"
    yield "return_ops", """
void printf(string fmt, int a, int b, int c, float d, int e);
int reverse(int n) {
    if (n == 0) return 3;
    return n - reverse(n-1);
}
int twice(int n) {
    if (n == 0) return 7;
    int a = twice(n-1);
    return a + a;
}
int quotient(int n) {
    if (n == 0) return 100;
    return quotient(n-1) / 3;
}
float half(int n) {
    if (n == 0) return 9.0f;
    return half(n-1) / 2.0f;
}
int remainder(int n) {
    if (n == 0) return 29;
    return remainder(n-1) % 6;
}
int main() {
    printf("%d %d %d %f %d", reverse(3), twice(4), quotient(3), half(3), remainder(2));
    return 0;
}
""", "-1 112 3 1.125000 5"
    yield "short_circuit", """
void printf(string fmt, int x);
int trace(int n) { printf("%d", n); return n; }
int main() {
    bool a = trace(1) < 2;
    if ((a && trace(2) == 2) || trace(3) > 0) printf("%d",4);
    if ((!a || trace(5) < 1) && trace(6) > 0) printf("%d",7);
    if (a) printf("%d",8);
    return 0;
}
""", "12458"
    for ni, nf in [(5, 0), (6, 0), (7, 0), (0, 7), (0, 8), (0, 9), (6, 8), (7, 9)]:
        types = ["int"] * ni + ["float"] * nf
        params = ", ".join(f"{t} x{i}" for i, t in enumerate(types))
        args = ", ".join(str(i+1) + (".0f" if t == "float" else "") for i, t in enumerate(types))
        # Distinct weights expose swapped arguments even if their sum is correct.
        expr = " + ".join(("(int)" if t == "float" else "") + f"x{i} * {i+2}"
                          for i, t in enumerate(types))
        expected = sum((i+1) * (i+2) for i in range(len(types)))
        yield f"args{ni}_{nf}", f"""
void printf(string fmt, int x);
int mix({params}) {{ return {expr}; }}
int main() {{
    int left = 719;
    int value = mix({args});
    int right = 997;
    printf("%d", left + right + value + mix({args}));
    return 0;
}}
""", str(719 + 997 + 2 * expected)


def fixtures(folder):
    folder.mkdir(parents=True)
    for name, source, expected in calls():
        (folder / f"{name}.dum").write_text(source + f"\n/* >>>{expected}<<< */", encoding="utf-8")
    return sorted(folder.glob("*.dum"))


def check(condition, message):
    if not condition:
        raise AssertionError(message)


def debug(build, folder, backend="dvm"):
    folder.mkdir(parents=True)
    options = [] if backend == "legacy" else [f"--backend={backend}"]
    source = (TESTS / "interface_03.dum").read_text(encoding="utf-8").splitlines()
    inside_method = next(i for i, s in enumerate(source, 1) if 'printf("hello%d", c)' in s)
    after_method = next(i for i, s in enumerate(source, 1) if "dd.world();" in s)
    indirect = (f"b interface_03.dum {inside_method}\nb interface_03.dum {after_method}\n"
                "r\nc\nc\nexit\n").encode()
    for name, options_extra, commands, expected in [
        ("arr_01", [], b"b arr_01.dum 10\nr\nc\nexit\n", "100"),
        ("debug_01", ["-I", "test/test_import"],
         b"b debug_01.dum 7\nb debug_01.dum 25\nr\np\nc\np\nc\nexit\n", "hello 15"),
        ("interface_03", [], indirect, "hi99hi1hello99hello1world99"),
    ]:
        base = folder / name
        proc = run(folder, name, [driver(build), *options, "-d", *options_extra,
                                   TESTS / f"{name}.dum", "-o", base])
        save(folder / f"{name}.compile.json", proc)
        check(proc["exitCode"] == 0, f"{name}: compile failed")
        vm = base.with_suffix(".vm")
        plain = run(folder, f"{name}.run", [player(build), vm])
        session = run(folder, f"{name}.ddb", [build / ("ddb" if driver(build).name == "dl" else "ddb.exe"), vm], stdin=commands)
        save(folder / f"{name}.json", dict(execute=plain, debug=session))
        check(plain["exitCode"] == 0 and plain["stdout"] == expected, name)
        log = session["stdout"]
        check(session["exitCode"] == 0, log)
        if name == "arr_01":
            _, hit, after = log.partition("arr_01.dum line : 10")
            check(hit and "100" in after, log)
        elif name == "interface_03":
            before, hit, rest = log.partition(f"interface_03.dum line : {inside_method}")
            inside, resumed, caller = rest.partition(f"interface_03.dum line : {after_method}")
            check(hit and resumed and "hi99hi1" in before and "hello99hello1" in inside
                  and "world99" in caller, log)
            check("call stack : main.i" in inside and "hello1" in inside.split("hello99")[0]
                  and caller.count("call stack : ") == 1 and "call stack : main.i" in caller, log)
        else:
            info = json.loads(base.with_suffix(".obj.json").read_bytes())["debug_infos"]
            check("hello.dum" in info and "debug_01.dum" in info, list(info))
            _, hit, after = log.partition("debug_01.dum line : 7")
            inside, resumed, caller = after.partition("debug_01.dum line : 25")
            check(hit and resumed and "call stack : main.i" in inside
                  and "call stack : mul.iii" in inside and "call stack : mul.iii" not in caller, log)
            for section, var, value in [(inside, "a", 2), (inside, "b", 50), (caller, "a", 100)]:
                check(re.search(rf"\b{var} offset : \d+ value : {value}\b", section), log)
            check(expected in caller, log)


def options(build, folder):
    folder.mkdir(parents=True)
    base = folder / "out"
    source = TESTS / "arr_01.dum"
    vm = base.with_suffix(".vm")
    old = base.with_suffix(".ssa")
    old.write_bytes(b"untouched")
    ok = run(folder, "verbose", [driver(build), "-v", source, "-o", base])
    log = ok["stdout"] + ok["stderr"]
    check(ok["exitCode"] == 0 and log.count(compiler(build).name) == 1 and "qbe.exe" not in log, log)
    check(vm.stat().st_size and old.read_bytes() == b"untouched", "output collision")
    previous = vm.read_bytes()
    for name in [driver(build).name, compiler(build).name]:
        out = base if name == driver(build).name else vm
        for n, args in enumerate([["--opt=3"], ["--regalloc=unknown"], ["-d", "--opt=2"],
                                  ["-d", "--regalloc=linear"], ["--opt=0", "--opt=1"],
                                  ["--backend=missing"], ["--unrecognized"],
                                  ["--disable-pass=inline"], ["--opt=2", "--disable-pass=bad"],
                                  ["--opt=2", "--unroll-factor=3"],
                                  ["--opt=2", "--disable-pass=inline", "--disable-pass=inline"]]):
            result = run(folder, f"{name}-{n}", [build / name, *args, source, "-o", out])
            check(result["exitCode"] in range(1, 256) and (result["stdout"] or result["stderr"])
                  and vm.read_bytes() == previous, str(result))
    result = run(folder, "obsolete", [compiler(build), source, "-o", old])
    check(result["exitCode"] in range(1, 256) and old.read_bytes() == b"untouched", str(result))
    for t, value, fmt in [("int", "1", "%d"), ("float", "1.0f", "%f")]:
        params = ", ".join(f"{t} x{i}" for i in range(6))
        args = ", ".join([value] * 6)
        bad = folder / f"bad-{t}.dum"
        bad.write_text(f'void printf(string fmt, {params});\n'
                       f'int main() {{ printf("{fmt * 6}", {args}); return 0; }}')
        proc = run(folder, t, [driver(build), bad, "-o", base])
        check(proc["exitCode"] in range(1, 256) and "printf" in proc["stderr"] + proc["stdout"]
              and vm.read_bytes() == previous, str(proc))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--bin", required=True, type=Path)
    parser.add_argument("--out", required=True, type=Path)
    args = parser.parse_args()
    build, out = args.bin.resolve(), args.out.resolve()
    debug(build, out / "debug")
    options(build, out / "options")
    for source in fixtures(out / "fixtures"):
        for mode in MODES:
            result = capture(build, out / mode / source.name, source, "dvm", mode)
            print(source.name, mode, result["stage"], repr(result["stdout"]))
            check(result["stage"] == "passed", str(result))


if __name__ == "__main__":
    main()
