"""Command-line and publication invariants shared by dl and dumlet."""
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT))
from test_core import compiler, driver as driver_path, player

BIN = ROOT / "x64Debug"


class BackendOptions(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory(prefix="dumlet output ")
        self.addCleanup(folder.cleanup)
        self.folder = Path(folder.name)
        self.base = self.folder / "two.words"
        self.source = ROOT / "test/arr_01.dum"
        self.output = Path(str(self.base) + ".vm")
        self.debug = Path(str(self.base) + ".obj.json")

    def invoke(self, *args, driver=True, success=True, output=None):
        exe = driver_path(BIN) if driver else compiler(BIN)
        path = output or (self.base if driver else self.output)
        result = subprocess.run([exe, *args, self.source, "-o", path], cwd=ROOT,
                                stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=30)
        self.assertEqual(result.returncode == 0, success, (result.args, result.stdout, result.stderr))
        return result

    def test_rejections(self):
        for driver in (True, False):
            for args in [("--opt=3",), ("--opt=1", "--opt=0"), ("--regalloc=other",),
                         ("--dump-ir=",), ("--unknown",), ("-d", "--regalloc=linear"),
                         ("--backend=bad",), ("--backend=qbe-ir",), ("--backend=legacy",),
                         ("--native-allow=callback",), ("--backend=native-c", "--native-allow="),
                         ("--backend=native-c", "--native-allow=bad-name"),
                         ("--backend=native-c", "--native-allow=x", "--native-allow=x"),
                         ("--opt=2", "--disable-pass=native-index"),
                         ("--backend=wasm", "--opt=2", "--disable-pass=native-frame"),
                         ("--backend=native-c", "--opt=1", "--disable-pass=native-index"),
                         ("-d", "--opt=1"), ("-d", "-d"),
                         ("--ssa-roundtrip", "--opt=1"), ("--verify-ir", "--verify-ir")]:
                with self.subTest(driver=driver, args=args):
                    self.invoke(*args, driver=driver, success=False)
                    self.assertFalse(self.output.exists())
                    self.assertFalse(self.debug.exists())
        self.invoke(driver=False, output=self.folder / "old.ssa", success=False)

    def test_native_controls(self):
        flags = ["--backend=native-c", "--opt=2", "--disable-pass=native-index",
                 "--disable-pass=native-frame", "--native-allow=first", "--native-allow=second"]
        generated = Path(str(self.base) + ".c")
        self.invoke(*flags)
        before = generated.read_bytes()
        self.assertIn(b"dn_array_index(", before)
        self.assertNotIn(b"dn_element(", before)
        self.invoke(*flags, driver=False, output=generated)
        self.assertEqual(generated.read_bytes(), before)
        self.invoke("--backend=native-c", "--native-exe", driver=False, success=False, output=generated)
        self.assertEqual(generated.read_bytes(), before)

    def test_debug_output_failure(self):
        self.output.write_bytes(b"prior")
        self.debug.mkdir()
        self.invoke("-d", success=False)
        self.assertEqual(self.output.read_bytes(), b"prior")
        self.assertEqual(set(self.folder.iterdir()), {self.output, self.debug})

    def test_machine_passes(self):
        self.source = self.folder / "calls.dum"
        self.source.write_text("""
void printf(string fmt, int x);
int fib(int n) {
    if (n < 2) return n;
    return fib(n-1)+fib(n-2);
}
int main() {
    int s=0;
    for (int i=0; i<10; i++) s+=fib(i);
    printf("%d",s);
    return 0;
}""")
        passes = ["dvm-branch", "dvm-move", "dvm-regalloc", "dvm-call"]
        for name in passes:
            option = "--disable-pass=" + name
            for driver in (True, False):
                self.invoke(option, driver=driver, success=False)
                self.invoke("--opt=2", option, option, driver=driver, success=False)
                for target in ("wasm", "native-c", "spirv"):
                    error = self.invoke("--opt=2", option, "--backend=" + target,
                                        driver=driver, success=False)
                    self.assertIn(b"requires --backend=dvm", error.stdout + error.stderr)
        for alloc in ("linear", "stack"):
            for mask in range(1 << len(passes)):
                disabled = [p for i,p in enumerate(passes) if mask & (1 << i)]
                flags = ["--opt=2", "--regalloc=" + alloc, *("--disable-pass=" + p for p in disabled)]
                folder = self.folder / f"{alloc}-{mask}"
                self.invoke(*flags, "--verify-ir", "--dump-ir=" + str(folder))
                vm = self.output.read_bytes()
                self.invoke(*flags, driver=False)
                self.assertEqual(vm, self.output.read_bytes())
                self.assertEqual(subprocess.check_output([player(BIN), self.output], timeout=10), b"88")
                stats = (folder/"allocated.txt").read_text()
                for p in passes:
                    enabled = p not in disabled and (alloc == "linear" or p != "dvm-regalloc")
                    self.assertEqual(("pass " + p + " ") in stats, enabled, (p, flags))
                self.assertEqual("compare-branch." in (folder/"machine.txt").read_text(),
                                 "dvm-branch" not in disabled)

    def test_dumps(self):
        for mode in ("0", "1", "2"):
            folder = self.folder / ("dump " + mode)
            self.invoke("--opt=" + mode, "--verify-ir", "--dump-ir=" + str(folder))
            self.assertEqual(self.output.read_bytes(), (folder / "final.txt").read_bytes())
            for stage in ("lowered", "allocated", "machine"):
                self.assertGreater((folder / (stage + ".txt")).stat().st_size, 0)
            for stage in ("ssa", "optimized"):
                self.assertEqual((folder / (stage + ".txt")).exists(), mode != "0")
            self.assertFalse(self.debug.exists())

    def test_publish_debug(self):
        self.output.write_bytes(b"prior")
        self.debug.write_bytes(b"prior")
        legacy = Path(str(self.base) + ".ssa")
        legacy.write_bytes(b"sentinel")
        result = self.invoke("-v", "-d", "--opt=0", "--regalloc=stack")
        self.assertEqual(result.stdout.lower().count(compiler(BIN).name.encode()), 1)
        self.assertNotIn(b"qbe.exe", result.stdout.lower())
        self.assertEqual(legacy.read_bytes(), b"sentinel")
        self.assertIn(b".loc", self.output.read_bytes())
        self.assertIn("type_infos", json.loads(self.debug.read_bytes()))
        self.assertEqual(set(self.folder.iterdir()), {self.output, self.debug, legacy})

    def test_frontend_only(self):
        for flag in ("--parse-only", "--dump-ast", "--dump-tokens"):
            self.invoke("-d", flag, driver=False)
            self.assertFalse(self.output.exists())
            self.assertFalse(self.debug.exists())


if __name__ == "__main__":
    if len(sys.argv) > 1:
        BIN = Path(sys.argv.pop(1)).resolve()
    unittest.main()
