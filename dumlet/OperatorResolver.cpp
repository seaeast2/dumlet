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

	// Overrides may rename type parameters, including inside e.g. Box<T>.
	std::string ParameterKey(Type* type, const std::vector<GenericType*>& variables)
	{
		if (!type->IsGenericTy()) return type->GetName();
		auto* pattern = static_cast<GenericType*>(type);
		if (pattern->IsTerminal())
		{
			for (size_t i = 0; i < variables.size(); ++i)
				if (variables[i]->GetName() == pattern->GetName())
					return "#" + std::to_string(i);
			return pattern->GetName();
		}
		std::string key = pattern->GetName() + "<";
		for (Type* part : pattern->GetTypeVars())
			key += ParameterKey(part, variables) + ",";
		return key + ">";
	}

	// Resolve a formal type against an actual argument without instantiating
	// a function. For Box<T>, use the type tree preserved by Generics.cpp.
	Type* MatchParameter(ASTContext* context, Candidate& candidate, Type* param, Type* actual)
	{
		if (!param->IsGenericTy() || !actual)
			return param;
		auto* pattern = static_cast<GenericType*>(param);
		auto& variables = candidate.generic->GetGenericTypeParams();
		if (pattern->IsTerminal())
		{
			for (size_t i = 0; i < variables.size(); ++i)
			{
				if (variables[i]->GetName() != pattern->GetName()) continue;
				auto& type = candidate.arguments[i];
				if (type && type != actual) return nullptr;
				type = actual;
				return type;
			}
		}
		const auto name = pattern->GetGenericName();
		if (auto* concrete = context->FindClassType(name)) return concrete;
		if (auto* concrete = context->FindEnumType(name)) return concrete;
		auto* origin = dynamic_cast<GenericType*>(actual->GetGenericOriginTy());
		if (!origin || origin->GetName() != pattern->GetName() ||
			origin->GetTypeVars().size() != pattern->GetTypeVars().size())
			return nullptr;
		for (size_t i = 0; i < origin->GetTypeVars().size(); ++i)
		{
			auto* inner = origin->GetTypeVars()[i];
			if (auto* nested = dynamic_cast<GenericType*>(inner))
			{
				inner = context->FindClassType(nested->GetGenericName());
				if (!inner) inner = context->FindEnumType(nested->GetGenericName());
			}
			if (!inner || MatchParameter(context, candidate, pattern->GetTypeVars()[i], inner) != inner)
				return nullptr;
		}
		return actual;
	}

	// Infer type arguments without instantiating losing candidates. A
	// repeated type parameter must deduce to the same type at every use.
	void ConsiderGeneric(ASTContext* context, GenericFunctionDecl* decl,
		const std::vector<Type*>& types, const std::vector<ExprNode*>& operands,
		std::vector<Candidate>& matches, bool includeReceiver, ExprListNode* explicitArgs = nullptr)
	{
		auto& params = decl->GetParams();
		auto& variables = decl->GetGenericTypeParams();
		auto* owner = includeReceiver ? decl->GetMotherClass() : nullptr;
		const size_t start = owner ? 1 : 0;
		if (params.size() + start != types.size())
			return;
		Candidate candidate{ nullptr, {}, decl, std::vector<Type*>(variables.size()) };
		if (explicitArgs)
		{
			if (explicitArgs->GetExprs().size() != variables.size())
				return;
			for (size_t i = 0; i < variables.size(); ++i)
				candidate.arguments[i] = static_cast<TypeNode*>(explicitArgs->GetExprs()[i])->GetType();
		}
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
			if (explicitArgs && param->IsGenericTy())
			{
				// Resolve even a return-only parameter from the explicit list.
				// Substitute only into a copy while ranking overloads.
				TypeReplacer substitutions(context);
				substitutions.SetTypeParamsArgsPair(variables, candidate.arguments);
				auto* copy = static_cast<GenericType*>(param)->Clone();
				param = substitutions.ReplaceType(copy);
				if (!param)
				{
					const auto name = copy->GetGenericName();
					delete copy;
					param = context->FindClassType(name);
					if (!param) param = context->FindEnumType(name);
				}
			}
			else if (param->IsGenericTy() && operands[i]->GetNodeKind() == EAstNodeKind::eNullLiteralNode)
			{
				// null may match a known reference type, but cannot infer a type variable.
				param = context->FindClassType(static_cast<GenericType*>(param)->GetGenericName());
			}
			else
				param = MatchParameter(context, candidate, param, types[i]);
			int rank = ConversionRank(context, param, types[i], operands[i]);
			if (rank < 0)
				return;
			candidate.ranks.push_back(rank);
		}
		if (std::find(candidate.arguments.begin(), candidate.arguments.end(), nullptr) == candidate.arguments.end())
			matches.push_back(std::move(candidate));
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
	if (target->builtinSymbol && std::string(target->builtinSymbol) == "dr_name")
        throw DumletSemaException(target->GetToken(), "type.Name is read-only");
    if (target->builtinSymbol)
        throw DumletSemaException(target->GetToken(), "string element or property is read-only");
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

FunctionDecl* LocalResolver::DeduceGenericFuncImpl(std::vector<GenericFunctionDecl*>& declarations,
	FuncCallNode* call)
{
	auto* callee = call->GetFuncExpr();
	auto& args = call->GetArgs()->GetExprs();
	TypeEvaluator evaluator(sema_->context_);
	std::vector<Type*> types;
	for (auto* arg : args)
		types.push_back(evaluator.Evaluate(arg));

	std::vector<Candidate> matches;
	for (auto* decl : declarations)
		ConsiderGeneric(sema_->context_, decl, types, args, matches, false, callee->GetExplicitTypeArgs());

	Candidate* winner = nullptr;
	for (auto& candidate : matches)
	{
		if (std::any_of(matches.begin(), matches.end(),
			[&](const Candidate& other) { return Better(other, candidate); }))
			continue;
		if (winner)
			throw DumletSemaException(callee->GetToken(), "Ambiguous generic call");
		winner = &candidate;
	}
	if (!winner && callee->GetExplicitTypeArgs())
		throw DumletSemaException(callee->GetToken(), "No matching generic function for explicit type arguments");
	return winner ? InstantiateMethod(winner->generic, winner->arguments, callee->GetToken()) : nullptr;
}

FunctionDecl* LocalResolver::InstantiateMethod(GenericFunctionDecl* generic, std::vector<Type*>& types, SourceSpan use)
{
	for (auto& entry : instances_)
		if (entry.declaration == generic && entry.arguments == types)
			return entry.function;

	GenericsInstantiator instantiate(sema_->context_);
	auto* function = instantiate.Instantiate(generic, types, use);
	if (!function)
		throw DumletSemaException(generic->GetToken(), "could not instantiate " + generic->GetName());
	if (auto* owner = generic->GetMotherClass())
	{
		owner->AddMethod(function);
		function->SetThisPtr(static_cast<ClassType*>(owner->GetType()));
		if (auto* scope = owner->GetScope())
			scope->AddFuncDecl(function);
	}
	else
	{
		sema_->context_->AddFuncDecl(function);
		sema_->top_level_scope_->AddFuncDecl(function);
	}
	instances_.push_back({ generic, types, function });
	return function;
}

std::any LocalResolver::ResolveAncestor(FuncCallNode* call, MemberRefNode* member, ClassDecl* ancestor)
{
	auto* context = sema_->context_;
	const auto name = member->GetName();
	const auto qualified = ancestor->sourceDeclaration->GetName() + "." + name;
	if (IsOperatorName(name))
		throw DumletSemaException(member->GetToken(), "cannot qualify operator " + qualified);

	auto& args = call->GetArgs()->GetExprs();
	TypeEvaluator evaluator(context);
	std::vector<Type*> types;
	for (auto* arg : args)
		types.push_back(evaluator.Evaluate(arg));

	// Search from the named class upwards. Hide overridden signatures only,
	// retaining distinct inherited overloads. Do not rank the implicit this.
	std::vector<Candidate> matches;
	std::set<std::string> seen;
	std::string candidates;
	auto record = [&](auto* method, const std::vector<GenericType*>& variables)
	{
		std::string key, display;
		for (auto* param : method->GetParams())
		{
			if (param->GetName() == "this") continue;
			auto* type = param->GetType();
			const auto spelling = type->IsGenericTy() ?
				static_cast<GenericType*>(type)->GetGenericName() : type->GetName();
			if (!display.empty()) display += ", ";
			display += spelling;
			key += "," + ParameterKey(type, variables);
		}
		if (!seen.insert(key).second) return false;
		candidates += candidates.empty() ? " candidates: " : ", ";
		candidates += method->GetMotherClass()->GetName() + "." + name + "(" + display + ")";
		return true;
	};
	for (auto* cd = ancestor; cd; cd = cd->GetBaseClass())
	{
		for (auto* method : cd->GetOwnMethods())
		{
			if (member->GetExplicitTypeArgs() || method->GetName() != name || method->IsCtor() || method->IsDtor() ||
				!method->GetBody() || !record(method, {})) continue;
			auto& params = method->GetParams();
			if (params.size() != args.size() + 1) continue;
			Candidate candidate{ method };
			for (size_t i = 0; i < args.size(); ++i)
			{
				int rank = ConversionRank(context, params[i + 1]->GetType(), types[i], args[i]);
				if (rank < 0) break;
				candidate.ranks.push_back(rank);
			}
			if (candidate.ranks.size() == args.size())
				matches.push_back(std::move(candidate));
		}
	}
	if (matches.empty())
	{
		seen.clear();
		for (auto* cd = ancestor; cd; cd = cd->GetBaseClass())
			for (auto* method : cd->GetOwnGenericMethods())
				if (method->GetName() == name && method->GetBody() &&
					record(method, method->GetGenericTypeParams()))
					ConsiderGeneric(context, method, types, args, matches, false, member->GetExplicitTypeArgs());
	}

	Candidate* winner = nullptr;
	for (auto& candidate : matches)
	{
		if (std::any_of(matches.begin(), matches.end(),
			[&](const Candidate& other) { return Better(other, candidate); }))
			continue;
		if (winner)
			throw DumletSemaException(member->GetToken(), "ambiguous ancestor call " + qualified + candidates);
		winner = &candidate;
	}
	if (!winner)
		throw DumletSemaException(member->GetToken(), "no matching ancestor method " + qualified + candidates);

	auto* function = winner->generic ? InstantiateMethod(winner->generic, winner->arguments, member->GetToken()) : winner->function;
	call->qualifiedAncestor = ancestor;
	call->SetFuncDecl(function);
	return ResultClass(function);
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

	auto considerGeneric = [&](GenericFunctionDecl* decl)
	{
		if (decl->GetName() == name && hasClass)
			ConsiderGeneric(context, decl, types, operands, matches, true);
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

	auto* best = winner->generic ? InstantiateMethod(winner->generic, winner->arguments, node->GetToken()) : winner->function;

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
