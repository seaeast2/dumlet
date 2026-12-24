"""Run from the project root: python test/frontend/parser_test.py [path/to/dumlet.exe]."""

import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest


COMPILER = Path(__file__).resolve().parents[2] / "x64Debug" / "dumlet.exe"
SMOKE = 'void printf(string s, int n);\nint main(){ printf("%d", 2+3*4); return 0; }\n'


class ParserTest(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.work = Path(temp.name)
        self.index = 0

    def invoke(self, program, *args, error=None):
        proc = subprocess.run([program, *args], cwd=self.work, capture_output=True, timeout=15)
        diagnostic = (proc.stderr + proc.stdout).decode("utf-8", errors="replace")
        if error is None:
            self.assertEqual(proc.returncode, 0, diagnostic)
        else:
            # A Windows structured exception or assertion is not an ordinary rejection.
            self.assertIn(proc.returncode, range(1, 256), diagnostic)
            self.assertIn(error, diagnostic)
        return diagnostic

    def check(self, source, *options, error=None, compile_ir=False):
        # A new stem for every run makes stale artifact reuse observable.
        self.index += 1
        path = self.work / f"case{self.index}.dum"
        path.write_bytes(source.encode("utf-8"))
        out = path.with_suffix(".vm")
        dump = self.work / f"ir{self.index}"
        mode = ["--verify-ir", f"--dump-ir={dump}", "-o", out] if compile_ir else ["--parse-only"]
        text = self.invoke(COMPILER, *options, *mode, path, error=error)
        if compile_ir and error is None:
            self.assertTrue(out.is_file() and out.stat().st_size, text)
            return (dump / "lowered.txt").read_text(encoding="utf-8")
        self.assertFalse(out.exists(), text)
        self.assertFalse(path.with_suffix(".obj.json").exists(), text)
        return text

    def dump(self, source, *options):
        path = self.work / "tree.dum"
        path.write_bytes(source.encode("utf-8"))
        return json.loads(self.invoke(COMPILER, "--dump-ast", *options, path))

    def test_operators(self):
        for op in "+ - * / && || == != += -= *= /= [] & | ^ ~ << >> &= |= ^= <<= >>=".split():
            with self.subTest(op=op):
                parameter = "" if op == "~" else "T x"
                argument = "" if op == "~" else "x"
                tree = self.dump(f"""
                    class C {{
                        <T> C operator {op}({parameter}) {{ return this; }}
                    }}
                    void test() {{ obj.operator {op}({argument}); }}
                """)
                method = tree["classes"][0]["methods"][0]
                self.assertEqual(method["name"], "operator" + op)
                self.assertEqual(method["typeParams"][0]["name"], "T")
                call = tree["functions"][0]["body"]["statements"][0]["expr"]
                self.assertEqual(call["kind"], "FuncCallNode")
                self.assertEqual(call["callee"]["name"], method["name"])
                self.assertEqual(call["callee"]["parent"]["name"], "obj")
        tree = self.dump("""
            <T> T operator&(C lhs, T rhs) { return rhs; }
            C operator~(C arg) { return arg; }
            void test() { operator&(a, b); operator~(a); }
        """)
        first, second, test = tree["functions"]
        self.assertEqual(first["typeParams"][0]["name"], "T")
        self.assertEqual([first["name"], second["name"]], ["operator&", "operator~"])
        self.assertEqual([s["expr"]["callee"]["name"] for s in test["body"]["statements"]],
                         ["operator&", "operator~"])

    def test_declarations(self):
        self.check("""
            ; int a, b = 3;
            <T extends Base> T identity(T value) { return value; }
            <T> Factory(T input) {}
            interface Parent<T> { T get(); }
            interface I<T extends Base> extends Parent<T>, Named {
                ; const void update(const local T obj);
                <U extends Parent<T> > U convert(U obj);
            }
            class Box<T extends Base> extends Holder<T> implements I<T>, Named {
                ; const T left, right;
                Box(T obj) { this.left = obj; }
                <U> Box(U obj) {}
                ~Box() {}
                void clear() {}
                int size();
                <U> U get(U fallback) { return fallback; }
            }
            void declarations() {
                local const object o = null;
                List<List<int> >[] items;
                (int, float)->bool test;
                (int)->int f = (int n)->int { return n + 1; };
                ()->()->void g = ()->()->void { return ()->void {}; };
            }
        """)

    def test_control_flow(self):
        self.check("""
            void flow() {
                outer: for (;;) {
                    if (x) if (y) break outer; else continue outer;
                    for (local const T value : items) { if (value) continue; }
                    for (int i=0,j=3; i < j; i++,j--) {}
                    for (f(),g(); ;tick()) ;
                    while (ready) { break; }
                    do run(); while (busy);
                    switch (k) {
                        case First: case 2+3: int z = 4; f(z); break;
                        case Other: default:
                    }
                    switch (k) {}
                }
                return;
            }
        """)

    def test_expressions(self):
        self.check("""
            int expressions() {
                !~ + -x;
                a || b && c | d ^ e & f == g != h is T;
                i <= j >= k < l > m << n >> o + p - q * r / s % t;
                a ? b : c ? d : e;
                (T)x; (T)(a+b); (T)(U)x;
                (flags & mask) != 0; (a+b)*c; (a).field; (a)[i];
                (a) + b; (a) - b; (int)-x; (T)(-x); (Box<T>)-x;
                f<T>(x); obj.f(x).g()[i]; this.field; g().f<T>(x);
                f<int>; a<b> c; a < b; x = a < b > c;
                x += y; x -= y; x *= y; x /= y;
                a++; b--; delete data[i];
                return a < b > c;
            }
        """)

    def test_initializers(self):
        self.check("""
            enum Empty {}
            enum Codes { Zero, First = 2*3-1, Next, Negative = -1 }
            int[] empty = {};
            int[][] sequence = {{1,2,}, {}, {3},};
            T t = new T();
            Pair<int, T> p = new Pair<int, T>(1, t);
            int[][] matrix = new int[2][3];
            int[][] rows = new int[][] {{1}, {2,3},};
        """)

    def test_rejections(self):
        # The marker is the token where a parser should first reject the input.
        statements = [
            "a=b|=c;", "f(a|=b);", "|++i;", "f()|();", "(a+|)*c;",
            "a.operator+|;", "operator&|;", "a.operator|%(b);",
            "new T[2][|];", "new T[][|2];", "new T[]|;", "x |>>>= 1;",
            "for (i |= 0; ; ) ;", "for (;; i |= 1) ;", "x++|++;",
            "a is T |is U;", "delete |this.x;", "return a|=1;",
            "int[] xs = {1,|,};", "f(x,|);", "int a,|;", "a << |= b;",
        ]
        globals_ = [
            "import a|.b;", "int x; |import later;", "int operator |%(int a);",
            "int operator |<(int a);", "class C { C()|; }", "class C { ~C(|int i) {} }",
            "enum E { A, |}", "class Bad<|> {}", "interface I { int x|; }",
            "interface I { int f() |{} }", "int f(int|);", "List<List<int|>> x;",
            "|const int x;", "f|();", "|}", "class C { int x;|", "void f(){|",
        ]
        globals_ += [f"int operator |{op}(int x);" for op in "%= > <= >= ! ++ -- () =".split()]
        for marked in globals_ + ["void f(){ " + stmt + " }" for stmt in statements]:
            with self.subTest(marked=marked):
                column = marked.index("|")
                text = self.check(marked.replace("|", ""), error="syntax error")
                self.assertIn(f".dum : 1:{column} ", text)
                self.assertIn("^", text)

    def test_diagnostics(self):
        cases = [
            "int a = ;\nint b = ;",
            "class C { int x = ;\nint y = ; }",
            "void f(){ int a = ;\nint b = ; }",
            "void f(){ switch(x){ case 1: a = ;\ndefault: b = ; }}",
        ]
        for source in cases:
            with self.subTest(source=source):
                report = self.check(source, compile_ir=True, error="syntax error")
                self.assertEqual(report.count("syntax error"), 2, report)
                for number, line in enumerate(source.splitlines(), 1):
                    self.assertIn(f".dum : {number}:{line.index(';')} ", report)
                    self.assertIn(line, report)

        report = self.check('\ufeff// 주석\r\n\t/*한글*/ int x = ;', error="syntax error")
        self.assertIn(".dum : 2:16 ", report)
        self.assertIn("\t" + " " * 15 + "^", report)
        self.check('string bad = "unfinished', compile_ir=True, error="unterminated string")
        self.check("int x = 1; /*", compile_ir=True, error="unterminated block comment")

        # Instantiating T = int makes the implicit null assignment invalid.
        # Its diagnostic must refer to the target in the imported generic body.
        statement = "    ~Bucket() { delete items[0]; }"
        (self.work / "bucket.dum").write_text(
            "class Bucket<T> {\n    T[] items;\n" + statement + "\n}", encoding="utf-8"
        )
        report = self.check(
            "import bucket; int main(){ Bucket<int> b = new Bucket<int>(); return 0; }",
            "-I", self.work, compile_ir=True, error="bucket.dum : 3:"
        )
        self.assertIn(statement, report)
        self.assertIn("^", report)
        self.assertNotIn("syntax error", report)

    def test_imports(self):
        first, second = self.work / "first", self.work / "second"
        first.mkdir()
        second.mkdir()
        (first / "lib.dum").write_text("import other; int value = 3;", encoding="utf-8")
        (first / "other.dum").write_text("import lib; void f() {}", encoding="utf-8")
        (second / "lib.dum").write_text("int ok;\nint bad = ;", encoding="utf-8")
        self.check("import lib; import lib;", "-I", first, "-I", second)
        report = self.check("import lib; import lib;", "-I", second, "-I", first,
                            compile_ir=True, error="syntax error")
        self.assertEqual(report.count("lib.dum : 2:10 "), 1, report)
        # A file with the retired extension must not satisfy an import.
        (first / "missing.cs").write_text("int obsolete;", encoding="utf-8")
        report = self.check("import missing;", "-I", first, compile_ir=True,
                            error="cannot find import")
        self.assertIn(".dum : 1:7 ", report)
        self.assertIn("missing.dum", report)
        self.assertIn(str(first), report)

    def test_reflection(self):
        self.check("void f(){ a instanceof Hero; }", error="replace 'instanceof' with 'is'")
        self.check("int main(){ Type value = typeof(int); return 0; }",
                   error="use 'type' for reflection", compile_ir=True)
        for source in ("int type;", "void f(int type) {}", "class type {}", "enum type { A }",
                       "class Box<type> {}", "class C { int type; }"):
            with self.subTest(source=source):
                self.check(source, error="found 'type'")
        self.check("type copy(type value) { return value; } "
                   "void f(){ type[] values = new type[1]; values[0] = copy(typeof(int)); }")
        for expr in ["x is Player p", "x is A is B", "typeof(x + 1)"]:
            self.check("void f(){ " + expr + "; }", error="syntax error:")
        tree = self.dump("void f(){ x is Player == true; typeof(List<int>).Name; }")
        test, name = [s["expr"] for s in tree["functions"][0]["body"]["statements"]]
        self.assertEqual((test["op"], test["left"]["kind"]), ("==", "IsNode"))
        self.assertEqual(test["left"]["expr"]["name"], "x")
        self.assertEqual(name["parent"]["kind"], "TypeOfNode")
        self.assertEqual((test["left"]["line"], test["left"]["column"]), (1, 12))
        self.assertEqual((name["parent"]["line"], name["parent"]["column"]), (1, 31))

    def test_unsupported(self):
        for source in [
            "void f(){ for (const T t : ts) use(t); }",
            "void f(){ identity<int>; }",
            "<T> C(T x) {}",
            "enum E { A = value, B }",
            "enum E { A = 1/0 }",
            "enum E { A = 5%0 }",
            "enum E { A = 2147483647 + 1 }",
            "enum E { A = 2147483647, B }",
        ]:
            with self.subTest(source=source):
                self.check(source)
                report = self.check(source, compile_ir=True, error="unsupported:")
                self.assertNotIn("syntax error", report)
                self.assertIn(".dum : 1:", report)

    def test_literals(self):
        self.check(r"""
            int a = 2147483647, b = 0xffff_ffffL, c = 0b1_010, d = 07_7;
            float x = 0x1.fp3, y = .25f, z = 1e-3D;
            string s = "quoted \" and \t"; string c = '\377';
            bool flag = true; object o = null;
        """)
        for value in ["2147483648", "0x1_0000_0000", "1e9999", "0x1p999"]:
            with self.subTest(value=value):
                self.check(f"int n = {value};", error="out of range")

    def test_declaration_tree(self):
        tree = self.dump("""
            enum Code { First = 2 * 3, Second }
            interface I<T> { <U extends T> U map(U arg); }
            class C<T extends Base> extends P<T> implements I<T>, Other {
                const T left, right;
                C(T a, T b) {}
                ~C() {}
                int native();
                int empty() {}
                <U> U operator[](U index);
            }
            T operator+(T a, T b);
        """)
        self.assertEqual(tree["functions"][0]["name"], "operator+")
        enum = tree["enums"][0]["constants"]
        self.assertEqual(enum[0]["value"]["op"], "*")
        self.assertEqual(enum[1]["value"]["value"], 7)
        interface, cls = tree["classes"]
        self.assertTrue(interface["interface"])
        self.assertEqual(interface["methods"][0]["typeParams"][0]["bound"]["name"], "T")
        self.assertEqual(cls["typeParams"][0]["bound"]["name"], "Base")
        self.assertEqual(cls["base"]["arguments"][0]["name"], "T")
        self.assertEqual([item["name"] for item in cls["interfaces"]], ["I", "Other"])
        self.assertEqual([item["name"] for item in cls["fields"]], ["left", "right"])
        self.assertTrue(all(item["const"] for item in cls["fields"]))
        destructor, ctor, native, empty, index = cls["methods"]
        self.assertTrue(destructor["destructor"])
        self.assertEqual(ctor["name"], "C")
        self.assertEqual([p["name"] for p in ctor["params"]], ["a", "b"])
        self.assertNotIn("body", native)
        self.assertEqual(empty["body"]["statements"], [])
        self.assertEqual(index["name"], "operator[]")
        self.assertEqual(index["typeParams"][0]["name"], "U")

    def test_source_anchors(self):
        source = "interface A { void f(); } int main() { a[0] = 7; }"
        tree = self.dump(source)
        method = tree["classes"][0]["methods"][0]
        self.assertEqual(method["column"], source.index("("))
        stmt = tree["functions"][0]["body"]["statements"][0]
        self.assertEqual(stmt["column"], source.index("="))
        self.assertEqual(stmt["column"], stmt["expr"]["column"])
        source = "C operator~(C x) { return x; } void f(){ ~x; a[3]; x.operator<<(i); }"
        decl, fn = self.dump(source)["functions"]
        unary, subscript, call = [s["expr"] for s in fn["body"]["statements"]]
        self.assertEqual(decl["column"], source.index("~"))
        self.assertEqual(unary["column"], source.index("~x") + 1)
        self.assertEqual(subscript["column"], source.index("3"))
        self.assertEqual(call["callee"]["column"], source.index("<<"))

    def test_nested_array_types(self):
        tree = self.dump("int[][] a = new int[][]{{1,2},{3,4}};")
        array = tree["variables"][0]["init"]["type"]["type"]
        self.assertEqual(array["name"], "int[][]")
        self.assertEqual(array["base"]["name"], "int[]")
        self.assertEqual(array["base"]["base"]["name"], "int")

    def test_depth_limit(self):
        self.check("int f(){ return " + "!" * 1000 + "true; }", error="nesting limit")
        self.check("A<" * 250 + "int" + "> " * 250 + "value;", error="nesting limit")

    def test_closure_tree(self):
        tree = self.dump("""
            (int)->int first = (int x)->int { return x; };
            (int)->int second = (int y)->int { return y+1; };
            (int)->bool third;
        """)
        variables = tree["variables"]
        bases = [cls for cls in tree["classes"] if cls["name"].startswith("ClosureBase.")]
        self.assertEqual(len(bases), 2)
        shared = variables[0]["type"]["type"]["name"]
        self.assertEqual(variables[1]["type"]["type"]["name"], shared)
        self.assertNotEqual(variables[2]["type"]["type"]["name"], shared)
        derived = [cls for cls in tree["classes"] if cls["name"].startswith("Closure.")]
        self.assertEqual([cls["name"] for cls in derived], ["Closure.0", "Closure.1"])
        for var, cls in zip(variables, derived):
            self.assertEqual(var["init"]["class"], cls["name"])
            self.assertEqual(cls["base"]["name"], shared)
            self.assertEqual(cls["methods"][0]["name"], "func")

    def test_async_context(self):
        source = ("async Task main(){ await f() + 1; await (f()); await a; } "
                  "int next(){ int await = 1; return await; }")
        first, second = self.dump(source)["functions"]
        self.assertTrue(first["async"])
        self.assertNotIn("async", second)
        add, paren, plain = [s["expr"] for s in first["body"]["statements"]]
        self.assertEqual(add["op"], "+")
        self.assertEqual(add["left"]["kind"], "AwaitNode")
        self.assertEqual(paren["operand"]["kind"], "FuncCallNode")
        self.assertEqual(plain["operand"]["name"], "a")
        tokens = json.loads(self.invoke(COMPILER,"--dump-tokens",self.work/"tree.dum"))
        names = [t for t in tokens if t["text"] in ("async","await","Task")]
        self.assertEqual(len(names),7)
        self.assertTrue(all(t["kind"]=="Identifier" for t in names))
        self.check("class Task {} int main(){int async=40;int await=2;return async+await;}",
                   compile_ir=True)

    def test_expression_tree(self):
        tree = self.dump("""
            void f() {
                a-b-c;
                a+b*c;
                a?b:c?d:e;
                a || b && c | d ^ e & f == g is T;
                a<b> c;
                x = a < b > c;
                obj.f(x).g()[i];
                int[] xs = {1, 2};
            }
        """)
        body = tree["functions"][0]["body"]
        self.assertEqual([v["name"] for v in body["variables"]], ["c", "xs"])
        self.assertNotIn("init", body["variables"][1])
        sub, add, ternary, logic, assign, ref, init = [s["expr"] for s in body["statements"]]
        self.assertEqual((sub["op"], sub["left"]["op"], sub["right"]["name"]), ("-", "-", "c"))
        self.assertEqual((add["op"], add["right"]["op"]), ("+", "*"))
        self.assertEqual((ternary["cond"]["name"], ternary["else"]["cond"]["name"]), ("a", "c"))
        for op in ("||", "&&", "|", "^", "&", "=="):
            self.assertEqual(logic["op"], op)
            logic = logic["right"]
        self.assertEqual(logic["kind"], "IsNode")
        self.assertEqual(logic["type"]["type"]["name"], "T")
        self.assertEqual((assign["right"]["op"], assign["right"]["left"]["op"]), (">", "<"))
        self.assertEqual(ref["kind"], "ArrayRefNode")
        self.assertEqual(ref["base"]["callee"]["parent"]["callee"]["name"], "f")
        self.assertEqual(init["left"]["name"], "xs")
        self.assertEqual(init["right"]["kind"], "NewOpNode")
        self.assertEqual([e["value"] for e in init["right"]["init"]["items"]], [1, 2])

    def test_assignment_tree(self):
        ops = "= += -= *= /= &= |= ^= %= <<= >>=".split()
        tree = self.dump("void f(){\n" + "".join(f"x {op} y;\n" for op in ops) + "}")
        expressions = [s["expr"] for s in tree["functions"][0]["body"]["statements"]]
        self.assertEqual([e["op"] for e in expressions], ops)
        for line, expr in enumerate(expressions, 2):
            self.assertEqual(expr["kind"], "AssignNode" if expr["op"] == "=" else "OpAssignNode")
            self.assertEqual((expr["file"], expr["line"], expr["column"]), ("tree.dum", line, 2))

    def test_compound_assignment(self):
        for op, opcode in [("&=", "and"), ("|=", "or"), ("^=", "xor"),
                           ("%=", "rem"), ("<<=", "shl"), (">>=", "shr")]:
            with self.subTest(op=op):
                ir = self.check(f"int main() {{ int n = 15; n {op} 2; return n; }}",
                                compile_ir=True)
                self.assertRegex(ir, rf"\b{opcode.title()}\b")
                self.assertNotRegex(ir, r"\bDiv\b")

    def test_lowered_ir(self):
        ir = self.check(SMOKE, "-d", compile_ir=True)
        self.assertIn("main.i", ir)
        self.assertIn("printf", ir)
        self.assertLess(ir.index(" = Mul "), ir.index(" = Add "))
        self.assertRegex(ir, r"@\d+:[^\r\n]*case1\.dum:2:\d+")
        debug = json.loads((self.work / "case1.obj.json").read_bytes())
        main = debug["debug_infos"]["case1.dum"]["main.i"]
        self.assertIn("2", main["line_infos"])

    def test_runtime(self):
        linux = COMPILER.name == "dumletc"
        driver = COMPILER.with_name("dl" if linux else "dl.exe")
        vm = COMPILER.with_name("dvm" if linux else "dvm.exe")
        path = self.work / "main.dum"
        path.write_text("int main() { return 1 + ; }", encoding="utf-8")
        self.invoke(driver, path, "-o", self.work / "bad", error="syntax error")
        self.assertFalse((self.work / "bad.ssa").exists())
        self.assertFalse((self.work / "bad.vm").exists())
        path.write_text(SMOKE, encoding="utf-8")
        self.invoke(driver, path, "-o", self.work / "ok")
        output = self.work / "ok.vm"
        self.assertGreater(output.stat().st_size, 0)
        self.assertEqual(self.invoke(vm, output), "14")


if __name__ == "__main__":
    if len(sys.argv) > 1 and not sys.argv[1].startswith("-"):
        COMPILER = Path(sys.argv.pop(1)).resolve()
    unittest.main()
