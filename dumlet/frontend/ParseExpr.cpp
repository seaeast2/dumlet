#include "../stdafx.h"
#include "Parser.h"

#include <algorithm>
#include <charconv>
#include <cstdint>

namespace dumlet {

namespace {

using Op = EBinOpKind;
using ListKind = ExprListNode::EExprListNodeKind;

Op AssignmentOp(TokenKind kind)
{
    switch (kind) {
    case K::ASSIGN:        return Op::eAssign;
    case K::ADD_ASSIGN:    return Op::ePlusAssign;
    case K::SUB_ASSIGN:    return Op::eMinusAssign;
    case K::MUL_ASSIGN:    return Op::eMulAssign;
    case K::DIV_ASSIGN:    return Op::eDivAssign;
    case K::MOD_ASSIGN:    return Op::eModAssign;
    case K::AND_ASSIGN:    return Op::eBitAndAssign;
    case K::OR_ASSIGN:     return Op::eBitOrAssign;
    case K::XOR_ASSIGN:    return Op::eBitXorAssign;
    case K::LSHIFT_ASSIGN: return Op::eBitLShiftAssign;
    case K::RSHIFT_ASSIGN: return Op::eBitRShiftAssign;
    default:               return Op::eNone;
    }
}

// The lexer already validated the placement of separators and suffixes.
// Keep the original spelling on the token for diagnostics.
std::string NumericDigits(const std::string& text)
{
    std::string digits;
    digits.reserve(text.size());
    for (char c : text)
        if (c != '_')
            digits.push_back(c);
    return digits;
}

bool CanStartOperand(TokenKind kind)
{
    switch (kind) {
    case K::Identifier:
    case K::TYPEOF:
    case K::OPERATOR:
    case K::THIS:
    case K::NEW:
    case K::BANG:
    case K::TILDE:
    case K::IntegerLiteral:
    case K::FloatingPointLiteral:
    case K::CharacterLiteral:
    case K::StringLiteral:
    case K::BooleanLiteral:
    case K::NullLiteral:
        return true;
    default:
        return false;
    }
}

} // namespace

ExprNode* Parser::ParseExpression()
{
    return ParseExpressionImpl(false);
}

ExprNode* Parser::ParseExpressionOrAssignment()
{
    return ParseExpressionImpl(true);
}

ExprNode* Parser::ParseExpressionImpl(bool allowAssignment)
{
    if ((Check(K::LPAREN) && IsClosure()) || (Peek().text == "async" && IsClosure(1)))
        return ParseClosure();

    // assignmentStatement takes a conditionalExpression on its left, and a
    // non-assignment expression on its right. Do not parse the lhs twice.
    auto* lhs = ParseConditional();
    const auto op = AssignmentOp(Peek().kind);
    if (!allowAssignment || op == Op::eNone)
        return lhs;

    const auto& token = Advance();
    auto* rhs = ParseExpression();
    ExprNode* node;
    if (op == Op::eAssign)
        node = Make<AssignNode>(lhs, rhs);
    else
        node = Make<OpAssignNode>(op, lhs, rhs);
    node->SetToken(token.span);
    return node;
}

ExprListNode* Parser::ParseExpressionList()
{
    auto* list = Make<ExprListNode>(ListKind::eNone);
    list->SetToken(Peek().span);
    do {
        list->AddExpr(ParseExpression());
    } while (Match(K::COMMA));
    return list;
}

ExprListNode* Parser::ParseArguments()
{
    const auto& open = Consume(K::LPAREN, "Expected '(' before arguments.");
    if (Match(K::RPAREN)) {
        auto* empty = Make<ExprListNode>(ListKind::eArguments);
        empty->SetToken(open.span);
        return empty;
    }
    auto* list = ParseExpressionList();
    Consume(K::RPAREN, "Expected ')' after arguments.");
    list->SetExprListKind(ListKind::eArguments);
    return list;
}

ExprNode* Parser::ParseConditional()
{
    Depth depth(*this);
    const auto& start = Peek();
    auto* condition = ParseLogicalOr();
    if (!Match(K::QUESTION))
        return condition;

    auto* thenExpr = ParseExpression();
    Consume(K::COLON, "Expected ':' after the true branch.");
    auto* elseExpr = ParseConditional();
    auto* node = Make<CondExprNode>(condition, thenExpr, elseExpr);
    node->SetToken(start.span);
    return node;
}

ExprNode* Parser::ParseBinary(OperandParser next, std::initializer_list<std::pair<K, Op>> operators)
{
    auto* lhs = (this->*next)();
    for (;;) {
        const auto& token = Peek();
        const auto op = std::find_if(operators.begin(), operators.end(),
            [&](const auto& entry) { return entry.first == token.kind; });
        if (op == operators.end())
            return lhs;

        Advance();
        auto* rhs = (this->*next)();
        lhs = Make<BinaryOpNode>(op->second, lhs, rhs);
        lhs->SetToken(token.span);
    }
}

ExprNode* Parser::ParseLogicalOr()
{
    return ParseBinary(&Parser::ParseLogicalAnd, {{K::OR, Op::eLogicalOr}});
}

ExprNode* Parser::ParseLogicalAnd()
{
    return ParseBinary(&Parser::ParseBitOr, {{K::AND, Op::eLogicalAnd}});
}

ExprNode* Parser::ParseBitOr()
{
    return ParseBinary(&Parser::ParseBitXor, {{K::BITOR, Op::eBitOr}});
}

ExprNode* Parser::ParseBitXor()
{
    return ParseBinary(&Parser::ParseBitAnd, {{K::CARET, Op::eBitXor}});
}

ExprNode* Parser::ParseBitAnd()
{
    return ParseBinary(&Parser::ParseEquality, {{K::BITAND, Op::eBitAnd}});
}

ExprNode* Parser::ParseEquality()
{
    return ParseBinary(&Parser::ParseIs, {{K::EQUAL, Op::eEqual}, {K::NOTEQUAL, Op::eNotEqual}});
}

ExprNode* Parser::ParseIs()
{
    auto* expr = ParseRelational();
    if (!Match(K::IS))
        return expr;

    const auto& op = Previous();
    auto* type = ParseType();
    auto* node = Make<IsNode>(expr, type);
    node->SetToken(op.span);
    context_->reflection = true;
    return node;
}

ExprNode* Parser::ParseRelational()
{
    return ParseBinary(&Parser::ParseShift,
        {{K::LT, Op::eLT}, {K::LE, Op::eLE}, {K::GT, Op::eGT}, {K::GE, Op::eGE}});
}

ExprNode* Parser::ParseShift()
{
    return ParseBinary(&Parser::ParseAdditive, {{K::LSHIFT, Op::eBitLShift}, {K::RSHIFT, Op::eBitRShift}});
}

ExprNode* Parser::ParseAdditive()
{
    return ParseBinary(&Parser::ParseMultiplicative, {{K::ADD, Op::ePlus}, {K::SUB, Op::eMinus}});
}

ExprNode* Parser::ParseMultiplicative()
{
    return ParseBinary(&Parser::ParseUnary, {{K::MUL, Op::eMul}, {K::DIV, Op::eDiv}, {K::MOD, Op::eMod}});
}

bool Parser::IsCast() const
{
    // A complete type followed by another operand indicates a cast. A bare
    // name followed by + or - is ambiguous: read (x)-y as subtraction, and
    // use (T)(-y) for a cast. Primitive types cannot be variable names.
    size_t offset = 1;
    if (!ScanType(offset) || !Check(K::RPAREN, offset))
        return false;
    const auto next = Peek(offset + 1).kind;
    if (next == K::ADD || next == K::SUB)
        return offset != 2 || !Check(K::Identifier, 1);
    return next == K::LPAREN || CanStartOperand(next);
}

ExprNode* Parser::ParseCast()
{
    const auto& start = Consume(K::LPAREN, "Expected '(' before cast type.");
    auto* type = ParseType();
    Consume(K::RPAREN, "Expected ')' after cast type.");
    auto* operand = ParseUnary();
    auto* cast = Make<CastNode>(type, operand);
    cast->SetToken(start.span);
    return cast;
}

ExprNode* Parser::ParseUnary()
{
    Depth depth(*this);
    if (Check(K::Identifier) && Peek().text == "await") {
        if (asyncBody_) {
            auto span = Advance().span;
            auto* expr = Make<AwaitNode>(ParseUnary());
            expr->SetToken(span);
            return expr;
        }
        if (Check(K::Identifier, 1) && Check(K::LPAREN, 2))
            Error(Peek(), "ASYNC_CONTEXT: await requires an async function");
    }
    Op op;
    switch (Peek().kind) {
    case K::ADD:    op = Op::ePlus;       break;
    case K::SUB:    op = Op::eMinus;      break;
    case K::BANG:   op = Op::eLogicalNot; break;
    case K::TILDE:  op = Op::eBitNot;     break;
    case K::LPAREN: return IsCast() ? ParseCast() : ParsePostfix();
    default:        return ParsePostfix();
    }
    Advance();
    const auto& start = Peek(); // Preserve the existing operand anchor.
    // The magnitude of INT32_MIN cannot stand alone as a decimal int.
    if (op == Op::eMinus && Check(K::IntegerLiteral)) {
        const auto digits = NumericDigits(start.text);
        if (digits == "2147483648" || digits == "2147483648L" || digits == "2147483648l") {
            auto* minimum = Make<IntegerLiteralNode>(INT32_MIN);
            minimum->SetToken(Advance().span);
            return minimum;
        }
    }
    auto* expr = ParseUnary();
    auto* node = Make<UnaryOpNode>(op, expr);
    node->SetToken(start.span);
    return node;
}

ExprNode* Parser::ParsePostfix()
{
    auto* expr = ParseSelectors(ParsePrimary());
    if (Match(K::INC) || Match(K::DEC)) {
        const auto& suffix = Previous();
        auto op = suffix.kind == K::INC ? Op::eUnaryAdd : Op::eUnarySub;
        expr = Make<SuffixOpNode>(op, expr);
        expr->SetToken(suffix.span);
    }
    return expr;
}

ExprNode* Parser::ParsePrimary()
{
    if (Match(K::TYPEOF)) {
        const auto start = Previous().span;
        Consume(K::LPAREN, "expected '(' after typeof");
        auto* node = Make<TypeOfNode>(ParseType());
        node->SetToken(start);
        Consume(K::RPAREN, "expected ')' after type");
        context_->reflection = true;
        return node;
    }
    if (Match(K::LPAREN)) {
        auto* expr = ParseExpression();
        Consume(K::RPAREN, "Expected ')' after grouped expression.");
        return expr;
    }
    if (Match(K::OPERATOR)) {
        SourceSpan symbol;
        auto* variable = Make<VariableNode>(ParseOperatorName(symbol));
        variable->SetToken(symbol);
        return ParseInvocation(variable);
    }
    if (Match(K::THIS)) {
        auto* self = Make<VariableNode>("this");
        self->SetThis(true);
        self->SetToken(Previous().span);
        return self;
    }
    if (Match(K::NEW))
        return ParseCreator();
    if (!Match(K::Identifier))
        return ParseLiteral();

    const auto& name = Previous();
    auto* variable = Make<VariableNode>(name.text);
    variable->SetToken(name.span);
    if (auto* arguments = ParseExplicitTypeArgs())
        variable->SetExplicitTypeArgs(arguments);
    if (Check(K::LPAREN))
        return ParseInvocation(variable);
    // The optional first index and all further indexes share selector syntax.
    return variable;
}

ExprListNode* Parser::ParseExplicitTypeArgs()
{
    size_t offset = 0;
    if (!Check(K::LT) || !ScanTypeArguments(offset))
        return nullptr;

    // In a < b > c the name c starts another operand, so both angle
    // brackets must remain available to the relational parser.
    if (CanStartOperand(Peek(offset).kind))
        return nullptr;
    const auto& start = Peek();
    auto* arguments = ParseTypeArguments();
    if (!Check(K::LPAREN))
        Unsupported(start, "Explicit type arguments require a function call.");
    return arguments;
}

ExprNode* Parser::ParseInvocation(ExprNode* callee)
{
    const auto& open = Peek();
    auto* args = ParseArguments();
    auto* call = Make<FuncCallNode>(callee, args);
    call->SetToken(open.span);
    if (callee->GetNodeKind() == EAstNodeKind::eMemberRefNode)
        static_cast<MemberRefNode*>(callee)->SetChildExpr(call);
    return call;
}

ExprNode* Parser::ParseSelectors(ExprNode* expr)
{
    // A call is legal after a name, never after a bare ')' or ']'.
    while (Check(K::DOT) || Check(K::LBRACK)) {
        const bool self = expr->GetNodeKind() == EAstNodeKind::eVariableNode &&
            static_cast<VariableNode*>(expr)->GetName() == "this";
        if (Match(K::LBRACK)) {
            if (self)
                Unsupported(Previous(), "Indexing 'this' is not supported.");
            const auto& start = Peek();
            auto* index = ParseExpression();
            Consume(K::RBRACK, "Expected ']' after array index.");
            expr = Make<ArrayRefNode>(expr, index);
            expr->SetToken(start.span);
            continue;
        }

        Advance(); // '.'
        auto nameSpan = Peek().span;
        const bool op = Match(K::OPERATOR);
        const auto text = op ? ParseOperatorName(nameSpan)
                             : Consume(K::Identifier, "Expected a member name after '.'.").text;
        auto* arguments = op ? nullptr : ParseExplicitTypeArgs();
        if (self && !op && !Check(K::LPAREN) && !arguments) {
            // The resolver represents an explicit this.field as a variable
            // with its this flag set. Method calls retain the receiver.
            static_cast<VariableNode*>(expr)->SetName(text);
            continue;
        }
        auto* member = Make<MemberRefNode>(expr, text);
        if (expr->GetNodeKind() == EAstNodeKind::eMemberRefNode)
            static_cast<MemberRefNode*>(expr)->SetChildExpr(member);
        member->SetToken(nameSpan);
        if (arguments)
            member->SetExplicitTypeArgs(arguments);
        expr = (op || Check(K::LPAREN)) ? ParseInvocation(member) : member;
    }
    return expr;
}

DeleteOpNode* Parser::ParseDestroyer()
{
    const auto& name = Consume(K::Identifier, "Expected an identifier after 'delete'.");
    auto* variable = Make<VariableNode>(name.text);
    variable->SetToken(name.span);
    auto* target = ParseSelectors(variable);
    auto* node = Make<DeleteOpNode>(target);
    node->SetToken(name.span);
    return node;
}

ExprNode* Parser::ParseCreator()
{
    auto* type = ParseCreatedName();
    const auto& start = Peek();
    ExprNode* init = nullptr;
    if (Check(K::LPAREN)) {
        init = ParseArguments();
    } else {
        // All dimensions must either have lengths or be empty and followed
        // by an initializer. The first length belongs to the innermost type
        // in the existing dumlet ArrayType chain.
        Consume(K::LBRACK, "Expected constructor arguments or array dimensions after type.");
        const bool initialized = Check(K::RBRACK);
        Type* array = type->GetType();
        do {
            auto* next = Make<ArrayType>(array);
            if (!initialized)
                next->SetLengthExpr(ParseExpression());
            Consume(K::RBRACK, "Expected ']' in array creation.");
            array = next;
        } while (Match(K::LBRACK));
        if (initialized)
            init = ParseArrayInitializer();
        static_cast<ArrayType*>(array)->UpdateSizeAndName();
        type->SetType(array);
        type->SetToken(start.span);
    }
    auto* node = Make<NewOpNode>(type, init);
    node->SetToken(start.span);
    return node;
}

ExprNode* Parser::ParseLiteral()
{
    const auto& token = Peek();
    ExprNode* literal;
    switch (token.kind) {
    case K::IntegerLiteral: {
        auto digits = NumericDigits(token.text);
        if (digits.back() == 'L' || digits.back() == 'l')
            digits.pop_back();

        int base = 10;
        const char* first = digits.data();
        const char* last = first + digits.size();
        if (digits.size() > 1 && digits[0] == '0') {
            switch (digits[1]) {
            case 'x': case 'X': base = 16; first += 2; break;
            case 'b': case 'B': base = 2;  first += 2; break;
            default:            base = 8;              break;
            }
        }

        // Non-decimal literals may specify the full 32-bit bit pattern.
        uint32_t value = 0;
        auto parsed = std::from_chars(first, last, value, base);
        if (parsed.ec != std::errc{} || parsed.ptr != last || (base == 10 && value > INT32_MAX))
            Error(token, "Integer literal is out of range for a 32-bit int.");
        literal = Make<IntegerLiteralNode>(static_cast<int32_t>(value));
        break;
    }
    case K::FloatingPointLiteral: {
        auto digits = NumericDigits(token.text);
        switch (digits.back()) {
        case 'f': case 'F': case 'd': case 'D': digits.pop_back(); break;
        }
        const char* first = digits.data();
        const char* last = first + digits.size();
        auto format = std::chars_format::general;
        if (digits.size() > 2 && digits[0] == '0' && (digits[1] == 'x' || digits[1] == 'X')) {
            first += 2; // from_chars(hex) accepts the significand without 0x.
            format = std::chars_format::hex;
        }
        float value = 0;
        auto parsed = std::from_chars(first, last, value, format);
        if (parsed.ec != std::errc{} || parsed.ptr != last)
            Error(token, "Floating-point literal is out of range.");
        literal = Make<FloatLiteralNode>(value);
        break;
    }
    case K::BooleanLiteral:
        literal = Make<BoolLiteralNode>(token.text == "true");
        break;
    case K::CharacterLiteral:
    case K::StringLiteral:
        literal = Make<StringLiteralNode>(token.text);
        break;
    case K::NullLiteral:
        literal = Make<NullLiteralNode>();
        break;
    default:
        Error(token, "Expected an expression.");
    }

    literal->SetToken(token.span);
    Advance();
    return literal;
}

} // namespace dumlet
