#include "../stdafx.h"
#include "Parser.h"

namespace dumlet {

template<class ScopeNode>
void Parser::ParseBlockItem(ScopeNode* block) {
    const auto start = Position();
    try {
        if (IsLocalDeclaration()) {
            auto variables = ParseLocalVariables();
            Consume(K::SEMI, "expected ';' after local declaration");
            for (auto* variable : variables) {
                if (variable->GetInitializer()) {
                    auto* expr = variable->TakeInitializer();
                    auto* init = Make<ExprStmtNode>(expr);
                    block->AddStmt(init);
                }
                block->AddVarDecl(variable);
            }
        } else {
            block->AddStmt(ParseStatement());
        }
    } catch (const ParseError&) {
        Synchronize(start, true);
    }
}

BlockNode* Parser::ParseBlock() {
    auto* block = Make<BlockNode>();
    block->SetToken(Consume(K::LBRACE, "expected '{'").span);
    while (!Check(K::RBRACE) && !Check(K::End)) ParseBlockItem(block);
    Consume(K::RBRACE, "expected '}' to close block");
    return block;
}

BlockNode* Parser::ParseBody() {
    if (Check(K::LBRACE)) return ParseBlock();
    auto* body = Make<BlockNode>();
    body->SetToken(Peek().span);
    body->AddStmt(ParseStatement());
    return body;
}

ExprNode* Parser::ParseParenthesized() {
    Consume(K::LPAREN, "expected '(' before condition");
    auto* expr = ParseExpression();
    Consume(K::RPAREN, "expected ')' after condition");
    return expr;
}

StmtNode* Parser::ParseStatement() {
    Depth depth(*this);
    const Token& start = Peek();
    StmtNode* result = nullptr;
    if (Check(K::LBRACE)) return ParseBlock();
    if (Match(K::IF)) {
        auto* cond = ParseParenthesized();
        auto* yes = ParseBody();
        auto* no = Match(K::ELSE) ? ParseBody() : nullptr;
        result = Make<IfNode>(cond, yes, no);
    } else if (Match(K::WHILE)) {
        auto* cond = ParseParenthesized();
        result = Make<WhileNode>(cond, ParseBody());
    } else if (Match(K::DO)) {
        auto* body = ParseBody();
        Consume(K::WHILE, "expected 'while' after do body");
        result = Make<DoWhileNode>(ParseParenthesized(), body);
        Consume(K::SEMI, "expected ';' after do-while");
    } else if (Match(K::FOR)) {
        return ParseFor();
    } else if (Match(K::SWITCH)) {
        result = ParseSwitch();
    } else if (Match(K::RETURN)) {
        result = Make<ReturnNode>(Check(K::SEMI) ? nullptr : ParseExpression());
        Consume(K::SEMI, "expected ';' after return");
    } else if (Match(K::BREAK) || Match(K::CONTINUE)) {
        const auto label = Match(K::Identifier) ? Previous().text : std::string{};
        if (!label.empty()) Unsupported(Previous(), "labeled break or continue");
        Consume(K::SEMI, "expected ';' after jump");
        if (start.kind == K::BREAK) result = Make<BreakNode>(label);
        else result = Make<ContinueNode>(label);
    } else if (Match(K::DELETE_KW)) {
        return ParseDelete();
    } else if (Match(K::SEMI)) {
        result = Make<BlockNode>();
    } else if (Check(K::Identifier) && Check(K::COLON, 1)) {
        Advance();
        Advance();
        result = Make<LabelNode>(LabelNode::ELabelNodeKind::eLabel, start.text, nullptr, ParseStatement());
    } else {
        auto* expr = ParseExpressionOrAssignment();
        Consume(K::SEMI, "expected ';' after expression");
        // ExprStmtNode inherits the expression or assignment operator position.
        return Make<ExprStmtNode>(expr);
    }
    result->SetToken(start.span);
    return result;
}

ForNode* Parser::ParseFor() {
    const Token& keyword = Previous();
    Consume(K::LPAREN, "expected '(' after for");
    auto* loop = Make<ForNode>();
    loop->SetToken(Peek().span);
    if (IsLocalDeclaration(true)) {
        size_t after = 0;
        while (Check(K::CONST, after) || Check(K::LOCAL, after)) ++after;
        ScanType(after);
        const bool enhanced = Check(K::COLON, after + 1);
        for (auto* variable : ParseLocalVariables()) loop->AddInitVarDecl(variable);
        if (enhanced) {
            Consume(K::COLON, "expected ':' in enhanced for");
            loop->SetIterable(ParseExpression());
            Consume(K::RPAREN, "expected ')' after iterable");
            loop->SetBody(ParseBody());
            Unsupported(keyword, "enhanced for");
            return loop;
        }
    } else if (!Check(K::SEMI)) {
        for (auto* expr : ParseExpressionList()->GetExprs()) loop->AddInitExpr(expr);
    }
    Consume(K::SEMI, "expected ';' after for initializer");
    if (!Check(K::SEMI)) loop->SetCond(ParseExpression());
    Consume(K::SEMI, "expected ';' after for condition");
    if (!Check(K::RPAREN)) {
        const auto span = Peek().span;
        auto* update = Make<ExprStmtNode>(ParseExpressionList());
        update->SetToken(span);
        loop->SetInc(update);
    }
    Consume(K::RPAREN, "expected ')' after for clauses");
    loop->SetBody(ParseBody());
    return loop;
}

SwitchNode* Parser::ParseSwitch() {
    using Label = LabelNode::ELabelNodeKind;
    auto* sw = Make<SwitchNode>(ParseParenthesized());
    Consume(K::LBRACE, "expected '{' to open switch");
    while (!Check(K::RBRACE) && !Check(K::End)) {
        const auto start = Position();
        try {
            auto* group = Make<CaseNode>();
            group->SetToken(Peek().span);
            do {
                const Token& labelStart = Peek();
                auto* label = Make<LabelNode>(Label::eCase);
                label->SetToken(labelStart.span);
                if (Match(K::DEFAULT)) {
                    if (sw->GetDefaultCase() || group->IsDefault())
                        Error(labelStart, "duplicate default label in switch");
                    label->SetLabelNodeKind(Label::eDefualt);
                } else {
                    Consume(K::CASE, "expected 'case' or 'default'");
                    // Keep the enumConstantName spelling as well as an
                    // expression for name resolution and case comparison.
                    if (Check(K::Identifier) && Check(K::COLON, 1))
                        label->SetName(Peek().text);
                    label->SetExprName(ParseExpression());
                }
                Consume(K::COLON, "expected ':' after switch label");
                group->AddLabel(label);
            } while (Check(K::CASE) || Check(K::DEFAULT));
            while (!Check(K::CASE) && !Check(K::DEFAULT) && !Check(K::RBRACE) && !Check(K::End))
                ParseBlockItem(group);
            if (group->IsDefault()) {
                group->SetParentNode(sw);
                sw->SetDefaultCase(group);
            } else sw->AddCase(group);
        } catch (const ParseError&) {
            Synchronize(start, true);
        }
    }
    Consume(K::RBRACE, "expected '}' after switch");
    return sw;
}

StmtNode* Parser::ParseDelete() {
    const Token& keyword = Previous();
    auto* destroy = ParseDestroyer();
    Consume(K::SEMI, "expected ';' after delete");
    if (!context_->arc_enabled()) return destroy;

    // Preserve the legacy ARC guard while keeping the delete target independent.
    auto* args = Make<ExprListNode>(ExprListNode::EExprListNodeKind::eArguments);
    args->AddExpr(static_cast<ExprNode*>(destroy->GetExpr()->Clone()));
    auto* count = Make<FuncCallNode>(Make<VariableNode>("refcnt"), args);
    auto* check = Make<BinaryOpNode>(EBinOpKind::eEqual, count, Make<IntegerLiteralNode>(0));
    auto* body = Make<BlockNode>();
    body->AddStmt(destroy);
    auto* guard = Make<IfNode>(check, body, nullptr);
    guard->MarkArcDeleteGuard();
    guard->SetToken(keyword.span);
    return guard;
}

}
