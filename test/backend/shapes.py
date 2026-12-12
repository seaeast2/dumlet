"""Check array stride preservation and null interface casts on each DVM path."""
import argparse
from pathlib import Path

from compare import capture
from integration import MODES


PROGRAMS = {
    "dynamic_inner": ("""
void printf(string fmt, int value);
int main() {
    int n = 3;
    int[][] a = new int[2][n];
    a[0][0] = 42;
    a[1][0] = 5;
    printf("%d", a[0][0]);
    return 0;
}
""", "42"),
    "alias": ("""
void printf(string fmt, int value);
int main() {
    int n = 3;
    int[][] a = new int[2][n++];
    int[][] copy = a;
    a[1][0] = 17;
    a[0][2] = 40;
    if (n == 4) a = new int[2][2];
    a[1][0] = 2;
    printf("%d", copy[1][0] + a[1][0]);
    printf(" %d", n);
    return 0;
}
""", "19 4"),
    "volume": ("""
void printf(string fmt, int value);
int main() {
    int n = 4;
    int[][][] a = new int[2][3][n];
    n = 1;
    a[1][2][3] = 70;
    a[0][2][3] = 10;
    a[1][0][3] = 5;
    printf("%d", a[1][2][3]);
    return 0;
}
""", "70"),
    "nullable": ("""
void printf(string fmt, int value);
interface I { int get(); }
interface J { int other(); }
class C implements I, J {
    int get() { return 7; }
    int other() { return 8; }
}
int main() {
    C c = null;
    I i = c;
    J j = c;
    if (i == null && j == null) printf("%d", 1);
    else printf("%d", 0);
    c = new C();
    i = c;
    j = c;
    printf(" %d", i.get() + j.other());
    return 0;
}
""", "1 15"),
    "escape": ("""
int[][] make(int n) {
    int[][] a = new int[2][n];
    return a;
}
int main() { return 0; }
""", None),
}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--bin", required=True, nargs="+", type=Path)
    parser.add_argument("--out", required=True, type=Path)
    args = parser.parse_args()
    out = args.out.resolve()
    inputs = out / "sources"
    inputs.mkdir(parents=True)
    for case, (source, expected) in PROGRAMS.items():
        path = inputs / f"{case}.dum"
        path.write_text(source + f"/* >>>{expected or ''}<<< */\n", encoding="utf-8")
    for build in args.bin:
        results = 0
        for case, (_, expected) in PROGRAMS.items():
            for mode in MODES:
                folder = out / build.name / mode / case
                result = capture(build.resolve(), folder, inputs / f"{case}.dum", "dvm", mode)
                valid = result["stage"] == "passed"
                if expected is None:
                    valid = (result["stage"] == "compile" and
                             "multidimensional array" in result["stderr"] + result["stdout"] and
                             result["execute"] == "not-run")
                if not valid:
                    raise AssertionError(f"{folder}: {result}")
                results += 1
        print(f"{build.name} passed {results} shape checks")


if __name__ == "__main__":
    main()
