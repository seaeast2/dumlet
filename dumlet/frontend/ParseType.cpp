#include "../stdafx.h"
#include "Parser.h"
#include "../ASTContext.h"

namespace dumlet
{
    TypeNode* Parser::ParseType()
    {
        const Token& start = Peek();
        auto* node = Make<TypeNode>(ParseTypeValue());
        node->SetToken(start.span);
        return node;
    }

    Type* Parser::ParseTypeValue()
    {
        Depth depth(*this);
        Type* type;
        if (Check(K::LPAREN))
        {
            const Token& start = Advance();
            std::vector<Type*> params;
            if (!Check(K::RPAREN))
            {
                do
                {
                    params.push_back(ParseTypeValue());
                } while (Match(K::COMMA));
            }
            Consume(K::RPAREN, "Expected ')' after function parameter types.");
            Consume(K::ARROW, "Expected '->' before the return type.");
            auto* base = ClosureBase(start, ParseTypeValue(), std::move(params));
            type = Make<GenericType>(base->GetName(), nullptr);
        }
        else
        {
            type = ParseNamedType();
        }

        // A type has only empty brackets. Dimension expressions belong to 'new'.
        while (Check(K::LBRACK) && Check(K::RBRACK, 1))
        {
            Advance();
            Advance();
            auto* array = context_->FindArrayType(type, 0);
            if (!array)
            {
                array = Make<ArrayType>(type);
                context_->AddArrayType(array);
            }
            type = array;
        }
        return type;
    }

    Type* Parser::ParseNamedType()
    {
        switch (Peek().kind)
        {
        case K::BOOL:   Advance(); return context_->GetBoolTy();
        case K::INT:    Advance(); return context_->GetIntTy();
        case K::FLOAT:  Advance(); return context_->GetFloatTy();
        case K::VOID:   Advance(); return context_->GetVoidTy();
        case K::STRING: Advance(); return context_->GetStringTy();
        case K::OBJECT: Advance(); return context_->GetObjectTy();
        default: break;
        }

        const Token& name = Consume(K::Identifier, "Expected a type name.");
        if (name.text == "Type") {
            context_->reflection = true;
            return context_->GetReflectionTy();
        }
        auto* type = Make<GenericType>(name.text, nullptr);
        if (Match(K::LT))
        {
            do
            {
                type->AddTypeVar(ParseTypeValue());
            } while (Match(K::COMMA));
            Consume(K::GT, "Expected '>' after type arguments.");
        }
        return type;
    }

    TypeNode* Parser::ParseCreatedName()
    {
        const Token& start = Peek();
        auto* type = Make<TypeNode>(ParseNamedType());
        type->SetToken(start.span);
        return type;
    }

    ExprListNode* Parser::ParseTypeArguments()
    {
        using ListKind = ExprListNode::EExprListNodeKind;
        const Token& start = Consume(K::LT, "Expected '<' before type arguments.");
        auto* args = Make<ExprListNode>(ListKind::eTypeList);
        args->SetToken(start.span);
        do
        {
            auto* argument = ParseType();
            if (argument->GetType()->IsGenericTy())
                args->SetExprListKind(ListKind::eGenericTypeList);
            args->AddExpr(argument);
        } while (Match(K::COMMA));
        Consume(K::GT, "Expected '>' after type arguments.");
        return args;
    }

    std::vector<GenericType*> Parser::ParseTypeParameters()
    {
        std::vector<GenericType*> params;
        if (Match(K::LT))
        {
            do
            {
                const Token& name = Consume(K::Identifier, "Expected a type parameter name.");
                if (name.text == "Type") Error(name, "cannot redeclare built-in Type");
                Type* bound = Match(K::EXTENDS) ? ParseTypeValue() : nullptr;
                params.push_back(Make<GenericType>(name.text, bound));
            } while (Match(K::COMMA));
            Consume(K::GT, "Expected '>' after type parameters.");
        }
        return params;
    }

    // The resolver represents a function signature by a class with a single func method.
    // Share the same declaration between function types and closure expressions.
    GenericClassDecl* Parser::ClosureBase(const Token& start, Type* result,
                                          std::vector<Type*> parameters)
    {
        const std::string name = context_->GetClosureBaseName(result, parameters);
        if (auto* existing = context_->FindGenericClassDecl(name))
        {
            // Keep the last signature location used by the original debugger
            // without registering the same synthetic class a second time.
            existing->SetToken(start.span);
            existing->set_source_file(GetSourceFile());
            return existing;
        }

        auto* base = Make<GenericClassDecl>();
        base->SetName(name);
        base->SetToken(start.span);
        base->set_source_file(GetSourceFile());

        auto* returnType = Make<TypeNode>(result);
        returnType->SetToken(start.span);
        auto* method = Make<GenericFunctionDecl>(returnType, "func");
        method->SetToken(start.span);
        method->set_source_file(GetSourceFile());
        for (size_t i = 0; i < parameters.size(); ++i)
        {
            auto* type = Make<TypeNode>(parameters[i]);
            type->SetToken(start.span);
            auto* param = Make<VarDecl>(type, "p" + std::to_string(i), nullptr);
            param->SetToken(start.span);
            param->set_source_file(GetSourceFile());
            method->AddParam(param);
        }

        auto* body = Make<BlockNode>();
        auto* ret = Make<ReturnNode>();
        if (result->IsBoolTy())
            ret->SetExpr(Make<BoolLiteralNode>(false));
        else if (result->IsIntTy())
            ret->SetExpr(Make<IntegerLiteralNode>(0));
        else if (result->IsFloatTy())
            ret->SetExpr(Make<FloatLiteralNode>(0.0f));
        else if (result->IsStringTy())
            ret->SetExpr(Make<StringLiteralNode>("\"\""));
        else if (!result->IsVoidTy())
            ret->SetExpr(Make<NullLiteralNode>());
        body->AddStmt(ret);
        method->SetBody(body);
        base->AddMethod(method);
        context_->AddGenericClassDecl(base);
        return base;
    }
}
