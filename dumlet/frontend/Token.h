#pragma once

#include "SourceManager.h"

namespace dumlet
{
    enum class TokenKind
    {
        End,
        Identifier, IntegerLiteral, FloatingPointLiteral, BooleanLiteral,
        CharacterLiteral, StringLiteral, NullLiteral,

        ASSERT, BOOL, BREAK, BYTE, CASE, CATCH, CHAR, CLASS, CONST, CONTINUE,
        DEFAULT, DELETE_KW, DO, DOUBLE, ELSE, ENUM, EXTENDS, FLOAT, FOR, IF,
        GOTO, IMPLEMENTS, IMPORT, INSTANCEOF, INT, INTERFACE, LONG, LOCAL,
        NEW, OBJECT, OPERATOR, PACKAGE, PRIVATE, PROTECTED, PUBLIC, RETURN,
        SHORT, STATIC, STRING, SUPER, SWITCH, THIS, VOID, VOLATILE, WHILE,

        LPAREN, RPAREN, LBRACE, RBRACE, LBRACK, RBRACK, SEMI, COMMA, DOT,
        ASSIGN, GT, LT, BANG, TILDE, QUESTION, COLON, EQUAL, LE, GE, NOTEQUAL,
        AND, OR, INC, DEC, ADD, SUB, MUL, DIV, BITAND, BITOR, CARET, MOD,
        LSHIFT, RSHIFT, ADD_ASSIGN, SUB_ASSIGN, MUL_ASSIGN, DIV_ASSIGN,
        AND_ASSIGN, OR_ASSIGN, XOR_ASSIGN, MOD_ASSIGN, LSHIFT_ASSIGN,
        RSHIFT_ASSIGN, URSHIFT_ASSIGN, ARROW, AT, ELLIPSIS,
    };

    struct Token
    {
        TokenKind kind = TokenKind::End;
        SourceSpan span;
        std::string text;
    };

    const char* TokenKindName(TokenKind kind);
}
