#include "stdafx.h"

#include "ASTContext.h"
#include "LocalResolver.h"
#include "Scope.h"
#include "Sema.h"
#include "TypeEvaluator.h"

#include <algorithm>
#include <set>

using namespace dumlet;

// Shared with the AST printer in Expr.cpp.
std::string BinOpToStr(EBinOpKind op);

namespace
{
	// Include 'this' in the signature to compare members and free functions on
	// the same footing. Return types never participate in overload resolution.
	struct Candidate
	{
		FunctionDecl* function;
		std::vector<int> ranks;
		GenericFunctionDecl* generic = nullptr;
		std::vector<Type*> arguments;
	};

	bool Better(const Candidate& a, const Candidate& b)
	{
		bool better = false;
		for (size_t i = 0; i < a.ranks.size(); ++i)
		{
			if (a.ranks[i] > b.ranks[i])
				return false;
			better |= a.ranks[i] < b.ranks[i];
		}
		return better || (a.ranks == b.ranks && !a.generic && b.generic);
	}

	int ConversionRank(ASTContext* context, Type* parameter, Type* argument, ExprNode* expr)
	{
		if (!parameter || !argument)
			return -1;
		if (expr->GetNodeKind() == EAstNodeKind::eNullLiteralNode)
			return parameter->IsObjectTy() ? 1 : -1;
		if (parameter == argument)
			return 0;
		if (!context->ImplicitTypeCasting(parameter, argument))
			return -1;

		if (parameter->IsClassTy() && argument->IsClassTy())
		{
			auto* target = static_cast<ClassType*>(parameter)->GetClassDecl();
			auto* from = static_cast<ClassType*>(argument)->GetClassDecl();
			int distance = 0;
			for (; from; from = from->GetBaseClass(), ++distance)
				if (from == target)
					return distance;
		}
		return 1;
	}

	std::any ResultClass(FunctionDecl* function)
	{
		auto* type = function->GetReturnTypeNode()->GetType();
		if (type && type->IsClassTy())
		{
			if (auto* cd = static_cast<ClassType*>(type)->GetClassDecl())
				return static_cast<Decl*>(cd);
		}
		return {};
	}
}

bool LocalResolver::IsOperatorName(const std::string& name)
{
	// Regular identifiers such as operatorCount are ordinary functions.
	return name.compare(0, 8, "operator") == 0 && name.size() > 8 &&
		name.find_first_of("+-*/&|^~<>=![", 8) == 8;
}

bool LocalResolver::ValidateOperators()
{
	auto validate = [](const auto& functions, bool member)
	{
		std::set<std::vector<std::string>> seen;
		for (auto* fd : functions)
		{
			const auto name = fd->GetName();
			if (!IsOperatorName(name))
				continue;
			const auto& params = fd->GetParams();
			// Converted methods already have the implicit 'this' parameter.
			const size_t count = params.size() +
				(member && (params.empty() || params.front()->GetName() != "this") ? 1 : 0);
			if (name == "operator[]" && !member)
				throw DumletSemaException(fd->GetToken(), "operator[] must be a member");
			const bool sign = name == "operator+" || name == "operator-";
			if (!(count == 1 && (sign || name == "operator~")) &&
				!(count == 2 && name != "operator~"))
				throw DumletSemaException(fd->GetToken(), "invalid operator arity for " + name);
			if (!fd->GetBody())
				throw DumletSemaException(fd->GetToken(), "operator requires a body: " + name);

			bool hasClass = member;
			std::vector<std::string> signature{ name };
			for (auto* param : params)
			{
				Type* type = param->GetType();
				hasClass |= type->IsClassTy() || type->IsGenericTy();
				signature.push_back(type->IsGenericTy() ?
					static_cast<GenericType*>(type)->GetGenericName() : type->GetName());
			}
			if (!hasClass)
				throw DumletSemaException(fd->GetToken(), "operator requires a class operand: " + name);
			if (!seen.insert(signature).second)
				throw DumletSemaException(fd->GetToken(), "duplicate operator: " + name);
		}
	};

	try
	{
		auto* context = sema_->context_;
		validate(context->GetFuncDecls(), false);
		validate(context->GetGenericFuncDecls(), false);
		for (auto* cd : context->GetClassDecls())
		{
			validate(cd->GetOwnMethods(), true);
			validate(cd->GetOwnGenericMethods(), true);
		}
		for (auto* cd : context->GetGenericClassDecls())
			if (!cd->GetGenericTypeParams().empty())
				validate(cd->GetOwnMethods(), true);
	}
	catch (DumletSemaException& error)
	{
		error.Report();
		return false;
	}
	return true;
}

void LocalResolver::CheckAssignmentTarget(ExprNode* target)
{
	if (target->GetOperatorCall() && target->GetNodeKind() == EAstNodeKind::eArrayRefNode)
		throw DumletSemaException(target->GetToken(), "operator[] result is not assignable");
}

std::any LocalResolver::Visit(BinaryOpNode* node)
{
	Visitor::Visit(node);
	return ResolveOperator(node, "operator" + BinOpToStr(node->GetOp()), { node->GetLHS(), node->GetRHS() });
}

std::any LocalResolver::Visit(UnaryOpNode* node)
{
	Visitor::Visit(node);
	if (node->GetOp() == EBinOpKind::eLogicalNot)
		return {};
	return ResolveOperator(node, "operator" + BinOpToStr(node->GetOp()), { node->GetExpr() });
}

std::any LocalResolver::Visit(OpAssignNode* node)
{
	Visitor::Visit(node);
	CheckAssignmentTarget(node->GetLHS());
	return ResolveOperator(node, "operator" + BinOpToStr(node->GetOp()), { node->GetLHS(), node->GetRHS() });
}

std::any LocalResolver::Visit(SuffixOpNode* node)
{
	Visitor::Visit(node);
	CheckAssignmentTarget(node->GetExpr());
	return {};
}

std::any LocalResolver::ResolveOperator(ExprNode* node, const std::string& name,
	const std::vector<ExprNode*>& operands, FuncCallNode* direct)
{
	if (!direct && !node->GetToken())
		return {}; // Synthetic operations emitted by the compiler stay built-in.

	auto* context = sema_->context_;
	TypeEvaluator evaluator(context);
	std::vector<Type*> types;
	bool hasClass = false;
	for (auto* expr : operands)
	{
		Type* type = evaluator.Evaluate(expr);
		types.push_back(type);
		hasClass |= type && type->IsClassTy();
	}
	if (!hasClass && !direct)
		return {};

	const bool explicitMember = direct && direct->GetFuncExpr()->GetNodeKind() == EAstNodeKind::eMemberRefNode;
	const bool useMembers = !direct || explicitMember;
	const bool useGlobals = !direct || !explicitMember;
	std::vector<Candidate> matches;
	auto consider = [&](FunctionDecl* fd)
	{
		auto& params = fd->GetParams();
		if (params.size() != operands.size())
			return;
		Candidate candidate{ fd };
		for (size_t i = 0; i < params.size(); ++i)
		{
			int rank = ConversionRank(context, params[i]->GetType(), types[i], operands[i]);
			if (rank < 0)
				return;
			candidate.ranks.push_back(rank);
		}
		matches.push_back(std::move(candidate));
	};

	ClassDecl* receiver = nullptr;
	if (useMembers && !types.empty() && types.front() && types.front()->IsClassTy())
	{
		receiver = GetClassDeclFromType(types.front());
		if (receiver)
			for (auto* fd : receiver->GetAllMethods())
				if (fd->GetName() == name)
					consider(fd);
	}
	if (useGlobals)
		for (auto* fd : sema_->top_level_scope_->FindFuncDecls(name))
			consider(fd);

	// Infer type arguments without instantiating losing candidates. A
	// repeated type parameter must deduce to the same type at every use.
	auto considerGeneric = [&](GenericFunctionDecl* decl)
	{
		if (decl->GetName() != name || !hasClass)
			return;
		auto& params = decl->GetParams();
		auto& variables = decl->GetGenericTypeParams();
		auto* owner = decl->GetMotherClass();
		const size_t start = owner ? 1 : 0;
		if (params.size() + start != types.size())
			return;
		Candidate candidate{ nullptr, {}, decl, std::vector<Type*>(variables.size()) };
		if (owner)
		{
			int rank = ConversionRank(context, owner->GetType(), types[0], operands[0]);
			if (rank < 0)
				return;
			candidate.ranks.push_back(rank);
		}
		for (size_t i = start; i < types.size(); ++i)
		{
			Type* param = params[i - start]->GetType();
			if (param->IsGenericTy())
			{
				auto* pattern = static_cast<GenericType*>(param);
				auto it = std::find_if(variables.begin(), variables.end(),
					[&](GenericType* var) { return var->GetName() == pattern->GetName(); });
				if (it != variables.end() && pattern->IsTerminal())
				{
					auto& type = candidate.arguments[it - variables.begin()];
					if ((type && type != types[i]) || operands[i]->GetNodeKind() == EAstNodeKind::eNullLiteralNode)
						return;
					type = types[i];
					param = type;
				}
				else
				{
					const auto typeName = pattern->GetGenericName();
					param = context->FindClassType(typeName);
					if (!param)
						param = context->FindEnumType(typeName);
				}
			}
			int rank = ConversionRank(context, param, types[i], operands[i]);
			if (rank < 0)
				return;
			candidate.ranks.push_back(rank);
		}
		if (std::find(candidate.arguments.begin(), candidate.arguments.end(), nullptr) == candidate.arguments.end())
			matches.push_back(std::move(candidate));
	};
	for (auto* cd = receiver; cd; cd = cd->GetBaseClass())
		for (auto* generic : cd->GetOwnGenericMethods())
			considerGeneric(generic);
	if (useGlobals)
		for (auto* generic : sema_->top_level_scope_->FindGenericFuncDecls(name))
			considerGeneric(generic);

	Candidate* winner = nullptr;
	for (auto& candidate : matches)
	{
		if (std::any_of(matches.begin(), matches.end(),
			[&](const Candidate& other) { return Better(other, candidate); }))
			continue;
		if (winner)
			throw DumletSemaException(node->GetToken(), "ambiguous operator: " + name);
		winner = &candidate;
	}
	if (!winner)
	{
		// Preserve the built-in object identity and null comparisons.
		if (!direct && (name == "operator==" || name == "operator!="))
			return {};
		throw DumletSemaException(node->GetToken(), "no matching operator: " + name);
	}

	auto* best = winner->function;
	if (auto* generic = winner->generic)
	{
		for (auto& entry : operator_instances_)
			if (entry.declaration == generic && entry.arguments == winner->arguments)
				best = entry.function;
		if (!best)
		{
			GenericsInstantiator instantiate(context);
			best = instantiate.Instantiate(generic, winner->arguments);
			if (!best)
				throw DumletSemaException(node->GetToken(), "could not instantiate " + name);
			if (auto* owner = generic->GetMotherClass())
			{
				owner->AddMethod(best);
				best->SetThisPtr(static_cast<ClassType*>(owner->GetType()));
				if (auto* scope = owner->GetScope())
					scope->AddFuncDecl(best);
			}
			else
			{
				context->AddFuncDecl(best);
				sema_->top_level_scope_->AddFuncDecl(best);
			}
			operator_instances_.push_back({ generic, winner->arguments, best });
		}
	}

	if (direct)
		direct->SetFuncDecl(best);
	else
	{
		const bool member = best->GetMotherClass() != nullptr;
		LHSNode* callee = member ? static_cast<LHSNode*>(new MemberRefNode(operands.front(), name))
			: static_cast<LHSNode*>(new VariableNode(name));
		callee->SetFuncCall(true);
		callee->SetToken(node->GetToken());
		auto* args = new ExprListNode(ExprListNode::EExprListNodeKind::eArguments);
		for (size_t i = member ? 1 : 0; i < operands.size(); ++i)
			args->AddExpr(operands[i]);
		auto* call = new FuncCallNode(callee, args);
		call->SetFuncDecl(best);
		call->SetToken(node->GetToken());
		call->SetParentNode(node->GetParentNode());
		node->SetOperatorCall(call);
	}
	return ResultClass(best);
}
