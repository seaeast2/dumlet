#include "Lexer.h"
#include <unordered_map>

namespace dumlet
{
    namespace
    {
        using Kind = TokenKind;
        using Text = std::string_view;

        struct FixedToken
        {
            Kind kind;
            const char* name;
            Text spelling;
        };

        // Keep token display names and spellings together for scanning and dumps.
#define FIXED(kind, spelling) {Kind::kind, #kind, spelling}
        constexpr FixedToken words[] = {
            FIXED(ASSERT, "assert"), FIXED(BOOL, "bool"), FIXED(BREAK, "break"),
            FIXED(BYTE, "byte"), FIXED(CASE, "case"), FIXED(CATCH, "catch"),
            FIXED(CHAR, "char"), FIXED(CLASS, "class"), FIXED(CONST, "const"),
            FIXED(CONTINUE, "continue"), FIXED(DEFAULT, "default"),
            FIXED(DELETE_KW, "delete"), FIXED(DO, "do"), FIXED(DOUBLE, "double"),
            FIXED(ELSE, "else"), FIXED(ENUM, "enum"), FIXED(EXTENDS, "extends"),
            FIXED(FLOAT, "float"), FIXED(FOR, "for"), FIXED(IF, "if"),
            FIXED(GOTO, "goto"), FIXED(IMPLEMENTS, "implements"), FIXED(IMPORT, "import"),
            FIXED(IS, "is"), FIXED(TYPEOF, "typeof"), FIXED(INT, "int"), FIXED(INTERFACE, "interface"),
            FIXED(LONG, "long"), FIXED(LOCAL, "local"), FIXED(NEW, "new"),
            FIXED(OBJECT, "object"), FIXED(OPERATOR, "operator"), FIXED(PACKAGE, "package"),
            FIXED(PRIVATE, "private"), FIXED(PROTECTED, "protected"), FIXED(PUBLIC, "public"),
            FIXED(RETURN, "return"), FIXED(SHORT, "short"), FIXED(STATIC, "static"),
            FIXED(STRING, "string"), FIXED(SWITCH, "switch"),
            FIXED(THIS, "this"), FIXED(TYPE, "type"), FIXED(VOID, "void"), FIXED(VOLATILE, "volatile"),
            FIXED(WHILE, "while"), FIXED(BooleanLiteral, "true"), FIXED(BooleanLiteral, "false"),
            FIXED(NullLiteral, "null")
        };

        // Longer symbols must come before their prefixes, including >>= and >>.
        constexpr FixedToken symbols[] = {
            FIXED(URSHIFT_ASSIGN, ">>>="),
            FIXED(LSHIFT_ASSIGN, "<<="), FIXED(RSHIFT_ASSIGN, ">>="), FIXED(ELLIPSIS, "..."),
            FIXED(ARROW, "->"), FIXED(EQUAL, "=="), FIXED(LE, "<="), FIXED(GE, ">="),
            FIXED(NOTEQUAL, "!="), FIXED(AND, "&&"), FIXED(OR, "||"),
            FIXED(INC, "++"), FIXED(DEC, "--"), FIXED(LSHIFT, "<<"), FIXED(RSHIFT, ">>"),
            FIXED(ADD_ASSIGN, "+="), FIXED(SUB_ASSIGN, "-="), FIXED(MUL_ASSIGN, "*="),
            FIXED(DIV_ASSIGN, "/="), FIXED(AND_ASSIGN, "&="), FIXED(OR_ASSIGN, "|="),
            FIXED(XOR_ASSIGN, "^="), FIXED(MOD_ASSIGN, "%="),
            FIXED(LPAREN, "("), FIXED(RPAREN, ")"), FIXED(LBRACE, "{"), FIXED(RBRACE, "}"),
            FIXED(LBRACK, "["), FIXED(RBRACK, "]"), FIXED(SEMI, ";"), FIXED(COMMA, ","),
            FIXED(DOT, "."), FIXED(ASSIGN, "="), FIXED(GT, ">"), FIXED(LT, "<"),
            FIXED(BANG, "!"), FIXED(TILDE, "~"), FIXED(QUESTION, "?"), FIXED(COLON, ":"),
            FIXED(ADD, "+"), FIXED(SUB, "-"), FIXED(MUL, "*"), FIXED(DIV, "/"),
            FIXED(BITAND, "&"), FIXED(BITOR, "|"), FIXED(CARET, "^"), FIXED(MOD, "%"),
            FIXED(AT, "@")
        };
#undef FIXED

        Kind WordKind(Text word)
        {
            static const auto keywords = [] {
                std::unordered_map<Text, Kind> table;
                for (const auto& entry : words)
                    table.emplace(entry.spelling, entry.kind);
                return table;
            }();
            const auto it = keywords.find(word);
            return it == keywords.end() ? Kind::Identifier : it->second;
        }

        char At(Text input, std::size_t pos)
        {
            return pos < input.size() ? input[pos] : '\0';
        }

        bool Letter(char c)
        {
            return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '$' || c == '_';
        }

        bool Digit(char c, int base = 10)
        {
            if (c >= '0' && c <= '9')
                return c - '0' < base;
            return base == 16 && ((c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'));
        }

        // Remember the last complete digit. Underscores are only valid between digits.
        std::size_t Digits(Text input, std::size_t pos, int base)
        {
            if (!Digit(At(input, pos), base))
                return pos;
            std::size_t end = pos + 1;
            for (++pos; pos < input.size(); ++pos) {
                if (Digit(input[pos], base))
                    end = pos + 1;
                else if (input[pos] != '_')
                    break;
            }
            return end;
        }

        std::size_t Exponent(Text input, std::size_t start, bool hex)
        {
            const char c = At(input, start);
            if (hex ? (c != 'p' && c != 'P') : (c != 'e' && c != 'E'))
                return start;
            auto digits = start + 1;
            if (At(input, digits) == '+' || At(input, digits) == '-')
                ++digits;
            return Digit(At(input, digits)) ? Digits(input, digits, 10) : start;
        }

        bool FloatSuffix(char c)
        {
            return c == 'f' || c == 'F' || c == 'd' || c == 'D';
        }

        Kind ScanNumber(Text input, std::size_t& pos)
        {
            const auto start = pos;
            const char prefix = input[start] == '0' ? At(input, start + 1) : '\0';
            if (prefix == 'x' || prefix == 'X') {
                auto whole = Digits(input, start + 2, 16);
                const bool hasPoint = At(input, whole) == '.';
                auto last = hasPoint ? Digits(input, whole + 1, 16) : whole;
                auto exp = Exponent(input, last, true);
                if ((whole != start + 2 || last > whole + 1) && exp != last) {
                    pos = exp + FloatSuffix(At(input, exp));
                    return Kind::FloatingPointLiteral;
                }
                // Without a binary exponent the dot starts a separate token.
                if (whole != start + 2)
                    pos = whole;
            } else if (prefix == 'b' || prefix == 'B') {
                auto last = Digits(input, start + 2, 2);
                if (last != start + 2)
                    pos = last;
            }

            if (pos == start) {
                // Leading zeros are allowed for decimal floats. Only select the octal
                // alternative after checking for a point, exponent or float suffix.
                const auto whole = Digits(input, start, 10);
                const bool hasPoint = At(input, whole) == '.';
                auto last = hasPoint ? Digits(input, whole + 1, 10) : whole;
                auto exp = Exponent(input, last, false);
                const bool suffix = FloatSuffix(At(input, exp));
                if (hasPoint || exp != last || suffix) {
                    pos = exp + suffix;
                    return Kind::FloatingPointLiteral;
                }
                pos = input[start] == '0' ? Digits(input, start, 8) : whole;
            }

            if (At(input, pos) == 'l' || At(input, pos) == 'L')
                ++pos;
            return Kind::IntegerLiteral;
        }

        // Return zero for overlong encodings, surrogate code points and truncated UTF-8.
        std::size_t Utf8Length(Text input, std::size_t pos)
        {
            const unsigned char lead = input[pos];
            if (lead < 0x80)
                return 1;
            if (lead < 0xC2 || lead > 0xF4)
                return 0;
            const std::size_t width = lead < 0xE0 ? 2 : lead < 0xF0 ? 3 : 4;
            if (width > input.size() - pos)
                return 0;
            for (std::size_t i = 1; i < width; ++i)
                if ((input[pos + i] & 0xC0) != 0x80)
                    return 0;
            const unsigned char next = input[pos + 1];
            if ((lead == 0xE0 && next < 0xA0) || (lead == 0xED && next >= 0xA0) ||
                (lead == 0xF0 && next < 0x90) || (lead == 0xF4 && next >= 0x90))
                return 0;
            return width;
        }

        bool ScanEscape(Text input, std::size_t& pos)
        {
            if (pos == input.size())
                return false;
            const char c = input[pos];
            if (Digit(c, 8)) {
                const int limit = c <= '3' ? 3 : 2;
                for (int n = 0; n < limit && Digit(At(input, pos), 8); ++n)
                    ++pos;
                return true;
            }
            pos += Utf8Length(input, pos);
            return Text("btnfr\"'\\").find(c) != Text::npos;
        }

        bool ScanQuoted(const SourceFile& source, std::size_t& pos, Diagnostics& errors)
        {
            Text input = source.contents;
            const auto start = pos;
            const char quote = input[pos++];
            std::size_t characters = 0;
            bool valid = true;
            while (pos < input.size() && input[pos] != quote) {
                if (input[pos] == '\\') {
                    const auto escape = pos++;
                    if (!ScanEscape(input, pos)) {
                        errors.Error({source, escape, pos}, "lexical error: invalid escape sequence");
                        valid = false;
                    }
                } else {
                    pos += Utf8Length(input, pos);
                }
                ++characters;
            }
            if (pos == input.size()) {
                errors.Error({source, start, pos}, quote == '\'' ?
                    "lexical error: unterminated character literal" : "lexical error: unterminated string");
                return false;
            }
            ++pos;
            if (quote == '\'' && characters != 1) {
                errors.Error({source, start, pos}, "lexical error: expected exactly one character");
                return false;
            }
            return valid;
        }
    }

    const char* TokenKindName(TokenKind kind)
    {
        switch (kind) {
        case Kind::End: return "End";
        case Kind::Identifier: return "Identifier";
        case Kind::IntegerLiteral: return "IntegerLiteral";
        case Kind::FloatingPointLiteral: return "FloatingPointLiteral";
        case Kind::StringLiteral: return "StringLiteral";
        case Kind::CharacterLiteral: return "CharacterLiteral";
        default:
            for (const auto& word : words)
                if (word.kind == kind)
                    return word.name;
            for (const auto& symbol : symbols)
                if (symbol.kind == kind)
                    return symbol.name;
            return "Unknown";
        }
    }

    std::vector<Token> Lexer::Scan()
    {
        const Text input = source_.contents;
        std::vector<Token> tokens;
        std::size_t pos = source_.lineStarts.front();

        // Validate the whole buffer once, including skipped comments. Afterwards
        // advancing by a code point in a quoted literal always makes progress.
        for (auto i = pos; i < input.size();) {
            const auto width = Utf8Length(input, i);
            if (!width) {
                diagnostics_.Error({source_, i, i + 1}, "lexical error: invalid UTF-8");
                pos = input.size();
                break;
            }
            i += width;
        }

        while (pos < input.size()) {
            const auto start = pos;
            const char c = input[pos];
            const char next = At(input, pos + 1);
            Kind kind = Kind::End;
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\f') {
                ++pos;
                continue;
            }
            if (c == '/' && next == '/') {
                pos += 2;
                while (pos < input.size() && input[pos] != '\r' && input[pos] != '\n')
                    ++pos;
                continue;
            }
            if (c == '/' && next == '*') {
                const auto close = input.find("*/", pos + 2);
                if (close == Text::npos) {
                    pos = input.size();
                    diagnostics_.Error({source_, start, pos}, "lexical error: unterminated block comment");
                    break;
                }
                pos = close + 2;
                continue;
            }

            if (Letter(c)) {
                ++pos;
                while (pos < input.size() && (Letter(input[pos]) || Digit(input[pos])))
                    ++pos;
                const auto word = input.substr(start, pos - start);
                if (word == "instanceof")
                    diagnostics_.Error({source_, start, pos}, "replace 'instanceof' with 'is'");
                kind = WordKind(word);
            } else if (Digit(c) || (c == '.' && Digit(next))) {
                kind = ScanNumber(input, pos);
            } else if (c == '"' || c == '\'') {
                if (!ScanQuoted(source_, pos, diagnostics_))
                    continue;
                kind = c == '"' ? Kind::StringLiteral : Kind::CharacterLiteral;
            } else {
                for (const auto& symbol : symbols) {
                    if (c == symbol.spelling.front() &&
                        input.substr(pos, symbol.spelling.size()) == symbol.spelling) {
                        kind = symbol.kind;
                        pos += symbol.spelling.size();
                        break;
                    }
                }
                if (kind == Kind::End) {
                    pos += Utf8Length(input, pos);
                    diagnostics_.Error({source_, start, pos}, "lexical error: unexpected character");
                    continue;
                }
            }
            SourceSpan span(source_, start, pos);
            tokens.push_back({kind, span, span.Text()});
        }

        tokens.push_back({Kind::End, {source_, pos, pos}, {}});
        return tokens;
    }
}
