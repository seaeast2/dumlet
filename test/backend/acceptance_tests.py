"""Tests for the acceptance harness, using synthetic diagnostics and traces."""

import importlib.util
import tempfile
import unittest
from copy import deepcopy
from pathlib import Path

from acceptance import FIXTURES, read_case, reject_reason, select_cases

spec = importlib.util.spec_from_file_location("verify_host", FIXTURES / "verify_host.py")
host_check = importlib.util.module_from_spec(spec)
spec.loader.exec_module(host_check)


class DiagnosticTests(unittest.TestCase):
    def test_both_fixture_groups_discover(self):
        for group in ("cross", "roadmap"):
            cases = select_cases((group,), [])
            self.assertTrue(any(expect is None for _, _, expect in cases))
            self.assertTrue(any(expect is not None for _, _, expect in cases))

    def test_expected_bound_error_not_wrong_error_crash_or_stale_output(self):
        src = FIXTURES / "roadmap" / "g4_reject_primitive.dum"
        spec = read_case(src)
        prefix = f"{src.name} : {spec[1]}:10 "
        good = {"error": None, "exitCode": 1, "stderr": prefix + "int violates bound Base",
                "stdout": ""}
        with tempfile.TemporaryDirectory() as tmp:
            vm = Path(tmp) / "out.vm"
            self.assertIsNone(reject_reason(good, vm, src, spec))
            for proc in (
                dict(good, stderr=prefix + "unknown type int"),
                dict(good, stderr=prefix + "print violates bound Base"),
                dict(good, stderr=good["stderr"].replace(f": {spec[1]}:", ": 1:")),
                dict(good, stderr=good["stderr"].replace(":10 ", ":999 ")),
                dict(good, error="timeout"),
                dict(good, exitCode=0),
                dict(good, exitCode=2),
            ):
                self.assertIsNotNone(reject_reason(proc, vm, src, spec))
            vm.touch()
            self.assertEqual(reject_reason(good, vm, src, spec), "unexpected-vm-file")


class HostReportTests(unittest.TestCase):
    def report(self):
        trials = []
        for instance, ids in (("one", (731, 947)), ("two", (53, 89))):
            trials.append({"instance": instance, "loads": 1, "runs": 2,
                           "callbacks": [{"run": i, "name": "dumlet_image_create",
                                          "argument": "host-ffi-probe", "returned": n}
                                         for i, n in enumerate(ids, 1)],
                           "stdout": f"I40;T41R{ids[0]};T42R{ids[1]};"})
        return {"host": "test report schema sample", "vm_sha256": "example", "trials": trials}

    def test_report_requires_matching_vm_fresh_instances_and_callback_values(self):
        base = self.report()
        host_check.validate(base, "example")  # Format test only; no host executed.
        with self.assertRaises(ValueError):
            host_check.validate(base, "other")
        for field, value in (("loads", 2), ("runs", 1), ("instance", "one"),
                             ("callbacks", []), ("stdout", "I40;T41R731;T42R947;")):
            report = deepcopy(base)
            report["trials"][1][field] = value
            with self.subTest(field=field), self.assertRaises(ValueError):
                host_check.validate(report, "example")
        report = deepcopy(base)
        report["trials"][1]["callbacks"][0]["returned"] = 731
        with self.assertRaises(ValueError):
            host_check.validate(report, "example")


if __name__ == "__main__":
    unittest.main()
