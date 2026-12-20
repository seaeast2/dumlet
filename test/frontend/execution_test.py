"""Run with python test/frontend/execution_test.py [path/to/dumlet.exe]."""

from pathlib import Path
import subprocess
import sys
import tempfile
import unittest


COMPILER = Path(__file__).resolve().parents[2] / "x64Debug" / "dumlet.exe"


class ExecutionTest(unittest.TestCase):
    def check_output(self, body, expected, helpers=""):
        def invoke(program, *args):
            result = subprocess.run(
                [COMPILER.with_name(program), *args], cwd=root, capture_output=True, timeout=15
            )
            log = (result.stderr + result.stdout).decode("utf-8", errors="replace")
            self.assertEqual(result.returncode, 0, log)
            return result.stdout.decode("utf-8")

        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            source = root / "program.dum"
            source.write_text(
                'void printf(string s, int n);\n' + helpers + '\nint main(){\n' +
                body + '\nreturn 0;\n}\n', encoding="utf-8"
            )
            for name, flags in (("default", []), ("stack", ["--opt=0", "--regalloc=stack"])):
                with self.subTest(mode=name):
                    bytecode = root / f"{name}.vm"
                    linux = COMPILER.name == "dumletc"
                    invoke("dumletc" if linux else "dl.exe", *flags, source, "-o",
                           bytecode if linux else root / name)
                    self.assertGreater(bytecode.stat().st_size, 0)
                    self.assertEqual(invoke("dvm" if linux else "dvm.exe", bytecode), expected)

    def test_conditional(self):
        self.check_output("""
            printf("%d", false ? 1 : 2);
            printf("%d", select(0));
            printf("%d", select(1));
            printf("%d", select(2));
        """, "2345", """
            int select(int n) {
                return n == 0 ? 3 : n == 1 ? 4 : 5;
            }
        """)

    def test_short_circuit(self):
        self.check_output("""
            int x = 0;
            bool a = true || x++ > 0;
            bool b = false && x++ > 0;
            int y = a && !b ? x++ : 7;
            printf("%d", y);
            printf("%d", x);
        """, "01")

    def test_compound_assignment(self):
        # Function parameters exercise real opcodes even under constant folding.
        self.check_output("""
            printf("%d", calc(23, 13, 2));
        """, "24", """
            int calc(int value, int divisor, int shift) {
                value &= 31;
                value |= 2;
                value ^= 14;
                value %= divisor;
                value <<= shift;
                value >>= 1;
                return value;
            }
        """)

    def test_comparison_as_value_and_negation(self):
        self.check_output("""
            printf("%d", sign(2));
            printf("%d", sign(0));
        """, "-20", """
            int sign(int x) {
                bool zero = x == 0;
                bool active = !zero;
                float y = (float)x;
                return active ? (int)-y : 0;
            }
        """)

    def test_character_literal(self):
        self.check_output("printf('x');", "x", "void printf(string s);")

    def test_numeric_literals(self):
        self.check_output("""
            printf("%d", -2_147_483_648);
            printf("%d", 0xffffffff);
            printf("%d", 0b10 + 011 + 2_3L);
            float f = 0x1.8p2f;
            printf("%d", (int)f);
        """, "-2147483648-1346")

    def test_for_continue_and_switch(self):
        self.check_output("""
            int sum = 0;
            for (int i = 0; ; i++) {
                if (i == 4) break;
                switch (i) {
                    case 1: continue;
                    default: break;
                }
                sum += i;
            }
            printf("%d", sum);
        """, "5")

    def test_switch_fallthrough_and_local_variable(self):
        self.check_output("""
            int result = 0;
            int key = 2;
            switch (key) {
                case 0: case 1: result = 9; break;
                default: int b = 42; result = b;
                case 3: result += 1; break;
            }
            printf("%d", result);
        """, "43")

    def test_do_while_continue(self):
        self.check_output("""
            int i = 1;
            do {
                i++;
                if (i < 3) continue;
            } while (i < 4);
            printf("%d", i);
        """, "4")


if __name__ == "__main__":
    if len(sys.argv) > 1 and not sys.argv[1].startswith("-"):
        COMPILER = Path(sys.argv.pop(1)).resolve()
    unittest.main()
