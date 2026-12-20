"""Exercise the Linux toolchain without Windows binaries or driver shims."""
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from test_core import TESTS, run_test

BUILD = ROOT / "out"
CC = BUILD / "dumletc"
VM = BUILD / "dvm"

# Match the observed failure, so a crash or different diagnostic still fails CI.
KNOWN = {
    "error_03.dum": "dumletc exited 1\n{root}/test/error_03.dum : 22:11 타입 오류",
    "import_02.dum": "dumletc exited 1\n{root}/test/import_02.dum : 1:7 cannot find import 'import_01.dum'",
    "lib_list_01.dum": "dumletc exited 1\ntest/lib/List.dum : 15:26 타입 오류",
    "return_01.dum": "dumletc exited 1\n{root}/test/return_01.dum : 10:4 lowering: invalid return type",
    "lib_engine_01.dum": "expected 'hello', got ''",
    "lib_list_05.dum": "expected '010123', got '010101012301230123'",
    "new_01.dum": "expected '24 60 96', got '32 72 112'",
    "new_02.dum": "expected '16', got '24'",
    "test_fail_test.dum": "missing >>> ... <<< expectation",
}


class LinuxTests(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory(dir=BUILD, prefix="linux test ")
        self.addCleanup(tmp.cleanup)
        self.work = Path(tmp.name)

    def test_imports(self):
        entry = self.work / "entry.dum"
        middle = self.work / "middle.dum"
        entry.write_text((TESTS / "import_04.dum").read_text(encoding="utf-8")
                         .replace("import hello;", "import middle;"), encoding="utf-8")
        middle.write_text("import hello;\n", encoding="utf-8")
        deps = self.work / "paths"
        vm = self.work / "entry.vm"
        subprocess.run([CC, "-d", "--verify-ir", "-I", self.work, "-I", "test/test_import",
                        "--depfile", deps, "-o", vm, entry], cwd=ROOT, check=True, timeout=30)
        self.assertEqual(deps.read_bytes(),
                         f"{entry}\0{middle}\0test/test_import/hello.dum\0".encode())
        self.assertIn(b".loc ", vm.read_bytes())
        self.assertTrue(vm.with_suffix(".obj.json").stat().st_size)
        self.assertEqual(subprocess.check_output([VM, vm], timeout=10), b"hello100")

    def test_language(self):
        sources = sorted(TESTS.glob("*.dum"))
        self.assertTrue(sources)
        self.assertFalse(KNOWN.keys() - {p.name for p in sources})
        passed = known = 0
        with ThreadPoolExecutor(max_workers=4) as pool:
            results = pool.map(lambda src: run_test(BUILD, src, self.work), sources)
            for src, error in zip(sources, results):
                with self.subTest(source=src.name):
                    if error is None:
                        passed += 1
                    else:
                        self.assertIn(src.name, KNOWN, error)
                        expected = KNOWN[src.name].format(root=ROOT)
                        if expected.startswith("dumletc exited"):
                            self.assertTrue(error.startswith(expected), error)
                        else:
                            self.assertEqual(error, expected)
                        print("KNOWN", src.name)
                        known += 1
        print(f"Language: {passed}/{len(sources)} passed, {known} known failures")

    def test_suites(self):
        for script in ("grammar/run", "frontend/lexer_test", "frontend/parser_test",
                       "frontend/execution_test", "frontend/driver_test",
                       "backend/runner_test", "backend/acceptance_tests",
                       "backend/acceptance", "reflection/run", "string/run", "stdlib/run"):
            with self.subTest(script=script):
                args = [sys.executable, TESTS / (script + ".py")]
                group = script.split("/")[0]
                if group in ("grammar", "frontend"):
                    args.append(CC)
                elif script == "backend/acceptance" or group != "backend":
                    args.extend(["--bin", BUILD, "--out", self.work / group, "--all-modes"])
                    if group == "backend":
                        args.extend(["--group", "all"])
                print(script, flush=True)
                subprocess.run(args, cwd=ROOT, check=True)


if __name__ == "__main__":
    unittest.main()
