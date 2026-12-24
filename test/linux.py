"""Exercise the Linux toolchain without Windows binaries or driver shims."""
from concurrent.futures import ThreadPoolExecutor
import json
import os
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
PROBE = BUILD / "arc-probe"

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
        self.assertGreaterEqual(len(sources), 159)
        passed = 0
        with ThreadPoolExecutor(max_workers=4) as pool:
            results = pool.map(lambda src: run_test(BUILD, src, self.work), sources)
            for src, error in zip(sources, results):
                with self.subTest(source=src.name):
                    self.assertIsNone(error, error)
                    passed += 1
        print(f"Language: {passed}/{len(sources)} passed")

        # Verify actual guest frees even if a fixture still prints the right text.
        for name in ("new_01", "new_02", "lib_list_01", "lib_list_02"):
            with self.subTest(heap=name):
                vm = self.work / (name + ".dum.vm")
                proc = subprocess.run([PROBE, vm], capture_output=True, check=True, timeout=30)
                reports = [json.loads(line[len(b"ARC_HEAP "):])
                           for line in proc.stderr.splitlines() if line.startswith(b"ARC_HEAP ")]
                self.assertEqual(len(reports), 1)
                stats = reports[0]
                self.assertGreater(stats["alloc"], 0)
                self.assertEqual(stats["alloc"], stats["free"])
                self.assertEqual((stats["live"], stats["invalid"]), (0, 0))

    def test_driver_on_path(self):
        # Resolve the compiler beside dl even when launched through a symlink.
        (self.work / "dl").symlink_to(BUILD / "dl")
        source = self.work / ".source dir"
        source.mkdir()
        (source / "helper.dum").write_text("int answer() { return 42; }")
        (source / "main.dum").write_text(
            'import helper; void printf(string s, int a); '
            'int main() { printf("%d", answer()); return 0; }')
        base = 'result $HOME; "quoted"'
        subprocess.run(["dl", "-d", "--depfile", "source list", ".source dir/main.dum", "-o", base],
                       env=dict(os.environ, PATH=str(self.work)), cwd=self.work, check=True, timeout=30)
        self.assertEqual((self.work / "source list").read_bytes(),
                         f"{source}/main.dum\0{source}/helper.dum\0".encode())
        self.assertTrue((self.work / (base + ".obj.json")).is_file())
        self.assertEqual(subprocess.check_output([VM, self.work / (base + ".vm")], timeout=10), b"42")

    def test_arc(self):
        result = subprocess.run([PROBE, "--self-test"], check=True, capture_output=True, timeout=30)
        self.assertEqual(result.stdout.strip(), b"ARC_VM_OK")
        for script, flags in (("conditions", []), ("run", ["--probe", "--all-modes"])):
            subprocess.run([sys.executable, TESTS / "backend/arc" / (script + ".py"),
                            "--bin", BUILD, "--out", self.work / script, *flags],
                           cwd=ROOT, check=True)

    def test_async(self):
        for target in ("dvm", "embedded"):
            subprocess.run([sys.executable, TESTS / "async/run.py", "--bin", BUILD,
                            "--out", self.work / "async", "--all-modes", "--target", target],
                           cwd=ROOT, check=True, timeout=180)

    def test_suites(self):
        subprocess.run([sys.executable, TESTS / "backend/machine_smoke.py", "--bin", BUILD,
                        "--tests", BUILD / "machine-tests", "--heap-boundary", BUILD / "arc-probe"],
                       cwd=ROOT, check=True, timeout=60)
        for script in ("grammar/run", "frontend/lexer_test", "frontend/parser_test",
                       "frontend/execution_test", "frontend/driver_test",
                       "backend/runner_test", "backend/acceptance_tests", "backend/options_test",
                       "backend/integration",
                       "backend/acceptance", "reflection/run", "string/run", "stdlib/run"):
            with self.subTest(script=script):
                args = [sys.executable, TESTS / (script + ".py")]
                group = script.split("/")[0]
                if group in ("grammar", "frontend"):
                    args.append(CC)
                elif script == "backend/options_test":
                    args.append(BUILD)
                elif script == "backend/integration":
                    args.extend(["--bin", BUILD, "--out", self.work / "integration"])
                elif script == "backend/acceptance" or group != "backend":
                    args.extend(["--bin", BUILD, "--out", self.work / group, "--all-modes"])
                    if group == "backend":
                        args.extend(["--group", "all", "--arc-probe", PROBE])
                    else:
                        args.extend(["--probe", PROBE])
                print(script, flush=True)
                subprocess.run(args, cwd=ROOT, check=True)


if __name__ == "__main__":
    unittest.main()
