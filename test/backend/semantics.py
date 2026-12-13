"""Observable evaluation order and SSA/loop stress with independent expectations."""
import argparse
from pathlib import Path

from compare import capture
from integration import MODES
from ownership_cases import check_ownership

SOURCE = """
void printf(string fmt, int n);
int trace(int n) {
    printf("T%d", n);
    return n;
}
int pair(int a, int b) {return 10*a+b;}
int loop(int count, int a, int b) {
    int x=1, y=2, z=3;
    int total=0;
    for (int i=0; i<count; i++) {
        if (i==1) continue;
        int old=x;
        x=y; y=z; z=old;
        for (int j=0; j<3; j++) {
            if (j==2) break;
            int k=a+b;
            total += k * x;
        }
        if (i==4) break;
    }
    return 1000*total + 100*x + 10*y + z;
}
int guarded(int n) {
    int result=0;
    for(int i=0; i<n; i++) result += 100/n;
    return result;
}
int main() {
    int i=3;
    int b=i++;
    printf("%d", b*10+i);
    i=3;
    printf(" %d", pair(i, i++));
    int[] a={5,9};
    i=0;
    a[i++] += trace(7);
    printf(" %d", i*1000 + a[0]*10 + a[1]);
    if (false && trace(8)>0) trace(9);
    if (true || trace(10)>0) printf(" %d", 11);
    printf(" %d", false ? trace(12) : trace(13));
    printf(" %d", loop(0,3,4));
    printf(" %d", loop(1,3,4));
    printf(" %d", loop(8,3,4));
    printf(" %d", guarded(0));
    printf(" %d", guarded(1));
    return 0;
}
"""


def loop(count):
    x, y, z = 1, 2, 3
    total = 0
    for i in range(count):
        if i == 1:
            continue
        x, y, z = y, z, x
        total += 2 * (3 + 4) * x
        if i == 4:
            break
    return 1000 * total + 100 * x + 10 * y + z


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--bin", required=True, type=Path, nargs="+")
    parser.add_argument("--out", required=True, type=Path)
    args = parser.parse_args()
    out = args.out.resolve()
    out.mkdir(parents=True)
    source = out / "semantics.dum"
    expected = f"34 43T7 1129 11T13 13 {loop(0)} {loop(1)} {loop(8)} 0 100"
    source.write_text(SOURCE +
                      f"\n/* >>>{expected}<<< */\n", encoding="utf-8")
    for binary in args.bin:
        for mode in MODES:
            folder = out / binary.name / mode
            for name in ("lowering_control", "switch_loop", "lifetime"):
                control = Path(__file__).with_name(name + ".dum").resolve()
                check = capture(binary.resolve(), out / binary.name / (name + "-" + mode),
                                control, "dvm", mode, dump=True)
                if check["stage"] != "passed":
                    raise AssertionError((control, binary, mode, check))
            result = capture(binary.resolve(), folder, source, "dvm", mode, dump=True)
            if result["stage"] != "passed" or result["stdout"] != expected:
                raise AssertionError((folder, result["stage"], result["stdout"],
                                      result["stderr"], expected))
            print(binary.name, mode, result["stdout"], flush=True)
        check_ownership(binary.resolve(), out / binary.name / "ownership")


if __name__ == "__main__":
    main()
