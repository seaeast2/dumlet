"""Stack allocation and checked interface dispatch for run.py --suite object."""
from pathlib import Path
import re

HERE = Path(__file__).resolve().parent
PAIR = """import refcnt;
void printf(string fmt, int n);
class Pair { int left; int right; }
int pair(int n) {
    Pair p = new Pair();
    p.left = n + p.right;
    p.right = n * 3;
    return p.left + p.right;
}
int main() {
    int total = pair(2) + pair(4);
    printf("%d", total);
    return total;
}
"""
METER = """void printf(string fmt, int n);
int drops;
interface Counter { int read(); }
class Meter implements Counter {
    int read() { return 42; }
    ~Meter() { drops++; }
}
int main() {
    Counter r = new Meter();
    int result = r.read();
    delete r;
    printf("%d", drops);
    return result;
}
"""


def object_suite(runner):
    def compare(name, source, flags, expected, output, allocations):
        folder = runner.work / ("object-" + name)
        folder.mkdir()
        flags = ["--opt=2", *flags]
        generated = runner.emit(folder, source, flags)
        vm = folder / "reference.vm"
        runner.run(runner.compiler, "--backend=dvm", *flags, "--verify-ir", "-o", vm, folder / "input.dum")
        reference = runner.run(runner.vm, *(["-r"] if "-r" in flags else []), vm)
        if reference.stdout != output.encode():
            raise AssertionError((name, reference.stdout))
        exe = runner.build_exe(generated, HERE / "host.c", 2)
        stats = runner.answer(exe, expected, output)
        if stats["alloc"] != allocations or stats["free"] != allocations or stats["live"]:
            raise AssertionError((name, stats))
        return generated

    for promoted in (False, True):
        flags = ["-r", "-I", "test/lib"]
        if not promoted:
            flags.append("--disable-pass=stack-objects")
        generated = compare("stack" if promoted else "heap", PAIR, flags, 24, "24", 0 if promoted else 2)
        ir = (generated.parent / "ir/native-input.txt").read_text(encoding="utf-8")
        if ir.count("frameObject=8") != int(promoted):
            raise AssertionError((generated, ir))

    generated = compare("interface", METER, [], 42, "1", 1)
    # Corrupt copies of the emitted module only. Use the signature-incompatible
    # destructor thunk as an existing ID. The guest's first call must fail at
    # the read site before any output, and the host checks the terminal state.
    layout = (generated.parent / "ir/native-layout.txt").read_text(encoding="utf-8")

    def target(symbol):
        match = re.search(r"^frame " + re.escape(symbol) + r" id=(\d+) ", layout, re.M)
        if not match:
            raise AssertionError((symbol, layout))
        return str(int(match[1]) + 1) + "u"

    text = generated.read_text(encoding="utf-8")
    method = target("Meter.read.i.thunk")
    destructor = target("Meter.Counter.dtor.v.thunk")
    slot = r"(uint32_t id = dn_load\(&c->mem,)v\d+"
    word = r"(dn_init_word\(&c->mem,c->data\[\d+\]\+\d+,)" + method
    for name, pattern, value, code, message in (
        ("slot", slot, "UINT32_MAX", 6, "invalid address"),
        ("id", word, "UINT32_MAX", 8, "invalid indirect call target or signature"),
        ("signature", word, destructor, 8, "invalid indirect call target or signature"),
    ):
        folder = runner.work / ("object-bad-" + name)
        folder.mkdir()
        changed, count = re.subn(pattern, lambda m: m[1] + value, text, count=1)
        if count != 1:
            raise AssertionError((name, pattern))
        src = folder / "program.c"
        src.write_text(changed, encoding="utf-8")
        exe = runner.build_exe(src, HERE / "host.c", 2)
        result = runner.run(exe, "once", status=1)
        err = result.stderr.decode(errors="replace").replace("\r\n", "\n")
        if result.stdout or not re.search(r"input\.dum:10:\d+: " + message + f"\nDN_ERROR {code}\n$", err):
            raise AssertionError((name, err, result.stdout))
    return 6
