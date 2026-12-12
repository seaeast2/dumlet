"""Integration checks for dl, dumlet, dvm and ddb on a Windows build."""
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[2]
BUILD = ROOT / "x64Debug"


def tool(name, *args, stdin=None, success=True):
    result = subprocess.run([BUILD / f"{name}.exe", *args], cwd=ROOT, input=stdin,
                            capture_output=True, timeout=30)
    if (result.returncode == 0) != success:
        raise AssertionError((name, result.returncode, result.stdout, result.stderr))
    return result.stdout + result.stderr


class DriverTests(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory(prefix="dumlet test ")
        self.addCleanup(directory.cleanup)
        self.folder = Path(directory.name)
        self.output = self.folder / "sample output"
        self.vm = self.output.with_suffix(".vm")

    def test_breakpoint(self):
        dump = self.folder / "IR dump"
        tool("dl", "-d", f"--dump-ir={dump}", "test/arr_01.dum", "-o", self.output)
        debug = json.loads(self.output.with_suffix(".obj.json").read_bytes())
        self.assertIn("main.i", debug["debug_infos"]["arr_01.dum"])
        column = (ROOT / "test/arr_01.dum").read_text(encoding="utf-8").splitlines()[9].index("=")
        self.assertIn(f"arr_01.dum:10:{column}", (dump / "lowered.txt").read_text())
        self.assertIn('.file 1 "arr_01.dum"', self.vm.read_text())
        self.assertIn(f".loc 1 10 {column}", self.vm.read_text())
        self.assertEqual(tool("dvm", self.vm), b"100")
        session = tool("ddb", self.vm, stdin=b"b arr_01.dum 10\nr\nc\nexit\n")
        self.assertIn(b"arr_01.dum line : 10", session)
        self.assertIn(b"100", session.split(b"arr_01.dum line : 10", 1)[1])

    def test_multiple_inputs_and_arc(self):
        fn = self.folder / "helper.dum"
        fn.write_text("int answer() { return 42; }")
        entry = self.folder / "entry.dum"
        entry.write_text('import refcnt; void printf(string s, int v); int main() { printf("%d", answer()); return 0; }')
        log = tool("dl", "-v", "-r", "-I", "test/lib", fn, entry, "-o", self.output)
        self.assertIn(b" -r ", log)
        self.assertEqual(tool("dvm", "-r", self.vm), b"42")

    def test_init_once(self):
        output = tool("dl", "-v", "-c", "test/global_var_03.dum", "-o", self.output)
        self.assertIn(b"-init_once", output)
        self.assertEqual(tool("dvm", "-t", self.vm), b"hello99")

    def test_driver_failure(self):
        invalid = self.folder / "invalid.dum"
        invalid.write_text("int main() { return 1 + ; }")
        self.vm.write_bytes(b"stale VM")
        self.output.with_suffix(".ssa").write_bytes(b"stale SSA")
        log = tool("dl", "-v", invalid, "-o", self.output, success=False)
        self.assertIn(b"syntax error", log)
        self.assertNotIn(b"qbe.exe", log)
        self.assertEqual(self.vm.read_bytes(), b"stale VM")
        self.assertEqual(self.output.with_suffix(".ssa").read_bytes(), b"stale SSA")
        tool("dl", "test/arr_01.dum", self.folder / "missing.dum", "-o", self.output, success=False)
        tool("dl", "test/arr_01.dum", "-I", success=False)

    def test_semantic_failure(self):
        log = tool("dl", "-v", "test/error_03.dum", "-o", self.output, success=False)
        self.assertIn(b"error_03.dum : 22:11", log)
        self.assertNotIn(b"qbe.exe", log)
        self.assertFalse(self.output.with_suffix(".ssa").exists())
        self.assertFalse(self.vm.exists())

    def test_invalid_return(self):
        # This fixture returns a void expression from a float function.
        # The backend may have written earlier functions before it detects that.
        log = tool("dl", "test/return_01.dum", "-o", self.output, success=False)
        self.assertRegex(log, rb"return_01.dum\s*:\s*10:")
        self.assertFalse(self.vm.exists())

    def test_failed_output(self):
        # A directory cannot be replaced by a VM or by the debug sidecar.
        self.vm.mkdir()
        log = tool("dl", "-v", "test/arr_01.dum", "-o", self.output, success=False)
        self.assertIn(b"dumlet.exe", log)
        self.assertTrue(self.vm.is_dir())
        self.vm.rmdir()
        self.vm.write_bytes(b"previous")
        obj = self.output.with_suffix(".obj.json")
        obj.mkdir()
        tool("dl", "-d", "test/arr_01.dum", "-o", self.output, success=False)
        self.assertEqual(self.vm.read_bytes(), b"previous")
        self.assertEqual(set(self.folder.iterdir()), {self.vm, obj})


if __name__ == "__main__":
    if len(sys.argv) > 1 and not sys.argv[1].startswith("-"):
        BUILD = Path(sys.argv.pop(1)).resolve().parent
    unittest.main()
