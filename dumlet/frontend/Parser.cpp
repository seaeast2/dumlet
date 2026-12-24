#include "../stdafx.h"
#include "Parser.h"
#include "FrontendSession.h"

namespace dumlet {

Parser::Parser(FrontendSession& session, const SourceFile& file, const std::vector<Token>& tokens)
    : session_(session), file_(file), cursor_(tokens), context_(&session.context_),
      closure_count_(session.closure_count_), builder_(session.builder_) {}

bool Parser::Match(K kind) {
    if (!Check(kind)) return false;
    Advance();
    return true;
}

const Token& Parser::Consume(K kind, const char* message) {
    if (!Check(kind)) Error(Peek(), message);
    return Advance();
}

void Parser::Error(const Token& token, const std::string& message) const {
    const std::string found = token.kind == K::End ? "end of file" : "'" + token.text + "'";
    session_.diagnostics_.Error(token.span, "syntax error: " + message + " (found " + found + ")");
    throw ParseError{};
}

void Parser::Unsupported(const Token& token, const std::string& feature) {
    if (!session_.parse_only_)
        session_.diagnostics_.Error(token.span, "unsupported: " + feature);
}

void Parser::Synchronize(size_t start, bool inBlock) {
    // Leave the enclosing production's delimiter for its caller.
    while (!Check(K::End)) {
        if (inBlock && Check(K::RBRACE)) return;
        if (Position() > start) {
            if (Previous().kind == K::SEMI || Previous().kind == K::RBRACE) return;
            switch (Peek().kind) {
            case K::CLASS: case K::ENUM: case K::INTERFACE: case K::IMPORT:
            case K::IF: case K::WHILE: case K::FOR: case K::DO: case K::SWITCH:
            case K::RETURN: case K::BREAK: case K::CONTINUE: case K::DELETE_KW:
            case K::CASE: case K::DEFAULT: case K::LOCAL: case K::CONST:
            case K::BOOL: case K::INT: case K::FLOAT: case K::STRING: case K::VOID: case K::OBJECT: case K::TYPE:
                return;
            default: break;
            }
        }
        if (Advance().kind == K::SEMI) return;
    }
}

void Parser::ParseCompilationUnit() {
    while (Check(K::IMPORT)) {
        const size_t start = Position();
        Advance();
        try {
            const Token& name = Consume(K::Identifier, "expected a module name");
            Consume(K::SEMI, "expected ';' after import");
            session_.Import(name);
        } catch (const ParseError&) {
            Synchronize(start, false);
        }
    }
    while (!Check(K::End)) {
        if (Match(K::SEMI)) continue;
        const auto start = Position();
        const auto errors = session_.diagnostics_.Count();
        const auto mark = builder_.Save();
        const unsigned closure = closure_count_;
        // Registration is append-only during parsing. A nested closure may have
        // registered its synthetic type before the surrounding function failed.
        const auto vars = context_->GetVarDecls().size();
        const auto funcs = context_->GetGenericFuncDecls().size();
        const auto classes = context_->GetGenericClassDecls().size();
        const auto enums = context_->GetEnumDecls().size();
        const auto enumTypes = context_->GetEnumTypes().size();
        const auto arrays = context_->GetArrayTypes().size();
        const auto functionTypes = context_->GetFuncTypes().size();
        try {
            if (Check(K::IMPORT)) Error(Peek(), "imports must precede declarations");
            ParseGlobal();
            if (Position() == start) Error(Peek(), "expected a declaration");
        } catch (const ParseError&) {
            Synchronize(start, false);
        }
        if (session_.diagnostics_.Count() != errors) {
            context_->GetVarDecls().resize(vars);
            context_->GetGenericFuncDecls().resize(funcs);
            context_->GetGenericClassDecls().resize(classes);
            context_->GetEnumDecls().resize(enums);
            context_->GetEnumTypes().resize(enumTypes);
            context_->GetArrayTypes().resize(arrays);
            context_->GetFuncTypes().resize(functionTypes);
            closure_count_ = closure;
            builder_.Rollback(mark);
        }
    }
}

bool Parser::ScanTypeList(size_t& offset, K end) const {
    size_t next = offset;
    do {
        if (!ScanType(next)) return false;
        if (Check(end, next)) {
            offset = next + 1;
            return true;
        }
    } while (Check(K::COMMA, next++));
    return false;
}

bool Parser::ScanTypeArguments(size_t& offset) const {
    if (!Check(K::LT, offset)) return false;
    size_t next = offset + 1;
    if (!ScanTypeList(next, K::GT)) return false;
    offset = next;
    return true;
}

bool Parser::ScanType(size_t& offset) const {
    Depth depth(*this);
    const auto start = Position() + offset;
    auto known = type_ends_.find(start);
    if (known != type_ends_.end()) {
        if (known->second == start) return false;
        offset = known->second - Position();
        return true;
    }
    // Memoize failed probes as well, including incomplete nested type lists.
    type_ends_[start] = start;
    size_t next = offset + 1;
    switch (Peek(offset).kind) {
    case K::BOOL: case K::INT: case K::FLOAT: case K::VOID: case K::STRING: case K::OBJECT: case K::TYPE:
        break;
    case K::Identifier:
        if (Check(K::LT, next) && !ScanTypeArguments(next)) return false;
        break;
    case K::LPAREN:
        if (Check(K::RPAREN, next)) ++next;
        else if (!ScanTypeList(next, K::RPAREN)) return false;
        if (!Check(K::ARROW, next++)) return false;
        if (!ScanType(next)) return false;
        break;
    default:
        return false;
    }
    while (Check(K::LBRACK, next) && Check(K::RBRACK, next + 1)) next += 2;
    type_ends_[start] = Position() + next;
    offset = next;
    return true;
}

bool Parser::IsAsyncModifier() const {
    size_t next = 1;
    if (!Check(K::Identifier) || Peek().text != "async") return false;
    if (Check(K::LT, next) && !ScanTypeArguments(next)) return false;
    return ScanType(next) && Check(K::Identifier, next) && Check(K::LPAREN, next + 1);
}

bool Parser::IsLocalDeclaration(bool inFor) const {
    if (asyncBody_ && Peek().text == "await") return false;
    size_t next = 0;
    while (Check(K::CONST, next) || Check(K::LOCAL, next)) ++next;
    if (!ScanType(next) || !Check(K::Identifier, next++)) return false;
    return Check(K::SEMI, next) || Check(K::COMMA, next) || Check(K::ASSIGN, next)
        || (inFor && Check(K::COLON, next));
}

bool Parser::IsClosure(size_t offset) const {
    if (!Check(K::LPAREN,offset)) return false;
    size_t next = offset+1;
    if (!Check(K::RPAREN, next)) {
        do {
            while (Check(K::CONST, next) || Check(K::LOCAL, next)) ++next;
            if (!ScanType(next) || !Check(K::Identifier, next++)) return false;
            if (!Check(K::COMMA, next)) break;
            ++next;
        } while (true);
    }
    return Check(K::RPAREN, next++) && Check(K::ARROW, next++)
        && ScanType(next) && Check(K::LBRACE, next);
}
}
