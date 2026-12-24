"""Read the documented productions and recognize positive examples as token streams.

This deliberately checks the *syntax envelope*. Name lookup, contextual keywords,
syntactic predicates and diagnostics still belong to the production compiler.
"""
from ast import literal_eval
from collections import defaultdict
from functools import lru_cache
from pathlib import Path
import re

ROOT = Path(__file__).resolve().parents[2]
GRAMMAR = ROOT / "GRAMMAR.md"
RULE = re.compile(r"^([A-Za-z]\w*)\s*::=", re.M)
ATOM = re.compile(r"""'(?:\\.|[^'\\])*'|~?\[(?:\\.|[^\]\\])*\]|[A-Za-z]\w*|[|()?*+!.]|\S""")
CONTEXTUAL = {"async", "await", "compute", "computeFrames", "Task"}


def productions(text):
    rules = {}
    for block in re.findall(r"```ebnf\s*\n(.*?)```", text, re.S):
        starts = list(RULE.finditer(block))
        if not starts or block[:starts[0].start()].strip():
            raise ValueError(f"expected an EBNF production in {block[:90]}")
        for i, match in enumerate(starts):
            stop = starts[i+1].start() if i+1 < len(starts) else len(block)
            name = match[1]
            parts = ATOM.findall(block[match.end():stop])
            if not parts or name in rules:
                raise ValueError(f"empty or duplicate rule {name}")
            rules[name] = parts
    return rules


def token_kinds():
    header = (ROOT / "dumlet/frontend/Token.h").read_text(encoding="utf8")
    body = re.search(r'enum class TokenKind\s*\{([^}]+)\}', header)[1]
    return {t.strip() for t in body.split(',') if t.strip()} - {'End'}


def check_lexer(rules):
    # Test both directions so adding a reserved word or changing its spelling
    # cannot go unnoticed just because the examples still use the old list.
    root = ROOT / "dumlet/frontend"
    lexer = (root/"Lexer.cpp").read_text(encoding="utf8")
    fixed = set(re.findall(r'FIXED\((\w+),\s*"([^"]+)"\)', lexer))
    documented = {(k, t[1:-1]) for k, parts in rules.items()
                  if k.isupper() or k in ("BooleanLiteral", "NullLiteral")
                  for t in parts if t.startswith("'") and k not in {"BOM", "COMMENT", "LINE_COMMENT"}}
    if not fixed or fixed != documented:
        raise ValueError(f"lexer and EBNF disagree: {sorted(fixed ^ documented)}")
    tokens = token_kinds()
    if not tokens <= rules.keys():
        raise ValueError(f"undocumented tokens: {sorted(tokens - rules.keys())}")
    spellings = {word for _, word in fixed} | CONTEXTUAL
    for name, parts in rules.items():
        for part in parts:
            if part.isidentifier() and part not in rules:
                raise ValueError(f"{name}: undefined rule {part}")
            if name[0].islower() and part.startswith("'") and part[1:-1] not in spellings:
                raise ValueError(f"{name}: unknown terminal {part}")


def lexical_patterns(rules):
    """Translate the regular fragment of the EBNF to token spelling checks."""
    @lru_cache(maxsize=None)
    def pattern(name):
        parts = iter(rules[name])

        def atom(part):
            if part.isidentifier():
                return "(?:" + pattern(part) + ")"
            if part.startswith("'"):
                return re.escape(literal_eval(part))
            if part.startswith("~["):
                return "[^" + part[2:]
            if part == "!":
                return "(?!" + atom(next(parts)) + ")"
            if part.startswith("[") or part in "|()?*+.":
                return part
            raise ValueError(f"{name}: invalid lexical symbol {part!r}")

        return "".join(atom(part) for part in parts)

    return {k: re.compile(pattern(k), re.S) for k in rules if k[0].isupper()}


def check_spelling(tokens, origin):
    _, _, patterns = load()
    for token in tokens:
        name = "EOF" if token["kind"] == "End" else token["kind"]
        if not patterns[name].fullmatch(token["text"]):
            raise AssertionError(f"{origin}: token outside lexical rule {name}: {token!r}")


def expand(symbol, parts, grammar):
    """Replace EBNF groups and repetitions by anonymous productions."""
    stack = [[[]]]
    for part in parts:
        if part == "(":
            stack.append([[]])
        elif part == "|":
            stack[-1].append([])
        elif part == ")":
            choices = stack.pop()
            if not stack or not all(choices):
                raise ValueError(f"{symbol}: unmatched or empty group")
            key = f"@{len(grammar)}"
            grammar[key] = choices
            stack[-1][-1].append(key)
        elif part in ("?", "*", "+"):
            seq = stack[-1][-1]
            if not seq:
                raise ValueError(f"{symbol}: missing expression before {part}")
            item = seq.pop()
            key = f"@{len(grammar)}"
            grammar[key] = {"?": [[], [item]], "*": [[], [item, key]],
                            "+": [[item], [item, key]]}[part]
            seq.append(key)
        elif part.isidentifier() or part.startswith("'"):
            stack[-1][-1].append(part)
        else:
            raise ValueError(f"{symbol}: invalid syntax token {part!r}")
    if len(stack) != 1 or not all(stack[0]):
        raise ValueError(f"{symbol}: incomplete group or alternative")
    grammar[symbol] = stack[0]


@lru_cache(maxsize=1)
def load():
    rules = productions(GRAMMAR.read_text(encoding="utf8"))
    check_lexer(rules)
    syntax = [k for k in rules if k[0].islower()]
    grammar = {}
    for name in syntax:
        expand(name, rules[name], grammar)
    reachable = set()
    todo = ["compilationUnit"]
    while todo:
        name = todo.pop()
        if name not in reachable:
            reachable.add(name)
            todo.extend(t for t in rules[name] if t in rules and t[0].islower())
    if reachable != set(syntax):
        raise ValueError(f"unreachable syntax: {sorted(set(syntax) - reachable)}")
    start = syntax.index("block")
    sections = dict(declarations=set(syntax[:start]), expressions=set(syntax[start:]),
                    lexical=set(rules)-set(syntax))
    return sections, grammar, lexical_patterns(rules)


class NoMatch(AssertionError):
    """A valid token stream falls outside the documented syntax."""


def recognize(tokens, origin):
    """Chart recognition. Items hold the rule, remaining symbols and start."""
    _, grammar, _ = load()
    check_spelling(tokens, origin)
    waiting = [defaultdict(list) for _ in tokens]
    pending = {("start", ("compilationUnit",), 0)}
    for i, token in enumerate([*tokens, None]):
        agenda, seen, nullable, pending = list(pending), set(), set(), set()
        while agenda:
            state = agenda.pop()
            if state in seen:
                continue
            seen.add(state)
            name, rest, start = state
            if not rest:
                if name == "start" and token is None:
                    return
                if start == i:
                    nullable.add(name)
                if start < len(waiting):
                    agenda.extend(waiting[start][name])
                continue
            symbol = rest[0]
            advanced = (name, rest[1:], start)
            if symbol in grammar:
                if i < len(waiting):
                    waiting[i][symbol].append(advanced)
                if symbol in nullable:
                    agenda.append(advanced)
                agenda.extend((symbol, tuple(rhs), i) for rhs in grammar[symbol])
            elif token and (symbol == ("EOF" if token["kind"] == "End" else token["kind"])
                            or symbol == "'" + token["text"] + "'"):
                pending.add(advanced)
        if not pending:
            where = f"{token['line']}:{token['column']} {token['text']!r}" if token else "end"
            raise NoMatch(f"{origin}: no EBNF match at {where}")
