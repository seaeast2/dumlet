"""Exercise negative cases of the test harness without a compiler."""
from contextlib import redirect_stdout
import io
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

from bench import distribution, metadata, report_table
from arc.run import HERE as ARC, verify_reports
from compare import capture, compare, run, save
from generate import minimize, program, render
from test_core import run_test, split_options


class RunnerTests(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.before = self.root / "before"
        self.after = self.root / "after"
        for folder in [self.before, self.after]:
            case = folder / "sample.dum"
            case.mkdir(parents=True)
            save(case / "result.json", dict(input="sample.dum", sourceHash="123",
                 target="test", expected="14", stage="passed", exitCode=0,
                 stdout="14", stderr="", argv=["dvm.exe", "sample.vm"],
                 compile=dict(cwd=str(self.root), argv=["build/dl.exe", "-o", "sample"])))

    def test_missing_expectation_is_rejected_before_compile(self):
        source = self.root / "no_expectation.dum"
        source.write_text("int main() { return 0; }")
        self.assertEqual(run_test(self.root, source, self.root),
                         "missing >>> ... <<< expectation")

    def test_windows_options(self):
        self.assertEqual(split_options(r'-I "test/A B" -I test\lib'),
                         ["-I", "test/A B", "-I", r"test\lib"])
        paths = ["-I", "D:\\source folder\\", "-I", r"test\test_import", "", 'quote"here']
        self.assertEqual(split_options(subprocess.list2cmdline(paths)), paths)
        with self.assertRaises(ValueError):
            split_options('-I "unfinished')

    def test_single_divergence(self):
        with redirect_stdout(io.StringIO()):
            self.assertFalse(compare(self.after, self.before)["changed"])
            path = self.after / "sample.dum/result.json"
            result = json.loads(path.read_bytes())
            result["stdout"] = "14 "
            save(path, result)
            self.assertEqual(compare(self.after, self.before)["changed"], {"sample.dum": "stdout"})

    def test_missing_case(self):
        extra = self.before / "absent.dum"
        extra.mkdir()
        save(extra / "result.json", {"input": "absent.dum"})
        with redirect_stdout(io.StringIO()):
            self.assertEqual(compare(self.after, self.before)["changed"], {"absent.dum": "missing"})
        with self.assertRaises(ValueError):
            compare(self.root / "missing", self.before)

    def test_arc_requires_output_and_heap_evidence(self):
        case = "calls/call_temporary_sibling.dum"
        folder = self.after / "test" / "default"
        sample = folder / "calls/call_temporary_sibling"
        sample.mkdir(parents=True)
        save(self.after / "matrix.json", {"test": {"default": dict(count=1, failed={})}})
        stats = dict(alloc=1, free=1, live=0, invalid=0, peak=1)
        save(folder / "summary.json", {case: dict(errors=[], heap=stats)})
        result = dict(stage="passed", expected="ok", execute=dict(stdout="ok"))
        save(sample / "result.json", result)
        args = (self.after, Path("test"), ["default"], [ARC / case])
        with self.assertRaises(FileNotFoundError):
            verify_reports(*args)
        proc = dict(stdout="ok", error=None, exitCode=0)
        save(sample / "heap.json", dict(counters=stats, process=proc))
        verify_reports(*args)
        save(sample / "result.json", dict(result, stage="output"))
        with self.assertRaises(ValueError):
            verify_reports(*args)
        save(sample / "result.json", result)
        save(sample / "heap.json", dict(counters=dict(stats, invalid=1), process=proc))
        with self.assertRaises(ValueError):
            verify_reports(*args)

    def test_archived_extension(self):
        old = self.before / "sample.cs"
        (self.before / "sample.dum").rename(old)
        old_path = old / "result.json"
        new_path = self.after / "sample.dum/result.json"
        record = json.loads(old_path.read_bytes())
        record.update(input="sample.cs", stage="compile", exitCode=1,
                      stderr="lib.cs : 2:1 invalid value")
        save(old_path, record)
        new = dict(record, input="sample.dum", stderr="lib.dum : 2:1 invalid value")
        save(new_path, new)
        with redirect_stdout(io.StringIO()):
            self.assertFalse(compare(self.after, self.before)["changed"])
            for key, value in (("stderr", "lib.dum : 2:3 invalid value"),
                               ("sourceHash", "456"), ("stdout", "15")):
                save(new_path, dict(new, **{key: value}))
                self.assertEqual(compare(self.after, self.before)["changed"], {"sample.dum": key})

    def test_stale_vm(self):
        stale = self.after / "sample.dum" / "out.vm"
        stale.write_bytes(b"stale")
        with self.assertRaises(FileExistsError):
            capture(self.root, stale.parent, self.root / "sample.dum", "dvm", "0-stack")
        self.assertEqual(stale.read_bytes(), b"stale")

    def test_expectation_and_missing_driver(self):
        source = self.root / "negative.dum"
        source.write_text("int main() {}")
        result = capture(self.root, self.root / "first", source, "dvm", "0-stack")
        self.assertEqual(result["stage"], "expectation")
        self.assertEqual(result["compile"], "not-run")
        source.write_text("/* >>> <<< */")
        result = capture(self.root, self.root / "second", source, "dvm", "0-stack")
        self.assertEqual(result["stage"], "launch")
        self.assertEqual(result["execute"], "not-run")

    def test_timeout(self):
        result = run(self.root, "timeout", [sys.executable, "-c", "import time; time.sleep(60)"],
                     timeout=.05)
        self.assertEqual(result["error"], "timeout")
        self.assertIsNone(result["exitCode"])

    def test_reduction(self):
        rows = program(42, 4)
        self.assertEqual(render(rows).split(">>>")[-1], render(rows, True).split(">>>")[-1])
        reduced = minimize(rows, lambda items: any(row[1] == rows[1][1] for row in items))
        self.assertEqual(reduced, [(1, rows[1][1], 1, 0, 1)])

    def test_measurements(self):
        vm = self.root / "mini.vm"
        vm.write_text(".text\nmain.i:\n\tpush %ebp\n\tsubi $16, %esp\n\tret\n.section .end\n")
        metrics = metadata(vm, None)
        self.assertEqual((metrics["staticInstructions"], metrics["frameBytes"]), (3, 16))
        stats = distribution([11, 12, 13], [9, 10, 11])
        self.assertEqual([stats[key] for key in ["median", "p95", "mad", "review"]], [12, 13, 1, True])
        metrics["summary"] = {"compileMs": stats, "executeMs": stats}
        table = report_table(dict(warmup=1, samples=3, checkOnly=False, paired=False,
                                  workloads={"mini": {"legacy": metrics}}))
        self.assertIn("| mini | legacy | 12.00 / 13.00 / 1.00 | +20.0%", table)


if __name__ == "__main__":
    unittest.main()
