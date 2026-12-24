"""Render the ANTLR 4 view of the EBNF in GRAMMAR.md and check for drift."""
import argparse
import difflib

import ebnf

G4 = ebnf.ROOT / "dumlet.g4"
HEADER = """grammar dumlet;

// GRAMMAR.md의 EBNF에서 생성한 ANTLR 4 문법이다.
// 갱신 명령은 python3 test/grammar/sync_antlr.py --write
// 시작 규칙은 compilationUnit이다. 실제 컴파일러는 dumlet/frontend/를 사용한다.
// await 판별, 숫자 범위, 중복 default, GetType 재선언과 import 해석은 C++에서 검사한다.
// 각 규칙의 문맥 조건과 대상별 제약은 GRAMMAR.md를 참고한다.
"""
TITLES = {
    "compilationUnit": "파일과 전역 선언",
    "classDeclaration": "클래스, 인터페이스, 열거형",
    "classBodyDeclaration": "멤버, 생성자, 연산자와 클로저",
    "variableDeclarators": "변수와 배열 초기화",
    "type": "타입과 매개변수",
    "block": "블록과 문장",
    "expression": "식과 우선순위 (낮은 순서부터)",
    "typeOfExpression": "기본식, 호출, 생성과 해제",
    "ASSERT": "예약어",
    "IntegerLiteral": "정수",
    "FloatingPointLiteral": "부동소수점 수",
    "BooleanLiteral": "논리값, 문자, 문자열과 null",
    "LPAREN": "구분 기호와 연산자",
    "Identifier": "식별자",
    "WS": "공백, 주석과 파일 시작 표시",
}
NOTES = {
    "compilationUnit": "C++ 렉서는 파일 첫 글자의 BOM만 제거한다. EOF는 ANTLR 내장 토큰이다.",
    "asyncTypeParameters": "async 함수의 타입 매개변수에는 extends를 쓸 수 없다.",
    "blockStatement": "비동기 본문의 await t;는 문맥에 따라 대기식으로 읽는다.",
    "assignmentStatement": "대입은 독립 문장이다. 왼쪽에 값을 쓸 수 있는지는 의미 분석에서 검사한다.",
    "awaitExpression": "await는 현재 비동기 본문에서만 단항 연산자다. 클로저마다 문맥이 새로 시작된다.",
    "castExpression": "단순 이름 뒤의 +와 -는 (x) - y처럼 이항 연산자로 읽는다.",
    "identifierSuffix": "타입 인수만 쓴 함수 참조는 구문 분석까지만 허용된다.",
    "RSHIFT": "중첩 타입의 닫는 꺾쇠는 Box<Box<int> >처럼 띄어 쓴다.",
}


def format_rule(name, parts):
    # Work with EBNF atoms. Literal pipes, parentheses and bracket sets are
    # indivisible, even in lexer rules such as EscapeSequence.
    choices = [""]
    depth = 0
    for atom in parts:
        if atom == "|" and not depth:
            choices.append("")
            continue
        depth += (atom == "(") - (atom == ")")
        if choices[-1] and not choices[-1].endswith("(") and atom not in (")", "?", "*", "+"):
            choices[-1] += " "
        choices[-1] += atom
    line = name + " : " + " | ".join(choices) + ";"
    if len(line) <= 96 and name not in {"selector", "switchLabel", "OctalEscape"}:
        return line
    if name in {"operatorOp", "assignmentOperator"}:
        # Keep long lists of operator spellings compact.
        rows = []
        for choice in choices:
            if rows and len(rows[-1]) + len(choice) <= 79:
                rows[-1] += " | " + choice
            else:
                rows.append(choice)
        choices = rows
    return name + "\n    : " + "\n    | ".join(choices) + "\n    ;"


def render():
    ebnf.load()  # Validate names, reachability and the production lexer's tokens first.
    rules = ebnf.productions(ebnf.GRAMMAR.read_text(encoding="utf-8"))
    tokens = ebnf.token_kinds() | {"BOM", "WS", "COMMENT", "LINE_COMMENT"}
    lines = [HEADER.rstrip()]
    first_lexer_rule = next(name for name in rules if name[0].isupper())
    for name, parts in rules.items():
        if name == first_lexer_rule:
            lines += ["", "// 문맥 키워드도 이름으로 쓸 수 있다. C++ 렉서는 모두 Identifier로 내보낸다.",
                      "identifier : Identifier" + "".join(f" | '{w}'" for w in sorted(ebnf.CONTEXTUAL)) + ";"]
        if name == "EOF":
            if parts != ["!", "."]:
                raise ValueError("expected the end-of-input predicate for EOF")
            continue
        if name in TITLES:
            lines += ["", "// " + TITLES[name], ""]
        if name in NOTES:
            lines.append("// " + NOTES[name])
        if name == "Identifier":
            lines += ["// instanceof는 폐기된 표기다. 이 토큰은 어떤 구문 규칙에서도 허용하지 않는다.",
                      "OBSOLETE_INSTANCEOF : 'instanceof';"]
        if name[0].islower():
            parts = ["identifier" if part == "Identifier" else part for part in parts]
            if name == "compilationUnit":
                parts = ["BOM", "?", *parts]
        elif name == "COMMENT":
            if parts != ["'/*'", "(", "!", "'*/'", ".", ")", "*", "'*/'"]:
                raise ValueError("update the ANTLR translation for COMMENT")
            parts = ["'/*'", ".", "*", "?", "'*/'"]
        elif name not in tokens:
            name = "fragment " + name
        rule = format_rule(name, parts)
        if name in {"WS", "COMMENT", "LINE_COMMENT"}:
            rule = rule[:-1] + " -> skip;"
        if "\n" in rule and lines[-1] and not lines[-1].startswith("//"):
            lines.append("")
        lines.append(rule)
        if "\n" in rule:
            lines.append("")
    return "\n".join(lines).replace("\n\n\n", "\n\n") + "\n"


def check():
    expected = render()
    actual = G4.read_text(encoding="utf-8") if G4.exists() else ""
    if actual != expected:
        diff = difflib.unified_diff(actual.splitlines(), expected.splitlines(),
                                    fromfile="dumlet.g4", tofile="GRAMMAR.md (rendered)", lineterm="")
        raise ValueError("dumlet.g4 is out of sync. Run python3 test/grammar/sync_antlr.py --write\n"
                         + "\n".join(diff)[:1600])


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--write", action="store_true", help="regenerate dumlet.g4 from GRAMMAR.md")
    if parser.parse_args().write:
        G4.write_bytes(render().encode("utf-8"))
    check()
    print("dumlet.g4 matches GRAMMAR.md")
