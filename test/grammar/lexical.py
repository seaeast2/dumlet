"""Token streams, source locations and diagnostics for the lexical grammar."""

import json
from pathlib import Path
import subprocess

import ebnf


FIXTURES = Path(__file__).with_name("lexical")
WORDS = """
    assert bool break byte case catch char class const continue default do double
    else enum extends float for if goto implements import is typeof int interface
    long local new object operator package private protected public return short
    static string switch this type void volatile while
""".split()
SYMBOLS = {
    "(": "LPAREN", ")": "RPAREN", "{": "LBRACE", "}": "RBRACE",
    "[": "LBRACK", "]": "RBRACK", ";": "SEMI", ",": "COMMA", ".": "DOT",
    "=": "ASSIGN", ">": "GT", "<": "LT", "!": "BANG", "~": "TILDE",
    "?": "QUESTION", ":": "COLON", "==": "EQUAL", "<=": "LE", ">=": "GE",
    "!=": "NOTEQUAL", "&&": "AND", "||": "OR", "++": "INC", "--": "DEC",
    "+": "ADD", "-": "SUB", "*": "MUL", "/": "DIV", "&": "BITAND",
    "|": "BITOR", "^": "CARET", "%": "MOD", "<<": "LSHIFT", ">>": "RSHIFT",
    "+=": "ADD_ASSIGN", "-=": "SUB_ASSIGN", "*=": "MUL_ASSIGN", "/=": "DIV_ASSIGN",
    "&=": "AND_ASSIGN", "|=": "OR_ASSIGN", "^=": "XOR_ASSIGN", "%=": "MOD_ASSIGN",
    "<<=": "LSHIFT_ASSIGN", ">>=": "RSHIFT_ASSIGN", ">>>=": "URSHIFT_ASSIGN",
    "->": "ARROW", "@": "AT", "...": "ELLIPSIS",
}


def _expect(path, source, actual, expected):
    # Source columns count Unicode code points. Ignore the initial BOM and
    # include skipped text (comments, whitespace) when locating the next token.
    text = source.removeprefix("\ufeff")
    if len(actual) != len(expected) + 1:
        raise AssertionError(f"{path}: expected {len(expected)} tokens and End, got {actual}")
    offset = 0
    for i, (kind, spelling) in enumerate([*expected, ("End", "")]):
        start = len(text) if kind == "End" else text.index(spelling, offset)
        want = dict(kind=kind, text=spelling, line=1 + text.count("\n", 0, start),
                    column=start - text.rfind("\n", 0, start) - 1)
        if actual[i] != want:
            raise AssertionError(f"{path} token {i}: expected {want}, got {actual[i]}")
        offset = start + len(spelling)


def run(compiler: Path, work: Path) -> tuple[int, set[str]]:
    """Return verified input count and token/fragment rules exercised."""
    work.mkdir(parents=True, exist_ok=True)
    covered = set()
    count = 0

    def invoke(name, source):
        path = work / f"lex-{name}.dum"
        path.write_bytes(source.encode("utf-8") if isinstance(source, str) else source)
        result = subprocess.run([compiler, "--dump-tokens", path], capture_output=True, timeout=30)
        return path, result

    def check(name, expected, fragments="", source=None):
        nonlocal count
        if source is None:
            source = " ".join(text for _, text in expected)
        path, result = invoke(name, source)
        if result.returncode or result.stderr:
            raise AssertionError(f"{path}: exit {result.returncode}, {result.stderr!r}")
        tokens = json.loads(result.stdout)
        _expect(path, source, tokens, expected)
        ebnf.check_spelling(tokens, path)
        covered.update(kind for kind, _ in expected)
        covered.update(fragments.split())
        count += 1

    def reject(name, source, *errors):
        nonlocal count
        path, result = invoke(name, source)
        if result.returncode != 1:
            raise AssertionError(f"{path}: expected lexical rejection, got {result.returncode}")
        for position, reason in errors:
            message = f"{path.name} : {position} lexical error: {reason}".encode()
            if message not in result.stderr:
                raise AssertionError(f"{path}: expected {message!r}, got {result.stderr!r}")
        count += 1

    words = [(word.upper(), word) for word in WORDS]
    words.extend([("DELETE_KW", "delete"), ("BooleanLiteral", "true"),
                  ("BooleanLiteral", "false"), ("NullLiteral", "null")])
    check("keywords", words)
    check("contextual", [("Identifier", word) for word in
          "async await Task compute computeFrames delay nextFrame cancel instanceof2".split()])
    path, legacy = invoke("obsolete-instanceof", "instanceof")
    if legacy.returncode != 1 or b"replace 'instanceof' with 'is'" not in legacy.stderr:
        raise AssertionError(f"{path}: expected migration diagnostic, got {legacy!r}")
    count += 1
    check("boundaries", [("Identifier", variant) for _, word in words
                         for variant in (word.upper(), word + "_", word + "0", "$" + word)])
    check("identifiers", [("Identifier", s) for s in "$ _ zZ $0 __ x$_9 A9a _A_0 super".split()],
          "JavaLetter JavaLetterOrDigit")
    check("symbols", [(kind, text) for text, kind in SYMBOLS.items()])
    check("longest", [(SYMBOLS[s], s) for s in
                      ">>>= >>= >> > <<= << < -- -> == = ... . ++ += != !".split()],
          source=">>>=>>=>>><<=<<<--->===....+++=!=!")

    # Group by numeral to keep the fragments attributed to a concrete input.
    integer_rules = "IntegerTypeSuffix"
    check("decimal", [("IntegerLiteral", x) for x in "0 1 90 0L 7l 1__23 987_6__5L".split()],
          integer_rules + " DecimalIntegerLiteral DecimalNumeral Digit NonZeroDigit Digits"
                          " DigitsAndUnderscores DigitOrUnderscore Underscores")
    for base, examples in (
        ("Hex", "0xa 0X9 0xFfL 0X0_9_aA__Ffl"),
        ("Binary", "0b1 0B0 0B11L 0b0_10__1l"),
        ("Octal", "00 07 0_6 0__77l 0123_4__567L"),
    ):
        check(base.lower(), [("IntegerLiteral", s) for s in examples.split()],
              " ".join(base + suffix for suffix in
                       ("IntegerLiteral", "Numeral", "Digit", "Digits",
                        "DigitsAndUnderscores", "DigitOrUnderscore")))
    check("float", [("FloatingPointLiteral", s) for s in
                    "0. 42. .3 0.5 .5e-1F 1.e2 1e+3 08E4d 01_2.3__4E+5_6D 9f".split()],
          "DecimalFloatingPointLiteral ExponentPart ExponentIndicator SignedInteger Sign FloatTypeSuffix")
    check("hex-float", [("FloatingPointLiteral", s) for s in
                        "0x1p2 0X.8P-2d 0x0.p+1 0X1A.bCp2F 0xA__B.0_Fp1_2D".split()],
          "HexadecimalFloatingPointLiteral HexSignificand BinaryExponent BinaryExponentIndicator")

    # Incomplete numerals leave the longest valid token for the parser.
    integer, ident = "IntegerLiteral", "Identifier"
    check("number-boundaries", [
        (integer, "0"), (integer, "9"), (integer, "0"), (ident, "x_1"),
        (integer, "0b10"), (integer, "2"), (integer, "2"), (ident, "__"),
        (integer, "3"), (ident, "E"), ("SUB", "-"),
        (integer, "0xf"), ("DOT", "."), (ident, "A"),
        (integer, "0x3"), (ident, "p"), ("ADD", "+"),
        ("FloatingPointLiteral", "1."), ("FloatingPointLiteral", ".2"),
    ], source="09 0x_1 0b102 2__ 3E- 0xf.A 0x3p+ 1..2")

    chars = ["' '", "'A'", "'é'", "'한'", "'🙂'", "'\n'"]
    chars += ["'\\" + c + "'" for c in "btnfr\"'\\"]
    chars += [r"'\0'", r"'\7'", r"'\77'", r"'\000'", r"'\123'", r"'\277'", r"'\377'"]
    check("characters", [("CharacterLiteral", x) for x in chars],
          "SingleCharacter EscapeSequence OctalEscape ZeroToThree")
    strings = ['""', '"x"', '"한🙂"', '"\nline\n"', r'"\"\\\t\377\400"', '"// /* */"']
    check("strings", [("StringLiteral", x) for x in strings], "StringCharacters StringCharacter")
    check("empty", [], "EOF")
    check("bom", [], "BOM", source="\ufeff")
    check("split-angle", [(ident, "Box"), ("LT", "<"), (ident, "Box"), ("LT", "<"),
                          ("INT", "int"), ("GT", ">"), ("GT", ">"), ("RSHIFT", ">>")],
          source="Box<Box<int> > >>")
    check("spacing", [(ident, "a"), (ident, "b"), (ident, "c"), (ident, "d")],
          "WS LINE_COMMENT", "\ufeff \ta\f//한\rb\nc\r\n\td// end")
    check("comments", [("INT", "int"), (ident, "$x"), ("ASSIGN", "="),
                       (integer, "42"), ("SEMI", ";"), ("StringLiteral", '"/*text*/"')],
          "COMMENT LINE_COMMENT", (FIXTURES / "comments.dum").read_text(encoding="utf-8"))
    check("adjacent", [("Identifier", "x"), ("DEC", "--"), ("ARROW", "->"),
                       ("Identifier", "y"), ("URSHIFT_ASSIGN", ">>>="),
                       ("FloatingPointLiteral", ".5"), ("SEMI", ";"),
                       ("ELLIPSIS", "..."), ("AT", "@"), ("Identifier", "tag")],
          source=(FIXTURES / "adjacent.dum").read_text(encoding="utf-8"))

    for name, source, column, reason in (
        ("empty-char", "''", 0, "expected exactly one character"),
        ("two-chars", "'ab'", 0, "expected exactly one character"),
        ("long-octal", r"'\400'", 0, "expected exactly one character"),
        ("invalid-octal", r"'\8'", 1, "invalid escape sequence"),
        ("unicode-escape", r'"\u0041"', 1, "invalid escape sequence"),
        ("bad-escape", r'"한\q"', 2, "invalid escape sequence"),
        ("open-char", "'한", 0, "unterminated character literal"),
        ("open-string", '"text', 0, "unterminated string"),
        ("open-comment", "a /*/", 2, "unterminated block comment"),
        ("non-ascii-id", "한", 0, "unexpected character"),
        ("embedded-bom", "a\ufeff", 1, "unexpected character"),
        ("vertical-tab", "\v", 0, "unexpected character"),
        ("nul", b"a\x00b", 1, "unexpected character"),
    ):
        reject(name, source, (f"1:{column}", reason))
    for name, data in (
        ("continuation", b"\x80"), ("overlong", b"\xc0\x80"), ("surrogate", b"\xed\xa0\x80"),
        ("truncated", b"\xf0\x9f\x99"), ("above-limit", b"\xf4\x90\x80\x80"),
    ):
        reject(name, b"// " + data, ("1:3", "invalid UTF-8"))
    reject("recovery", "\ufeff/*🙂*/\t#\r\n'xy'\n/*", ("1:6", "unexpected character"),
           ("2:0", "expected exactly one character"), ("3:0", "unterminated block comment"))
    return count, covered
