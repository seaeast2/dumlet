#include "../stdafx.h"
#include "Parser.h"
#include "../ValueEvaluator.h"
#include <climits>
#include <cstdint>

namespace dumlet
{
    void Parser::ParseGlobal()
    {
        if (Match(K::CLASS))
            ParseClass(false);
        else if (Match(K::INTERFACE))
            ParseClass(true);
        else if (Match(K::ENUM))
            ParseEnum();
        else
            ParseMember(nullptr);
    }

    void Parser::ParseClass(bool isInterface)
    {
        const Token& name = Consume(K::Identifier, "Expected a class or interface name.");
        auto* decl = Make<GenericClassDecl>();
        decl->SetName(name.text);
        decl->SetIsInterface(isInterface);
        decl->set_source_file(GetSourceFile());
        for (auto* param : ParseTypeParameters())
            decl->AddGenericTypeParam(param);

        if (!isInterface && Match(K::EXTENDS))
        {
            const Token& start = Peek();
            auto* type = ParseTypeValue();
            if (type->IsGenericTy())
                decl->SetBaseClassTy(static_cast<GenericType*>(type));
            else
                Unsupported(start, "Primitive or array base class");
        }
        if (Match(isInterface ? K::EXTENDS : K::IMPLEMENTS))
        {
            do
            {
                const Token& start = Peek();
                auto* type = ParseTypeValue();
                if (type->IsGenericTy())
                    decl->AddInterfaceTy(static_cast<GenericType*>(type));
                else
                    Unsupported(start, "Primitive or array interface");
            } while (Match(K::COMMA));
        }

        decl->SetToken(Consume(K::LBRACE, "Expected '{' before members.").span);
        while (!Check(K::RBRACE) && !Check(K::End))
        {
            const auto start = Position();
            try
            {
                if (!Match(K::SEMI))
                    ParseMember(decl);
            }
            catch (const ParseError&)
            {
                Synchronize(start, true);
            }
        }
        Consume(K::RBRACE, "Expected '}' after members.");
        context_->AddGenericClassDecl(decl);
    }

    void Parser::ParseEnum()
    {
        const Token& name = Consume(K::Identifier, "Expected an enum name.");
        auto* decl = Make<EnumDecl>(name.text);
        decl->SetToken(name.span);
        decl->set_source_file(GetSourceFile());
        Consume(K::LBRACE, "Expected '{' before enum constants.");
        if (!Check(K::RBRACE))
        {
            // Keep explicit expressions in the tree. Only the next implicit
            // constant needs their integer value.
            int64_t next = 0;
            do
            {
                const Token& key = Consume(K::Identifier, "Expected an enum constant.");
                ExprNode* value;
                if (Match(K::ASSIGN))
                {
                    value = ParseExpression();
                    int number = 0;
                    if (ValueEvaluator().EvaluateInt(value, number) != EResult::eSuccess)
                        Unsupported(key, "Non-constant enum initializer");
                    next = number;
                }
                else
                {
                    if (next > INT_MAX)
                        Unsupported(key, "Enum value outside the integer range");
                    value = Make<IntegerLiteralNode>(static_cast<int>(next));
                    value->SetToken(key.span);
                }
                ++next;
                auto* item = Make<EnumConstantNode>(key.text, value);
                item->SetToken(key.span);
                item->SetParentNode(decl);
                decl->GetEnums().push_back(item);
            } while (Match(K::COMMA));
        }
        Consume(K::RBRACE, "Expected '}' after enum constants.");

        auto* type = Make<EnumType>(name.text);
        type->set_decl(decl);
        auto* node = Make<TypeNode>(type);
        node->SetToken(name.span);
        decl->SetTypeNode(node);
        context_->AddEnumType(type);
        context_->AddEnumDecl(decl);
    }

    ModifierOpt Parser::ParseModifiers(bool allowLocal)
    {
        ModifierOpt modifiers{};
        while (Check(K::CONST) || (allowLocal && Check(K::LOCAL)))
        {
            if (Advance().kind == K::CONST)
                modifiers.const_ = true;
            else
                modifiers.local_ = true;
        }
        return modifiers;
    }

    std::string Parser::ParseOperatorName(SourceSpan& symbol)
    {
        symbol = Peek().span;
        switch (Peek().kind)
        {
        case K::ADD: case K::SUB: case K::MUL: case K::DIV:
        case K::AND: case K::OR: case K::EQUAL: case K::NOTEQUAL:
        case K::ADD_ASSIGN: case K::SUB_ASSIGN: case K::MUL_ASSIGN: case K::DIV_ASSIGN:
        case K::BITAND: case K::BITOR: case K::CARET: case K::TILDE:
        case K::LSHIFT: case K::RSHIFT:
        case K::AND_ASSIGN: case K::OR_ASSIGN: case K::XOR_ASSIGN:
        case K::LSHIFT_ASSIGN: case K::RSHIFT_ASSIGN:
            return "operator" + Advance().text;
        case K::LBRACK:
            Advance();
            symbol.end = Consume(K::RBRACK, "Expected ']' in operator[].").span.end;
            return "operator[]";
        default:
            Error(Peek(), "Expected an overloadable operator.");
        }
    }

    void Parser::ParseMember(GenericClassDecl* owner)
    {
        const bool isInterface = owner && owner->IsInterface();
        const auto modifiers = owner ? ParseModifiers(false) : ModifierOpt{};
        int kernel = 0;
        if (!owner && Match(K::AT)) {
            const auto& attr = Consume(K::Identifier, "expected compute attribute");
            if (attr.text == "compute") kernel = 1;
            else if (attr.text == "computeFrames") kernel = 2;
            else Error(attr, "unknown attribute");
        }
        SourceSpan async;
        if (IsAsyncModifier()) async = Advance().span;
        const auto params = ParseTypeParameters();
        const Token& start = Peek();
        const bool dtor = owner && !isInterface && params.empty() && Match(K::TILDE);
        const bool ctor = !isInterface && (owner || !params.empty()) && !dtor &&
                          Check(K::Identifier) && Check(K::LPAREN, 1);

        TypeNode* result;
        if (ctor || dtor)
        {
            result = Make<TypeNode>(context_->GetVoidTy());
            result->SetToken(Peek().span);
        }
        else
        {
            result = ParseType();
        }

        const Token& name = Peek();
        const bool isOperator = !isInterface && !ctor && !dtor && Match(K::OPERATOR);
        SourceSpan symbol;
        std::string text = isOperator ? ParseOperatorName(symbol)
                                      : Consume(K::Identifier, "Expected a declaration name.").text;
        if (dtor)
            text += ".dtor";

        // Fields and globals share the same prefix as ordinary methods.
        if (!isInterface && !ctor && !dtor && !isOperator && params.empty() && !Check(K::LPAREN))
        {
            auto variables = ParseVariables(result, modifiers, name);
            Consume(K::SEMI, "Expected ';' after variables.");
            for (auto* variable : variables)
            {
                if (owner)
                    owner->AddField(variable);
                else
                    context_->AddVarDecl(variable);
            }
            return;
        }

        auto* method = Make<GenericFunctionDecl>(result, text);
        // Interface methods use the opening parenthesis as their debug position.
        const auto& methodSpan = isInterface ? Peek().span : (params.empty() ? name.span : start.span);
        method->SetToken(isOperator ? symbol : methodSpan);
        method->set_source_file(GetSourceFile());
        method->kernel = kernel;
        method->asyncSpan = async;
        method->SetModifier(modifiers);
        method->SetCtor(ctor);
        method->SetDtor(dtor);
        for (auto* param : params)
            method->AddGenericTypeParam(param);

        if (dtor)
        {
            Consume(K::LPAREN, "Expected '(' after the destructor name.");
            Consume(K::RPAREN, "A destructor takes no parameters.");
        }
        else
        {
            ParseParameters(method);
            if (owner && !ctor && text == "GetType" && method->GetParams().empty())
                Error(name, "GetType() is a built-in instance method");
        }

        if (isInterface)
        {
            Consume(K::SEMI, "Expected ';' after interface method.");
            method->SetInteface(true);
        }
        else if (!ctor && !dtor && Match(K::SEMI))
        {
            method->SetIntrinsic(true);
        }
        else
        {
            FunctionContext scope(*this, bool(async));
            method->SetBody(ParseBlock());
        }

        if (ctor && !owner)
            Unsupported(name, "Global generic constructors");
        if ((ctor || dtor) && owner && name.text != owner->GetName())
            Unsupported(name, "Constructor or destructor name differs from its class");

        if (!owner)
            context_->AddGenericFuncDecl(method);
        else if (dtor)
            owner->AddFrontMethod(method);
        else
            owner->AddMethod(method);
    }

    void Parser::ParseParameters(GenericFunctionDecl* function)
    {
        Consume(K::LPAREN, "Expected '(' before parameters.");
        if (!Check(K::RPAREN))
        {
            do
            {
                auto modifiers = ParseModifiers(true);
                auto* type = ParseType();
                const Token& name = Consume(K::Identifier, "Expected a parameter name.");
                auto* param = Make<VarDecl>(type, name.text, nullptr);
                param->SetToken(name.span);
                param->set_source_file(GetSourceFile());
                param->SetModifier(modifiers);
                function->AddParam(param);
            } while (Match(K::COMMA));
        }
        Consume(K::RPAREN, "Expected ')' after parameters.");
    }

    std::vector<VarDecl*> Parser::ParseLocalVariables()
    {
        const auto modifiers = ParseModifiers(true);
        auto* type = ParseType();
        const Token& first = Consume(K::Identifier, "Expected a local variable name.");
        return ParseVariables(type, modifiers, first);
    }

    std::vector<VarDecl*> Parser::ParseVariables(TypeNode* type, ModifierOpt modifiers, const Token& first)
    {
        std::vector<VarDecl*> variables;
        const Token* name = &first;
        for (;;)
        {
            ExprNode* init = nullptr;
            if (Match(K::ASSIGN))
            {
                if (Check(K::LBRACE))
                {
                    const Token& equals = Previous();
                    init = Make<NewOpNode>(nullptr, ParseArrayInitializer());
                    init->SetToken(equals.span);
                }
                else
                {
                    init = ParseExpression();
                }
            }

            auto* variable = Make<VarDecl>(type, name->text, init);
            variable->SetToken(name->span);
            variable->set_source_file(GetSourceFile());
            variable->SetModifier(modifiers);
            variables.push_back(variable);
            if (!Match(K::COMMA))
                return variables;

            name = &Consume(K::Identifier, "Expected a variable name after ','.");
            // Each declarator owns its TypeNode. The underlying type is shared.
            auto* copy = Make<TypeNode>(type->GetType());
            copy->SetToken(type->GetToken());
            type = copy;
        }
    }

    ExprListNode* Parser::ParseArrayInitializer()
    {
        Depth depth(*this);
        const Token& start = Consume(K::LBRACE, "Expected '{' before array elements.");
        auto* items = Make<ExprListNode>(ExprListNode::EExprListNodeKind::eArrayInitializer);
        items->SetToken(start.span);
        while (!Check(K::RBRACE))
        {
            items->AddExpr(Check(K::LBRACE) ? ParseArrayInitializer() : ParseExpression());
            if (!Match(K::COMMA))
                break;
        }
        Consume(K::RBRACE, "Expected '}' after array elements.");
        return items;
    }

    ExprNode* Parser::ParseClosure()
    {
        const Token& start = Peek();
        auto* method = Make<GenericFunctionDecl>(nullptr, "func");
        if (Check(K::Identifier) && Peek().text == "async") method->asyncSpan = Advance().span;
        method->SetToken(start.span);
        method->set_source_file(GetSourceFile());
        ParseParameters(method);
        Consume(K::ARROW, "Expected '->' before the closure return type.");
        auto* result = ParseType();
        method->SetReturnTypeNode(result);
        FunctionContext scope(*this, method->IsAsync());
        method->SetBody(ParseBlock());

        auto* base = ClosureBase(start, result->GetType(), method->GetParamTypes());
        if (method->IsAsync()) {
            // The virtual stub for an async closure must share the factory
            // signature and the body result type of each implementation.
            auto* task = dynamic_cast<GenericType*>(result->GetType());
            if (!task || task->GetName() != "Task")
                Error(start, "ASYNC_DECL: an async closure returns Task");
            auto* stub = base->GetOwnMethods().front();
            stub->asyncSpan = start.span;
            auto* type = task->GetTypeVars().empty() ? context_->GetVoidTy() : task->GetTypeVars().front();
            auto* body = Make<BlockNode>();
            auto* ret = Make<ReturnNode>();
            if (type->IsIntTy()) ret->SetExpr(Make<IntegerLiteralNode>(0));
            else if (type->IsBoolTy()) ret->SetExpr(Make<BoolLiteralNode>(false));
            else if (type->IsFloatTy()) ret->SetExpr(Make<FloatLiteralNode>(0.0f));
            else if (type->IsStringTy()) ret->SetExpr(Make<StringLiteralNode>("\"\""));
            else if (!type->IsVoidTy()) ret->SetExpr(Make<NullLiteralNode>());
            body->AddStmt(ret);
            stub->SetBody(body);
        }
        auto* derived = Make<GenericClassDecl>();
        derived->SetName("Closure." + std::to_string(closure_count_++));
        derived->SetToken(start.span);
        derived->set_source_file(GetSourceFile());
        derived->SetBaseClassTy(Make<GenericType>(base->GetName(), nullptr));
        derived->AddMethod(method);
        context_->AddGenericClassDecl(derived);

        auto* closure = Make<ClosureNode>();
        closure->SetClosureGenericClassDecl(derived);
        closure->SetToken(start.span);
        return closure;
    }
}
