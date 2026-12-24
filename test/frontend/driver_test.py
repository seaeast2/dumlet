"""Compiler and VM integration, including dl and ddb."""
import json
import re
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[2]
BUILD = ROOT / "x64Debug"
LINUX = False


def tool(name, *args, stdin=None, success=True, cwd=ROOT):
    program = BUILD / (name if LINUX else f"{name}.exe")
    result = subprocess.run([program, *args], cwd=cwd, input=stdin,
                            capture_output=True, timeout=30)
    if (result.returncode == 0) != success:
        raise AssertionError((name, result.returncode, result.stdout, result.stderr))
    return (result.stdout + result.stderr).replace(b"\r\n", b"\n")


class DriverTests(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory(prefix="dumlet test ")
        self.addCleanup(directory.cleanup)
        self.folder = Path(directory.name)
        self.output = self.folder / "sample output"
        self.vm = self.output.with_suffix(".vm")

    def test_list_execution_position(self):
        tool("dl", "-d", "test/arr_01.dum", "-o", self.output)
        session = tool("ddb", "--source-dir", "test", self.vm,
                       stdin=b"l\nb arr_01.dum 10\nr\nl\np\nlist 1\nn\nl\nc\nl\nexit\n")
        self.assertEqual(session.count(b"No current source"), 2)
        self.assertIn(b"arr_01.dum:6-15", session)
        self.assertIn(b"int[3] a offset", session)
        self.assertEqual(re.findall(rb"(?m)^=> +([0-9]+)  (.*)", session), [
            (b"10", b"    a[2] = 1;"),
            (b"10", b"    a[2] = 1;"),
            (b"11", b'    printf("%d", a[1] + a[2]); // 100 ' + "출력".encode())])
        self.assertRegex(session, rb"(?m)^100")

    def test_list_import(self):
        tool("dl", "-d", "-I", "test/test_import", "test/import_04.dum", "-o", self.output)
        session = tool("ddb", "--source-dir", "test", "--source-dir", "test/test_import",
                       self.vm, stdin=b"b hello.dum 5\nr\nl\nlist import_04.dum:7\nlist 5\nc\n")
        self.assertIn(b"import_04.dum:3-12", session)
        self.assertIn(b'printf("hello%d", sum(99, 1));', session)
        self.assertEqual(re.findall(rb"(?m)^=> +([0-9]+)  (.*)", session),
                         [(b"5", b"    return a + b;")] * 2)
        self.assertIn(b"hello100", session)

    def test_list_pages(self):
        src = self.folder / "my file.dum"
        rows = ["// 한글", "", "int main() { return 0; }"] + [
            f"  // row {n}" for n in range(4, 26)]
        src.write_bytes(("\ufeff" + "\r\n".join(rows)).encode())
        tool("dl", "-d", src, "-o", self.output)
        session = tool("ddb", self.vm, stdin=(
            b'list "my file.dum:1"\nlistx\nl 0\nl -1\nl 1x\nl 2147483648\nl 1 2\n'
            b'l "my file.dum:2\nl "my file.dum:26"\nlist unknown.dum:1\n'
            b'l\nlist\nl\nlist "my file.dum:25"\nexit\n'))
        self.assertEqual(re.findall(rb"my file.dum:(\d+-\d+)", session),
                         [b"1-10", b"11-20", b"21-25", b"16-25"])
        displayed = re.findall(rb"(?m)^ +[0-9]+  (.*)", session)
        self.assertEqual(displayed, [s.encode() for s in rows + rows[-10:]])
        self.assertIn(b"End of source", session)
        self.assertIn(b"Line out of range", session)
        self.assertIn(b"Unknown debug source", session)

    def test_list_search_paths(self):
        src = self.folder / "unique.dum"
        src.write_text("int main(){return 0;}\n", encoding="utf-8")
        tool("dl", "-d", src, "-o", self.output)
        dirs = [self.folder / name for name in ("first dir", "second dir")]
        for directory in dirs:
            directory.mkdir()
            (directory / src.name).write_text("// " + directory.name, encoding="utf-8")
        cmd = b"list unique.dum:1\n"
        self.assertIn(b"Ambiguous source", tool("ddb", self.vm, stdin=cmd, cwd=dirs[1]))
        session = tool("ddb", "--source-dir", "../first dir", self.vm, stdin=cmd, cwd=dirs[1])
        self.assertIn(b"// first dir", session)
        session = tool("ddb", self.vm, "--source-dir", dirs[0], "--source-dir", dirs[0], stdin=cmd)
        self.assertIn(b"// first dir", session)
        self.assertNotIn(b"int main", session)
        session = tool("ddb", self.vm, "--source-dir", dirs[0], "--source-dir", dirs[1], stdin=cmd)
        self.assertIn(b"Ambiguous source", session)
        self.assertNotIn(b"// first dir", session)
        src.write_bytes(b"")
        self.assertIn(b"Line out of range", tool("ddb", self.vm, stdin=cmd))
        src.unlink()
        self.assertIn(b"// second dir", tool("ddb", self.vm, stdin=cmd, cwd=dirs[1]))
        session = tool("ddb", self.vm, stdin=b"b unique.dum 1\nr\nl\nc\nexit\n")
        self.assertIn(b"Source unavailable", session)
        self.assertIn(b"unique.dum line : 1", session)

    def test_list_repeat_stop(self):
        src = self.folder / "repeat.dum"
        src.write_text("int main(){\n int i = 0;\n while(i < 2){\n  i = i + 1;\n }\n return i;\n}\n",
                       encoding="utf-8")
        tool("dl", "-d", src, "-o", self.output)
        session = tool("ddb", self.vm, stdin=b"b repeat.dum 4\nr\nl\nc\nl\nc\n")
        self.assertEqual(session.count(b"repeat.dum:1-7"), 2)
        self.assertEqual(len(re.findall(rb"(?m)^=> +4  ", session)), 2)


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
        self.assertIn(b"call stack : main.i", session)
        self.assertIn(b"100", session.split(b"arr_01.dum line : 10", 1)[1])

    def test_backend_outputs(self):
        script = "test/async/ok/attack_pair.dum"
        tool("dl","--backend=native-c",script,"-o",self.output)
        native = self.output.with_suffix(".c")
        before = native.read_bytes()
        self.assertTrue(before.startswith(b"/* Dumlet Native C v2: async */"))
        self.assertIn(b'#include "native/dn_runtime.h"', before)
        if LINUX:
            # dumlet_tick now lives in the private runtime. Link the original
            # embedding host and verify its ABI using the complete event log.
            program = self.folder / "attack"
            subprocess.run(["cc", "-std=c11", "-Idvm", native, "dvm/dvm_task.c",
                            "test/async/native/host.c", "-o", program], cwd=ROOT, check=True, timeout=30)
            clock = "test/async/traces/attack_pair.clock"
            actual = subprocess.run([program, clock, "ok"], cwd=ROOT, check=True,
                                    capture_output=True, timeout=30)
            tool("dl", script, "-o", self.folder / "reference")
            reference = subprocess.run([BUILD / "dvm", "--async-trace", "--async-clock=" + clock,
                                        self.folder / "reference.vm"], cwd=ROOT, check=True,
                                       capture_output=True, timeout=30)
            self.assertEqual(actual.stdout, b"220")
            self.assertEqual(len(actual.stderr.splitlines()), 31)
            self.assertEqual((actual.stdout, actual.stderr), (reference.stdout, reference.stderr))
        self.assertFalse(self.vm.exists())
        for flags in (["--backend=dvm","--backend=native-c"], ["--backend=native-c","-d"]):
            tool("dl",*flags,script,"-o",self.output,success=False)
            self.assertEqual(native.read_bytes(),before)

    def test_async_repeat_and_missing_host(self):
        clock = "--async-clock=test/async/traces/default.clock"
        for flags, expected in (([], b"1010"), (["-c"], b"1011")):
            tool("dl", *flags, "test/async/ok/globals.dum", "-o", self.output)
            self.assertEqual(tool("dvm","-t",clock,self.vm),expected)
        tool("dl", "-d", "test/async/runtime/event.dum", "-o", self.output)
        self.assertIn(b"embedded host",tool("ddb",self.vm,stdin=b"r\nexit\n"))

    def test_async_debug(self):
        tool("dl", "-d", "test/async/ok/attack_pair.dum", "-o", self.output)
        obj = json.loads(self.vm.with_suffix(".obj.json").read_bytes())
        self.assertEqual([len(fn["states"]) for fn in obj["async_v1"]], [2,3])
        session = tool("ddb", "--source-dir", "test/async/ok",
                       "--async-clock=test/async/traces/attack_pair.clock", self.vm, stdin=(
            b"b attack_pair.dum 4\nb attack_pair.dum 6\nr\nl\np damage\nc\np damage\n"
            b"p 65538 damage\nn\np damage\ns\np damage\nc\np damage\nc\nexit\n"))
        self.assertEqual(re.findall(rb"damage offset : 4 value : (\d+)",session),
                         [b"100", b"20", b"150", b"20", b"70"])
        self.assertIn(b"saved damage = 100", session)
        self.assertIn(b"=> ", session)
        self.assertIn(b"220", session)
        self.assertEqual(len(set(re.findall(rb"task (\d+)",session))),2)

    def test_debug_steps_and_eof(self):
        tool("dl", "-d", "test/arr_01.dum", "-o", self.output)
        session = tool("ddb", self.vm, stdin=(
            b"b missing.dum 10\nb arr_01.dum invalid\n"
            b"b arr_01.dum 9\nb arr_01.dum 9\nb arr_01.dum 10\n"
            b"r\np\ns\nn\nn\nc\n"))
        self.assertNotIn(b"arr_01.dum line : 9", session)
        for line in (10, 11, 12):
            self.assertEqual(session.count(f"arr_01.dum line : {line}".encode()), 1)
        self.assertIn(b"int[3] a offset", session)
        self.assertIn(b"100", session)
        if LINUX:
            self.assertIn("프로그램을 종료합니다.", session.decode("utf-8"))

    def test_missing_debug_info(self):
        tool("dl", "test/arr_01.dum", "-o", self.output)
        log = tool("ddb", self.vm, stdin=b"exit\n", success=False)
        self.assertIn(b".obj.json", log)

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
        self.assertIn(b"dumletc" if LINUX else b"dumlet.exe", log)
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
        executable = Path(sys.argv.pop(1)).resolve()
        BUILD = executable.parent
        LINUX = executable.name == "dumletc"
    unittest.main()
