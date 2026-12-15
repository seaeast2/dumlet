"""Run with python test/frontend/lexer_test.py [path/to/dumlet.exe]."""

import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest


COMPILER = Path(__file__).resolve().parents[2] / "x64Debug" / "dumlet.exe"


class LexerTest(unittest.TestCase):
    def scan(self, source, error=None):
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "lex.dum"
            path.write_bytes(source.encode("utf-8") if isinstance(source, str) else source)
            proc = subprocess.run(
                [COMPILER, "--dump-tokens", path], capture_output=True, timeout=15
            )
        if error is not None:
            self.assertNotEqual(proc.returncode, 0)
            self.assertIn(error.encode("utf-8"), proc.stderr)
            return proc.stderr
        self.assertEqual(proc.returncode, 0, proc.stderr)
        tokens = json.loads(proc.stdout)
        self.assertEqual(sum(t["kind"] == "End" for t in tokens), 1)
        self.assertEqual((tokens[-1]["kind"], tokens[-1]["text"]), ("End", ""))
        return tokens

    def expect(self, source, expected):
        tokens = self.scan(source)
        self.assertEqual([(t["kind"], t["text"]) for t in tokens[:-1]], expected)

    def test_words(self):
        keywords = """
            assert bool break byte case catch char class const continue default do
            double else enum extends float for if goto implements import is typeof
            int interface long local new object operator package private protected
            public return short static string switch this type void volatile while
        """.split()
        expected = [(word.upper(), word) for word in keywords]
        expected += [
            ("DELETE_KW", "delete"), ("BooleanLiteral", "true"),
            ("BooleanLiteral", "false"), ("NullLiteral", "null")
        ]
        expected += [("Identifier", word) for word in
                     "$ _ $A1 _x2 a$ className deleteX operator2 abstract var Boolean true_ super isReady island typeName typeofValue Type GetType".split()]
        self.expect(" ".join(text for _, text in expected), expected)

    def test_longest_symbols(self):
        symbols = """
            ( ) { } [ ] ; , . = > < ! ~ ? : == <= >= != && || ++ -- + - * / & | ^ %
            << >> += -= *= /= &= |= ^= %= <<= >>= >>>= -> @ ...
        """.split()
        kinds = """
            LPAREN RPAREN LBRACE RBRACE LBRACK RBRACK SEMI COMMA DOT ASSIGN GT LT
            BANG TILDE QUESTION COLON EQUAL LE GE NOTEQUAL AND OR INC DEC ADD SUB
            MUL DIV BITAND BITOR CARET MOD LSHIFT RSHIFT ADD_ASSIGN SUB_ASSIGN
            MUL_ASSIGN DIV_ASSIGN AND_ASSIGN OR_ASSIGN XOR_ASSIGN MOD_ASSIGN
            LSHIFT_ASSIGN RSHIFT_ASSIGN URSHIFT_ASSIGN ARROW AT ELLIPSIS
        """.split()
        self.assertEqual(len(kinds), len(symbols))
        self.expect(" ".join(symbols), list(zip(kinds, symbols)))
        self.expect("a--->b>>>c... .5", [
            ("Identifier", "a"), ("DEC", "--"), ("ARROW", "->"), ("Identifier", "b"),
            ("RSHIFT", ">>"), ("GT", ">"), ("Identifier", "c"),
            ("ELLIPSIS", "..."), ("FloatingPointLiteral", ".5")
        ])

    def test_numbers(self):
        integers = "0 1 1__2 12l 0L 0_7 07__7L 0xAB_CD 0X0fl 0b10_11 0B1L".split()
        floats = """
            .5 1. 2e-1 1e+3F 1f 09d 1_2.3_4e5_6D 0x1.fp3 0X.8P-1f
            0x1.p0 0x1_2p+4D 0x3P1
        """.split()
        self.expect(" ".join(integers + floats), [
            *(("IntegerLiteral", n) for n in integers),
            *(("FloatingPointLiteral", n) for n in floats)
        ])
        self.expect("1_ 0x_1 09 0x1.f -2", [
            ("IntegerLiteral", "1"), ("Identifier", "_"),
            ("IntegerLiteral", "0"), ("Identifier", "x_1"),
            ("IntegerLiteral", "0"), ("IntegerLiteral", "9"),
            ("IntegerLiteral", "0x1"), ("DOT", "."), ("Identifier", "f"),
            ("SUB", "-"), ("IntegerLiteral", "2")
        ])

    def test_quotes_and_comments(self):
        literals = [r"'\0'", r"'\37'", r"'\377'", r"'\''", "'한'", "'🙂'", "'\n'"]
        strings = [r'''"// /* */"''', r'''"\""''', r'''"\\\b\t\n\f\r\'"''', '"a\nb"']
        self.expect("/* */" + " ".join(literals) + "// x\r\n" + " ".join(strings) + "/**/", [
            *(("CharacterLiteral", s) for s in literals),
            *(("StringLiteral", s) for s in strings)
        ])

    def test_source_positions(self):
        self.assertEqual(self.scan("")[0]["line"], 1)
        tokens = self.scan("\ufeff\t/*한🙂*/int x;\r\n'한' \"A🙂\" // 한글\r\n\f")
        self.assertEqual([(t["line"], t["column"]) for t in tokens],
                         [(1, 7), (1, 11), (1, 12), (2, 0), (2, 4), (3, 1)])
        tokens = self.scan('/*x\n*/ "a\nb"\n')
        self.assertEqual([(t["line"], t["column"]) for t in tokens], [(2, 3), (4, 0)])

    def test_recovery(self):
        for source, reason in [
            ("/*", "unterminated block comment"),
            ('"text', "unterminated string"),
            ("'x", "unterminated character literal"),
            (r"'\400'", "expected exactly one character"),
            ("''", "expected exactly one character"),
            (r'"\u1234"', "invalid escape sequence"),
            ("한", "unexpected character"),
            (b"\xc0\x80", "invalid UTF-8"),
            (b'"\xf0\x9f\x99', "invalid UTF-8")
        ]:
            with self.subTest(source=source):
                self.scan(source, error=reason)
        report = self.scan("\ufeff/*한글*/\r\n\t# // comment\n/*", error="unexpected character")
        self.assertIn(b"lex.dum : 2:1", report)
        self.assertIn(b"lex.dum : 3:0", report)


if __name__ == "__main__":
    if len(sys.argv) > 1 and not sys.argv[1].startswith("-"):
        COMPILER = Path(sys.argv.pop(1)).resolve()
    unittest.main()
