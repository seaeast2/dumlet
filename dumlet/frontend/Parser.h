#pragma once

#include "../stdafx.h"
#include "../ASTContext.h"
#include "Diagnostic.h"
#include "TokenCursor.h"
#include "AstBuilder.h"

namespace dumlet {
class FrontendSession;
using K = TokenKind;

class Parser {
public:
    Parser(FrontendSession& session, const SourceFile& file, const std::vector<Token>& tokens);
    void ParseCompilationUnit();

private:
    struct ParseError {};
    bool asyncBody_ = false;
    struct FunctionContext {
        Parser& parser;
        bool outer;
        FunctionContext(Parser& p, bool async) : parser(p), outer(p.asyncBody_) { p.asyncBody_ = async; }
        ~FunctionContext() { parser.asyncBody_ = outer; }
    };
    bool IsAsyncModifier() const;
    // Bound both speculative type recursion and recursive descent. Overlong
    // nesting must fail as a diagnostic, not exhaust the process stack.
    mutable unsigned depth_ = 0;
    struct Depth {
        const Parser& parser;
        explicit Depth(const Parser& p) : parser(p) {
            if (p.depth_ >= 128)
                p.Error(p.Peek(), "nesting limit exceeded");
            ++p.depth_;
        }
        ~Depth() { --parser.depth_; }
    };

    FrontendSession& session_;
    const SourceFile& file_;
    TokenCursor cursor_;
    ASTContext* context_;
    unsigned& closure_count_;
    AstBuilder& builder_;

    template<class T, class... Args> T* Make(Args&&... args) {
        return builder_.Make<T>(std::forward<Args>(args)...);
    }

    std::string GetSourceFile() const { return GetFilename(file_.name); }
    const Token& Peek(size_t offset = 0) const { return cursor_.Peek(offset); }
    const Token& Previous() const { return cursor_.Previous(); }
    const Token& Advance() { return cursor_.Advance(); }
    size_t Position() const { return cursor_.Position(); }
    bool Check(K kind, size_t offset = 0) const { return Peek(offset).kind == kind; }
    bool Match(K kind);
    const Token& Consume(K kind, const char* message);
    [[noreturn]] void Error(const Token& token, const std::string& message) const;
    void Unsupported(const Token& token, const std::string& feature);
    void Synchronize(size_t start, bool inBlock);

    // Lookahead moves a relative offset only. It must never register a type or a declaration.
    bool ScanType(size_t& offset) const;
    bool ScanTypeArguments(size_t& offset) const;
    bool ScanTypeList(size_t& offset, K end) const;
    bool IsLocalDeclaration(bool inFor = false) const;
    bool IsClosure(size_t offset = 0) const;
    mutable std::unordered_map<size_t, size_t> type_ends_;

    BlockNode* ParseBlock();
    BlockNode* ParseBody();
    template<class ScopeNode> void ParseBlockItem(ScopeNode* block);
    StmtNode* ParseStatement();
    ForNode* ParseFor();
    SwitchNode* ParseSwitch();
    ExprNode* ParseParenthesized();
    StmtNode* ParseDelete();

#include "ParseDecl.inc"
#include "ParseExpr.inc"
};
}
