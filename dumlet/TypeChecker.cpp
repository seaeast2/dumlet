#include "stdafx.h"
#include "ValueEvaluator.h"

#include "ASTContext.h"
#include "Sema.h"

#include "TypeChecker.h"
#include "TypeEvaluator.h"

using namespace dumlet;

dumlet::TypeChecker::TypeChecker(Sema* sema)
{
	sema_ = sema;
	cur_func_ = nullptr;
	has_error_ = false;
}

dumlet::TypeChecker::~TypeChecker()
{
}

bool dumlet::TypeChecker::Check()
{
	auto& gvars = sema_->context_->GetVarDecls();
	auto& gfunc = sema_->context_->GetFuncDecls();
	auto& clsss = sema_->context_->GetClassDecls();


	for (auto gvar : gvars)
	{
		try
		{
			gvar->Accept(this);
		}
		catch (DumletSemaException& e)
		{
			e.Report();
			has_error_ = true;
		}
	}

	for (auto func : gfunc)
	{
		try
		{
			func->Accept(this); // 함수 지역변수 해결
		}
		catch (DumletSemaException& e)
		{
			e.Report();
			has_error_ = true;
		}
	}

	for (auto clss : clsss)
	{
		try
		{
			clss->Accept(this);
		}
		catch (DumletSemaException& e)
		{
			e.Report();
			has_error_ = true;
		}
	}	

	return !has_error_;
}



std::any dumlet::TypeChecker::Visit(VarDecl* node)
{
    if (node->GetType() && node->GetType()->IsTaskTy()) {
        if (!cur_func_ || !cur_func_->IsAsync())
            throw DumletSemaException(node->GetToken(), "ASYNC_LIFETIME: Task requires an async local or parameter");
        if (!node->IsParam() && !node->hadInitializer && !node->GetInitializer())
            throw DumletSemaException(node->GetToken(), "ASYNC_TYPE: Task requires an initializer");
    }
	std::any result;

	if (!node->GetInitializer())
		return result;

	// Initializer 가 있을 때
	result = node->GetInitializer()->Accept(this);
	Type* initty = result.has_value() ? std::any_cast<Type*>(result) : nullptr;
	if (!initty)
	{
		std::string err = "타입 오류 : 변수 " + node->GetName() + "의 타입을 찾을 수 없습니다.";
		throw DumletSemaException(node->source_file(), node->GetToken(), err);
	}

	Type* varty = node->GetTypeNode()->GetType();
	if (varty != initty && (varty->IsTaskTy() || initty->IsTaskTy() || (sema_->context_->asyncRoot && initty->IsVoidTy())))
        throw DumletSemaException(node->GetToken(), "ASYNC_TYPE: invalid task initializer");
    if (varty != initty && (varty->IsStringTy() || initty->IsStringTy()))
        throw DumletSemaException(node->GetToken(), "invalid string initializer; use ToString");
    if (varty != initty)
	{
		// initializer 의 타입이 다르면 암시적 형변환 시도
		Type* castedty = sema_->context_->ImplicitTypeCasting(varty, initty);
		if (!castedty)
		{
			std::string err = "타입 오류 : 함수 " + node->GetName() + "의 정의를 찾을 수 없습니다.";
			throw DumletSemaException(node->source_file(), node->GetToken(), err);
		}
		ExprNode* newinit = new CastNode(new TypeNode(castedty), node->GetInitializer());
		node->SetInitializer(newinit);
	}

	return std::any();
}

std::any dumlet::TypeChecker::Visit(FunctionDecl* node)
{
	cur_func_ = node;
    if (node->GetReturnType()->IsTaskTy() && !node->IsAsync() && !node->IsIntrinsic())
        throw DumletSemaException(node->GetToken(), "ASYNC_DECL: only async functions can return Task");

	Visitor::Visit(node);

	cur_func_ = nullptr;
	return std::any();
}

std::any dumlet::TypeChecker::Visit(ExprNode* node)
{
	return node->Accept(this);
}

std::any dumlet::TypeChecker::Visit(ReturnNode* node)
{
    Visitor::Visit(node);
    if (cur_func_ && cur_func_->IsAsync()) {
        auto* expected = cur_func_->BodyResult();
        auto* expr = node->GetExpr();
        auto* actual = expr ? TypeEvaluator(sema_->context_).Evaluate(expr) : nullptr;
        bool same = actual == expected;
        if (actual && actual->IsArrayTy() && expected->IsArrayTy()) {
            auto* a = static_cast<ArrayType*>(actual);
            auto* b = static_cast<ArrayType*>(expected);
            same = a->GetDimension() == b->GetDimension() && a->GetOriginTy() == b->GetOriginTy();
        }
        if (expr ? expected->IsVoidTy() || !same : !expected->IsVoidTy())
            throw DumletSemaException(node->GetToken(), "ASYNC_RETURN: expected " + expected->GetName());
        return {};
    }
    // Lowering uses I32 for Type. Reject forged IDs before representation erases the distinction.
    if (auto* expr = node->GetExpr()) {
        if (cur_func_ && (sema_->context_->reflection || cur_func_->GetReturnType()->IsReflectionTy())) {
            auto* actual = TypeEvaluator(sema_->context_).Evaluate(expr);
            if (actual && actual->IsReflectionTy() != cur_func_->GetReturnType()->IsReflectionTy())
                throw DumletSemaException(expr->GetToken(), "invalid return for 'type'");
        }
    }
    return {};
}

std::any dumlet::TypeChecker::Visit(IsNode* node)
{
    node->GetExpr()->Accept(this);
    return sema_->context_->GetBoolTy();
}

std::any dumlet::TypeChecker::Visit(AwaitNode* node)
{
    if (!cur_func_ || !cur_func_->IsAsync())
        throw DumletSemaException(node->GetToken(), "ASYNC_CONTEXT: await outside async");
    node->GetExpr()->Accept(this);
    return TypeEvaluator(sema_->context_).Evaluate(node);
}

std::any dumlet::TypeChecker::Visit(TypeOfNode*) { return sema_->context_->GetReflectionTy(); }

std::any dumlet::TypeChecker::Visit(TypeNode* node)
{
	std::any result;
	result = node->GetType();
	return result;
}

std::any dumlet::TypeChecker::Visit(AssignNode* node)
{
	if (!node->GetLHS()->IsLHS())
		throw DumletSemaException(node->GetLHS()->GetToken(), "Expected a writable expression on the left of assignment.");

	// a += 1;
	// a = a + 1;
	std::any result;
	// lhs
	result = node->GetLHS()->Accept(this);
	Type* lhsty = result.has_value() ? std::any_cast<Type*>(result) : nullptr;
	// rhs
	result = node->GetRHS()->Accept(this);
	Type* rhsty = result.has_value() ? std::any_cast<Type*>(result) : nullptr;

	if (!lhsty || !rhsty)
	{ 
		std::string err;
		if(!lhsty)
			err = "타입 오류 : 대입문의 왼쪽값의 타입이 잘못되었습니다.";
		else
			err = "타입 오류 : 대입문의 오른쪽값의 타입이 잘못되었습니다.";
		throw DumletSemaException(cur_func_->source_file(), node->GetToken(), err);
	}

	result = rhsty;
	if (lhsty != rhsty && (lhsty->IsTaskTy() || rhsty->IsTaskTy() || (sema_->context_->asyncRoot && rhsty->IsVoidTy())))
        throw DumletSemaException(node->GetToken(), "ASYNC_TYPE: invalid task assignment");
    if (lhsty != rhsty && (lhsty->IsStringTy() || rhsty->IsStringTy()))
        throw DumletSemaException(node->GetToken(), "invalid string assignment; use ToString");
    if (lhsty != rhsty)
	{
		// 배열 타입일 경우 왼쪽이 int[], 오른쪽이 int[3] 처럼 크기가 다를 수 있으나, 
		// depth와 origin type 만 같으면 동일 타입으로 간주한다.
		if (lhsty->IsArrayTy() && rhsty->IsArrayTy())
		{
			ArrayType* arrlhs, *arrrhs;
			arrlhs = static_cast<ArrayType*>(lhsty);
			arrrhs = static_cast<ArrayType*>(rhsty);
			if (arrlhs->GetDimension() != arrrhs->GetDimension() ||
				arrlhs->GetOriginTy() != arrrhs->GetOriginTy())
			{
				std::string err = "타입 오류 : 대입문에서 왼쪽의 배열과 오른쪽 배열의 차원이 다릅니다.";
				throw DumletSemaException(cur_func_->source_file(), node->GetToken(), err);
			}
		}
		else
		{
			// type 양쪽의 타입이 다를 경우 rhs 에 CastNode 추가
			Type* castedty = sema_->context_->ImplicitTypeCasting(lhsty, rhsty);
			if (!castedty)
			{
				if (lhsty->IsObjectTy() && rhsty->GetName() == "object.")
				{
					// type casting 이 실패하는데 예외를 두어야 할 경우는
					// aa = null; 처럼 object type에 null 값을 대입 하는 경우이다.
					result = lhsty;
					return result;
				}
				else if (lhsty->IsIntTy() && rhsty->IsEnumTy())
				{
					// 아래와 같은 int 에 enum 값을 대입하는 상황이면 int 로 취급함.
					// int a = Hello.H2; 
					result = lhsty;
					return result;
				}
				else if (lhsty->IsFunctionTy() && rhsty->IsClassTy() && 
					rhsty->GetName().find("Closure.") != std::string::npos)
				{ // Closure 대입 처리
					// ()->void hello = ()->void { printf("hello"); }
					// 왼쪽의 FunctionType
					FunctionType* lhs_fty = static_cast<FunctionType*>(lhsty);
					// 오른쪽의 FunctionType
					ClassType* closure_ty = static_cast<ClassType*>(rhsty);
					ClassDecl* closure_cd = closure_ty->GetClassDecl();
					FunctionDecl* closure_fd = closure_cd->FindMethod("func");
					FunctionType* rhs_fty = sema_->context_->GetFuncTypeFromDecl(closure_fd);

					// lhs 와 rhs 가 동일한 타입일 경우
					if (*lhs_fty == *rhs_fty) 
					{
						result = static_cast<Type*>(lhs_fty);
						return result;
					}

					// 오른쪽의 함수 타입은 class 멤버일 경우가 대부분 이므로 this 이후의
					// param 타입이 동일하면 같은 타입으로 간주한다.
					bool is_same_fty = true;
					if (lhs_fty->GetReturnTy() != rhs_fty->GetReturnTy())
						is_same_fty = false;
					for (int i = 0; i < lhs_fty->GetParamTys().size(); ++i)
					{
						if (lhs_fty->GetParamTys()[i] != rhs_fty->GetParamTys()[i + 1])
							is_same_fty = false;
					}

					if (is_same_fty)
					{
						result = static_cast<Type*>(lhs_fty);
						return result;
					}
					else
					{
						std::string err = "타입 오류 : 왼쪽값과 오른쪽값의 타입이 달라서 대입할 수 없습니다. 서로 캐스팅할 수 없는 타입 입니다.";
						throw DumletSemaException(cur_func_->source_file(), node->GetToken(), err);
					}
				}
				else
				{
					std::string err = "타입 오류 : 왼쪽값과 오른쪽값의 타입이 달라서 대입할 수 없습니다. 서로 캐스팅할 수 없는 타입 입니다.";
					throw DumletSemaException(cur_func_->source_file(), node->GetToken(), err);
				}
			}
			ExprNode* newrhs = new CastNode(new TypeNode(castedty), node->GetRHS());
			node->SetRHS(newrhs);
			result = castedty;
	
		}

	}

	return result;
}

std::any dumlet::TypeChecker::Visit(OpAssignNode* node)
{
	if (!node->GetLHS()->IsLHS())
		throw DumletSemaException(node->GetLHS()->GetToken(), "Expected a writable expression on the left of assignment.");

	// a += 1;
	// a = a + 1;
	std::any result;
	// lhs
	result = node->GetLHS()->Accept(this);
	Type* lhsty = result.has_value() ? std::any_cast<Type*>(result) : nullptr;
	// rhs
	result = node->GetRHS()->Accept(this);
	Type* rhsty = result.has_value() ? std::any_cast<Type*>(result) : nullptr;

	result.reset();
    if ((lhsty && lhsty->IsTaskTy()) || (rhsty && rhsty->IsTaskTy()))
        throw DumletSemaException(node->GetToken(), "ASYNC_TYPE: invalid operator on a Task");
	if (!lhsty || !rhsty)
	{
		std::string err;
		if (!lhsty)
			err = "타입 오류 : 대입문의 왼쪽값의 타입이 잘못되었습니다.";
		else
			err = "타입 오류 : 대입문의 오른쪽값의 타입이 잘못되었습니다.";
		throw DumletSemaException(cur_func_->source_file(), node->GetToken(), err);
	}

	if (lhsty->IsStringTy() || rhsty->IsStringTy()) {
        if (node->GetOp() == EBinOpKind::ePlusAssign && lhsty->IsStringTy() &&
            (rhsty->IsStringTy() || rhsty->IsIntTy() || rhsty->IsBoolTy() || rhsty->IsFloatTy()))
            return lhsty;
        throw DumletSemaException(node->GetToken(), "invalid string compound assignment");
    }
    if (OpKindUtil::IsBitOpAssign(node->GetOp()))
	{
		Type* type = TypeEvaluator::BitwiseResult(node->GetOp(), lhsty, rhsty);
		if (!type)
			throw DumletSemaException(node->GetToken(), "Bitwise compound assignment requires two int operands or matching enum flags for &=, |= and ^=.");
		return type;
	}
	if (node->GetOp() == EBinOpKind::eModAssign)
	{
		if (!lhsty->IsIntTy() || !rhsty->IsIntTy())
			throw DumletSemaException(node->GetToken(), "This compound assignment requires two int operands.");
	}
	else if (!lhsty->IsIntTy() && !lhsty->IsFloatTy())
		throw DumletSemaException(node->GetToken(), "Compound assignment requires a numeric target.");

	result = rhsty;


	if (lhsty != rhsty)
	{
		// type 양쪽의 타입이 다를 경우 rhs 에 CastNode 추가
		Type* castedty = sema_->context_->ImplicitTypeCasting(lhsty, rhsty);
		if (!castedty)
		{
			std::string err = "타입 오류 : 왼쪽값과 오른쪽값의 타입이 달라서 대입할 수 없습니다. 서로 캐스팅할 수 없는 타입 입니다.";
			throw DumletSemaException(cur_func_->source_file(), node->GetToken(), err);
		}
		ExprNode* newrhs = new CastNode(new TypeNode(castedty), node->GetRHS());
		node->SetRHS(newrhs);
		result = castedty;
	}

	return result;
}

std::any dumlet::TypeChecker::Visit(CastNode* node)
{
	std::any result;

	// casting type 얻기
	result = node->GetCastType()->Accept(this);
	Type* to_ty = result.has_value() ? std::any_cast<Type*>(result) : nullptr;

	// base type 얻기
	result = node->GetExpr()->Accept(this);
	Type* from_ty = result.has_value() ? std::any_cast<Type*>(result) : nullptr;

	result.reset();
	if ((to_ty && to_ty->IsTaskTy()) || (from_ty && from_ty->IsTaskTy()))
        throw DumletSemaException(node->GetToken(), "ASYNC_TYPE: Tasks cannot be cast");
    if (!to_ty || !from_ty)
	{
		std::string err;
		if (!to_ty)
			err = "타입 오류 : 캐스트 타입이 잘못되었습니다.";
		else
			err = "타입 오류 : 캐스트 대상 타입이 잘못되었습니다.";
		throw DumletSemaException(cur_func_->source_file(), node->GetToken(), err);
	}

	// casting 결과 반환
	Type* castedty = sema_->context_->ExplicitTypeCasting(to_ty, from_ty);
	if (!castedty)
	{
		std::string err = "타입 오류 : 서로 캐스팅할 수 없는 타입 입니다.";
		throw DumletSemaException(cur_func_->source_file(), node->GetToken(), err);
	}

	result = castedty;

	return result;
}

std::any dumlet::TypeChecker::Visit(BinaryOpNode* node)
{
	std::any result;
	// lhs
	result = node->GetLHS()->Accept(this);
	Type* lhsty = result.has_value() ? std::any_cast<Type*>(result) : nullptr;
	// rhs
	result = node->GetRHS()->Accept(this);
	Type* rhsty = result.has_value() ? std::any_cast<Type*>(result) : nullptr;

	result.reset();
    if ((lhsty && lhsty->IsTaskTy()) || (rhsty && rhsty->IsTaskTy()))
        throw DumletSemaException(node->GetToken(), "ASYNC_TYPE: invalid operator on a Task");
	if (!lhsty || !rhsty)
	{
		std::string err;
		if (!lhsty)
			err = "타입 오류 : 이항 연산자의 왼쪽값의 타입이 잘못되었습니다.";
		else
			err = "타입 오류 : 이항 연산자의 오른쪽값의 타입이 잘못되었습니다.";
		throw DumletSemaException(node->GetToken(), err);
	}


	if (lhsty->IsReflectionTy() || rhsty->IsReflectionTy()) {
        if (lhsty == rhsty && (node->GetOp() == EBinOpKind::eEqual || node->GetOp() == EBinOpKind::eNotEqual))
            return sema_->context_->GetBoolTy();
        throw DumletSemaException(node->GetToken(), "'type' only supports == and != between 'type' values");
    }
    if (lhsty->IsStringTy() || rhsty->IsStringTy()) {
        if (node->GetOp() == EBinOpKind::ePlus &&
            sema_->context_->TypePromotionInBinOp(lhsty, rhsty))
            return sema_->context_->GetStringTy();
        if ((node->GetOp() == EBinOpKind::eEqual || node->GetOp() == EBinOpKind::eNotEqual) &&
            lhsty->IsStringTy() && rhsty->IsStringTy()) return sema_->context_->GetBoolTy();
        throw DumletSemaException(node->GetToken(), "invalid string operands");
    }
    if (OpKindUtil::IsBinOp(node->GetOp()))
	{
		if (lhsty->IsObjectTy() || rhsty->IsObjectTy())
			throw DumletSemaException(node->GetToken(), "Object arithmetic requires a matching operator overload.");
		if (node->GetOp() == EBinOpKind::eMod && (!lhsty->IsIntTy() || !rhsty->IsIntTy()))
			throw DumletSemaException(node->GetToken(), "Remainder requires two int operands.");
 // 사칙연산일 경우
		Type* castedty = sema_->context_->TypePromotionInBinOp(lhsty, rhsty);
		if (!castedty)
		{
			std::string err = "타입 오류 : 서로 캐스팅할 수 없는 타입 입니다.";
			throw DumletSemaException(node->GetToken(), err);
		}
		if (castedty != lhsty)
		{
			ExprNode* newlhs = new CastNode(new TypeNode(castedty), node->GetLHS());
			node->SetLHS(newlhs);
		}
		else if (castedty != rhsty)
		{
			ExprNode* newrhs = new CastNode(new TypeNode(castedty), node->GetRHS());
			node->SetRHS(newrhs);
		}
		result = castedty;
	}
	else if (OpKindUtil::IsLogicalOp(node->GetOp()))
	{ // 논리 연산일 경우
		// 양쪽이 모두 bool 이어야 함.
		if (!lhsty->IsBoolTy())
		{
			Type* castedty = sema_->context_->ImplicitTypeCasting(sema_->context_->GetBoolTy(), lhsty);
			if (!castedty)
			{
				//assert(0 && "invalid type casting");
				std::string err = "타입 오류 : 서로 캐스팅할 수 없는 타입 입니다.";
				throw DumletSemaException(node->GetToken(), err);
			}
			ExprNode* newlhs = new CastNode(new TypeNode(castedty), node->GetLHS());
			node->SetLHS(newlhs);
		}

		if (!rhsty->IsBoolTy())
		{
			Type* castedty = sema_->context_->ImplicitTypeCasting(sema_->context_->GetBoolTy(), rhsty);
			if (!castedty)
			{
				//assert(0 && "invalid type casting");
				std::string err = "타입 오류 : 서로 캐스팅할 수 없는 타입 입니다.";
				throw DumletSemaException(node->GetToken(), err);
			}
			ExprNode* newrhs = new CastNode(new TypeNode(castedty), node->GetRHS());
			node->SetRHS(newrhs);
		}
		result = sema_->context_->GetBoolTy();
	}
	else if (OpKindUtil::IsBitOp(node->GetOp()))
	{
		Type* type = TypeEvaluator::BitwiseResult(node->GetOp(), lhsty, rhsty);
		if (!type)
			throw DumletSemaException(node->GetToken(), "Bitwise operators require two int operands or matching enum flags for &, | and ^.");
		result = type;
	}
	else if (OpKindUtil::IsCondOp(node->GetOp()))
	{
		Type* castedty = sema_->context_->TypePromotionInBinOp(lhsty, rhsty);
		if (!castedty)
		{
			if ((lhsty->IsObjectTy() && rhsty->GetName() == "object.") ||
				(rhsty->IsObjectTy() && lhsty->GetName() == "object."))
			{
				// type promotion 이 실패하는데 'aa == null' 같은 null 검사일 때 뿐이다.
				result = sema_->context_->GetBoolTy();
				return result;
			}
			else
			{
				std::string err = "타입 오류 : 서로 비교할 수 없는 타입 입니다.";
				throw DumletSemaException(node->GetToken(), err);
			}
		}

		if (castedty != lhsty)
		{
			ExprNode* newlhs = new CastNode(new TypeNode(castedty), node->GetLHS());
			node->SetLHS(newlhs);
		}
		else if (castedty != rhsty)
		{
			ExprNode* newrhs = new CastNode(new TypeNode(castedty), node->GetRHS());
			node->SetRHS(newrhs);
		}
		result = sema_->context_->GetBoolTy();
	}

	return result;
}

std::any dumlet::TypeChecker::Visit(CondExprNode* node)
{
	std::any result;
	// cond 는 bool 로 변환 가능해야 함.
	result = node->GetCond()->Accept(this);
	Type* condty = result.has_value() ? std::any_cast<Type*>(result) : nullptr;
	if (condty && condty->IsTaskTy())
        throw DumletSemaException(node->GetToken(), "ASYNC_TYPE: condition requires a bool");
    if (!condty || !condty->IsBoolTy())
		throw DumletSemaException(node->GetCond()->GetToken(), "The conditional operator requires a bool condition.");

	result = node->GetThenExpr()->Accept(this);
	Type* thenty = result.has_value() ? std::any_cast<Type*>(result) : nullptr;
	// else
	result = node->GetElseExpr()->Accept(this);
	Type* elsety = result.has_value() ? std::any_cast<Type*>(result) : nullptr;

	result.reset();
	if (!thenty || !elsety || thenty->IsVoidTy() || elsety->IsVoidTy())
		throw DumletSemaException(node->GetToken(), "Both branches of a conditional expression must have a value.");

	Type* castedty = sema_->context_->TypePromotionInBinOp(thenty, elsety);
	if (!castedty || (castedty->IsStringTy() && thenty != elsety))
		throw DumletSemaException(node->GetToken(), "Incompatible types in conditional expression.");

	if (castedty != thenty)
	{
		ExprNode* thenexpr = new CastNode(new TypeNode(castedty), node->GetThenExpr());
		node->SetThenExpr(thenexpr);
	}
	else if (castedty != elsety)
	{
		ExprNode* elseexpr = new CastNode(new TypeNode(castedty), node->GetElseExpr());
		node->SetElseExpr(elseexpr);
	}

	result = castedty;

	return result;
}

std::any dumlet::TypeChecker::Visit(FuncCallNode* node)
{
    if (node->builtinResult) {
        if (auto* member = dynamic_cast<MemberRefNode*>(node->GetFuncExpr()))
            member->GetParentExpr()->Accept(this);
        for (auto* arg : node->GetArgs()->GetExprs()) arg->Accept(this);
        return node->builtinResult;
    }
	/*
	목적 : 
		1. FunctionDecl과 FuncCallNode 간의 파라미터 타입 비교
		2. 파라미터 타입 불일치시 암시적으로 타입 캐스팅
	*/

	std::any result;
	
	FunctionDecl* fd = node->GetFuncDecl();
    if (fd && fd->GetReturnType()->IsTaskTy()) {
        if (!cur_func_ || !cur_func_->IsAsync() || fd->GetName() == "main")
            throw DumletSemaException(node->GetToken(), "ASYNC_CONTEXT: illegal async call");
        if (fd->IsIntrinsic() && fd->GetName() == "delay" && !node->GetArgs()->GetExprs().empty()) {
            int ms;
            if (ValueEvaluator().EvaluateInt(node->GetArgs()->GetExprs()[0], ms) == EResult::eSuccess && ms < 0)
                throw DumletSemaException(node->GetToken(), "ASYNC_TYPE: negative delay");
        }
    }
	if (fd)
	{ // 함수 정의가 있을 경우
		// For member operators the left operand is the receiver, outside
		// the argument list. Check nested calls and insert their casts too.
		if (auto* member = dynamic_cast<MemberRefNode*>(node->GetFuncExpr()))
			if (auto* receiver = member->GetParentExpr())
				receiver->Accept(this);

		std::vector<VarDecl*>& params = node->GetFuncDecl()->GetParams();
		std::vector<ExprNode*>& args = node->GetArgs()->GetExprs();

		auto args_itr = args.begin();
		for (auto param : params)
		{
			if (param->GetName() == "this")
				continue;
			// TODO : 함수 정의 파라미터와 호출 인자의 개수가 맞지 않을 때 오류 처리
			if (args_itr == args.end())
				throw DumletSemaException(node->GetToken(), "Missing function argument.");
			result = (*args_itr)->Accept(this);
			Type* argty = result.has_value() ? std::any_cast<Type*>(result) : nullptr;
			if (!argty)
			{
				std::string err = "타입 오류 : 함수 호출의 인자의 타입이 잘못되었습니다.";
				throw DumletSemaException(cur_func_->source_file(), (*args_itr)->GetToken(), err);
			}

			if (param->GetType()->IsObjectTy() && (*args_itr)->GetNodeKind() == EAstNodeKind::eNullLiteralNode)
			{
				++args_itr;
				continue;
			}
			if (param->GetTypeNode()->GetType() != argty)
			{
				Type* castedty = sema_->context_->ImplicitTypeCasting(param->GetType(), argty);
				if (!castedty) // 암시적 형변환이 불가할 경우 오류
				{
					std::string err = "타입 오류 : 호출 인자를 함수의 파라미터의 타입으로 캐스팅 할 수 없습니다.";
					throw DumletSemaException(cur_func_->source_file(), (*args_itr)->GetToken(), err);
				}

				// type casting
				ExprNode* newarg = new CastNode(new TypeNode(castedty), (*args_itr));
				(*args_itr)->SetParentNode(newarg);
				newarg->SetParentNode(node->GetArgs());
				(*args_itr) = newarg; // 교환
			}
			args_itr++;
		}
	
		result = node->GetFuncDecl()->GetReturnTypeNode()->GetType();
	}
	else if (node->GetClosureVarDecl()) 
	{ //  클로저 호출일 경우
		VarDecl* vd = node->GetClosureVarDecl();
		if (!vd->GetType()->IsClosureTy())
		{
			std::string err = "타입 오류 : 잘못된 익명 함수 호출입니다. 함수 타입 변수를 확인 하십시오.";
			throw DumletSemaException(cur_func_->source_file(), node->GetToken(), err);
		}

		ClassType* cty = static_cast<ClassType*>(vd->GetType());
		ClassDecl* cd = cty->GetClassDecl();
		FunctionDecl* func_fd = cd->FindMethod("func");
		if (!func_fd)
		{
			std::string err = "타입 오류 : 익명 함수의 정의가 잘못되었습니다. 익명함수의 정의를 확인하세요.";
			throw DumletSemaException(cur_func_->source_file(), node->GetToken(), err);
		}
		FunctionType* fty = nullptr;
		if (!func_fd->GetType())
			fty = sema_->context_->GetFuncTypeFromDecl(func_fd);
		else
			fty = static_cast<FunctionType*>(func_fd->GetType());

		result = fty->GetReturnTy();
	}
	else {
		std::string err = "타입 오류 : 잘못된 함수 호출입니다. 함수 정의가 있는지 확인 하십시오.";
		throw DumletSemaException(cur_func_->source_file(), node->GetToken(), err);
	}

	return result; // 함수의 반환타입 Type* 반환
}

std::any dumlet::TypeChecker::Visit(ArrayRefNode* node)
{
    if (node->builtinResult) {
        node->GetNameExpr()->Accept(this);
        node->GetIndexExpr()->Accept(this);
        return node->builtinResult;
    }
	/*
	목적 : 배열 index는 int 형인지 검사
		만약 int 형으로 타입캐스팅이 불가할 경우 오류
	*/
	std::any result;

	// 배열 참조의 index 는 int 로 암시적 형변화이 되지 않으면 오류
	result = node->GetIndexExpr()->Accept(this);
	Type* idxty = result.has_value() ? std::any_cast<Type*>(result) : nullptr;
	if (!idxty || !idxty->IsIntTy())
	{
		Type* castedty = sema_->context_->ImplicitTypeCasting(sema_->context_->GetIntTy(), idxty);
		if (!castedty)
		{
			std::string err = "타입 오류 : 배열의 인덱스는 정수타입 값만이 허용됩니다.";
			throw DumletSemaException(cur_func_->source_file(), node->GetIndexExpr()->GetToken(), err);
		}
		ExprNode* newidx = new CastNode(new TypeNode(castedty), node->GetIndexExpr());
		node->SetIndexExpr(newidx);
	}

	// 배열 참조 타입의 타입은, 참조 깊이만큼의 상위 타입을 리턴해야 한다.
	// ex)	int[3] a;
	//		a[2] 의 타입은 int 여야 한다.
	// ex2) int[2][3] b;
	//		b[1] 의 타입은 int[3] 여야 한다.
	TypeEvaluator te(sema_->context_);
	Type* ty = te.Evaluate(node);
	result = ty;

	/*if (!node->GetVarDecl()->GetType()->IsArrayTy())
	{
		std::string err = "타입 오류 : 배열 타입으로 선언되지 않은 변수가 배열처럼 사용되었습니다.";
		throw DumletSemaException(cur_func_->source_file(), node->GetToken(), err);
	}
	ArrayType* at = static_cast<ArrayType*>(node->GetVarDecl()->GetTypeNode()->GetType());
	result = at->GetBaseTy();*/

	return result;
}

std::any dumlet::TypeChecker::Visit(VariableNode* node)
{
	std::any result;

	if (node->GetVarDecl())
		result = node->GetVarDecl()->GetType();
	
	if (node->GetEnumDecl())
		result = node->GetEnumDecl()->GetType();

	return result;
}

std::any dumlet::TypeChecker::Visit(MemberRefNode* node)
{
    if (node->builtinResult) {
        node->GetParentExpr()->Accept(this);
        return node->builtinResult;
    }
	std::any result;

	if (node->GetVarDecl())
		result = node->GetVarDecl()->GetType();

	if (node->GetEnumDecl())
		result = node->GetEnumDecl()->GetType();

	return result;
}

std::any dumlet::TypeChecker::Visit(IntegerLiteralNode* node)
{
	std::any result;
	result = sema_->context_->GetIntTy();
	return result;
}

std::any dumlet::TypeChecker::Visit(FloatLiteralNode* node)
{
	std::any result;
	result = sema_->context_->GetFloatTy();
	return result;
}

std::any dumlet::TypeChecker::Visit(StringLiteralNode* node)
{
	std::any result;
	result = sema_->context_->GetStringTy();
	return result;
}

std::any dumlet::TypeChecker::Visit(BoolLiteralNode* node)
{
	std::any result;
	result = sema_->context_->GetBoolTy();
	return result;
}

std::any dumlet::TypeChecker::Visit(NullLiteralNode* node)
{
	std::any result;
	result = sema_->context_->GetObjectTy();
	return result;
}

std::any dumlet::TypeChecker::Visit(EnumConstantNode* node)
{
	std::any result;
	result = sema_->context_->GetIntTy();
	return result;
}

std::any dumlet::TypeChecker::Visit(UnaryOpNode* node)
{
	auto result = node->GetExpr()->Accept(this);
	Type* type = result.has_value() ? std::any_cast<Type*>(result) : nullptr;
	if (!type)
		throw DumletSemaException(node->GetToken(), "Missing operand type for unary operator.");
    if (type->IsTaskTy())
        throw DumletSemaException(node->GetToken(), "ASYNC_TYPE: invalid unary operator on Task");
	switch (node->GetOp())
	{
	case EBinOpKind::eLogicalNot:
		if (!type->IsBoolTy())
			throw DumletSemaException(node->GetToken(), "Logical negation requires a bool operand.");
		break;
	case EBinOpKind::eBitNot:
		if (!TypeEvaluator::BitwiseResult(node->GetOp(), type))
			throw DumletSemaException(node->GetToken(), "Bitwise complement requires an int operand or enum flags.");
		break;
	default:
		if (!type->IsIntTy() && !type->IsFloatTy())
			throw DumletSemaException(node->GetToken(), "Unary arithmetic requires a numeric operand.");
	}
	return result;
}

std::any dumlet::TypeChecker::Visit(SuffixOpNode* node)
{
	auto result = node->GetExpr()->Accept(this);
	Type* type = result.has_value() ? std::any_cast<Type*>(result) : nullptr;
	if (type && type->IsTaskTy())
        throw DumletSemaException(node->GetToken(), "ASYNC_TYPE: cannot increment a Task");
    if (!type || !type->IsIntTy() || !node->GetExpr()->IsLHS())
		throw DumletSemaException(node->GetToken(), "Increment and decrement require a writable int operand.");
	return result;
}

namespace {
void CheckArrayItems(TypeChecker& checker, ASTContext& context, ArrayType* array, ExprListNode* items)
{
	auto* expected = array->GetBaseTy();
	for (auto* item : items->GetExprs())
	{
		auto* row = dynamic_cast<ExprListNode*>(item);
		if (expected->IsArrayTy() != (row != nullptr))
			throw DumletSemaException(item->GetToken(), "array initializer rank does not match the declared array type");
		if (row)
		{
			CheckArrayItems(checker, context, static_cast<ArrayType*>(expected), row);
			continue;
		}

		auto value = item->Accept(&checker);
		auto* actual = value.has_value() ? std::any_cast<Type*>(value) : nullptr;
		if (expected->IsObjectTy() && item->GetNodeKind() == EAstNodeKind::eNullLiteralNode)
			continue;
		if (actual && (context.ImplicitTypeCasting(expected, actual) ||
			(expected->IsIntTy() && actual->IsEnumTy())))
			continue;
		throw DumletSemaException(item->GetToken(), "array initializer element requires " +
			expected->GetName() + ", got " + (actual ? actual->GetName() : "unknown"));
	}
}
}

std::any dumlet::TypeChecker::Visit(NewOpNode* node)
{
	// Without a main body, neither a bare list nor new T[]{...} is
	// transferred to __global_var_init. Its elements have no function scope.
	auto* items = dynamic_cast<ExprListNode*>(node->GetInitExpr());
	if (!cur_func_ && items && items->GetExprListKind() == ExprListNode::EExprListNodeKind::eArrayInitializer)
	{
		auto* declaration = dynamic_cast<VarDecl*>(node->GetParentNode());
		if (node->GetTypeExpr() || (declaration && declaration->GetType()->IsArrayTy()))
			throw DumletSemaException(node->GetToken(), "global array initializer requires a main function");
	}
	if (!node->GetTypeExpr())
		throw DumletSemaException(node->GetToken(), "array initializer requires an array type");

	auto result = Visit(node->GetTypeExpr());
	auto* type = result.has_value() ? std::any_cast<Type*>(result) : nullptr;
	if (type && type->IsTaskTy())
		throw DumletSemaException(node->GetToken(), "ASYNC_TYPE: Task is produced by an async call");
	if (items && type && type->IsArrayTy())
		CheckArrayItems(*this, *sema_->context_, static_cast<ArrayType*>(type), items);
	return result;
}

std::any dumlet::TypeChecker::Visit(ClosureNode* node)
{
	std::any result;
	
	if (node->GetNewClosureExpr())
		result = Visit(node->GetNewClosureExpr());

	return result;
}

std::any dumlet::TypeChecker::Visit(BlockNode* node)
{
	//Visitor::Visit(node); 순회
	auto& vars = node->GetVarDecls();
	for (auto var : vars)
	{
		try
		{
			if (var)
				Visit(var);
		}
		catch (DumletSemaException& e)
		{
			e.Report();
			has_error_ = true;
		}
	}

	auto& stmts = node->GetStmts();
	for (auto stmt : stmts)
	{
		try
		{
			if (stmt)
				Visit(stmt);
		}
		catch (DumletSemaException& e)
		{
			e.Report();
			has_error_ = true;
		}
	}

	// 종료 액션
	auto& f_actions = node->GetFinalizeActions();
	for (auto f_action : f_actions)
	{
		try
		{
			if (f_action)
				Visit(f_action);
		}
		catch (DumletSemaException& e)
		{
			e.Report();
			has_error_ = true;
		}
	}

	return std::any();
}

std::any dumlet::TypeChecker::Visit(ForNode* node)
{
	std::any result;

	if (!node->GetInitVarDecls().empty())
	{
		for (auto init_vd : node->GetInitVarDecls())
			Visit(init_vd);
	}
	if (!node->GetInitExprs().empty())
	{
		for (auto init_expr : node->GetInitExprs())
			Visit(init_expr);
	}

	if (node->GetCond())
	{
		result = node->GetCond()->Accept(this);
		Type* condty = result.has_value() ? std::any_cast<Type*>(result) : nullptr;
		if (condty && condty->IsTaskTy())
            throw DumletSemaException(node->GetToken(), "ASYNC_TYPE: condition requires a bool");
        if (!condty || !condty->IsBoolTy()) // 비교 부분은 bool 타입 이어야 함
		{
			std::string err = "타입 오류 : for 문의 비교문은 bool 타입으로 평가 될수 있어야 합니다.";
			throw DumletSemaException(cur_func_->source_file(), node->GetCond()->GetToken(), err);
		}
	}

	if (node->GetInc())
		node->GetInc()->Accept(this);

	// TODO : foreach 형태의 for 일 때도 순회 하도록 적용
	if (node->GetBody())
		node->GetBody()->Accept(this);
	return std::any();
}

std::any dumlet::TypeChecker::Visit(IfNode* node)
{
	std::any result;

	result = node->GetCond()->Accept(this);
	Type* condty = result.has_value() ? std::any_cast<Type*>(result) : nullptr;
	if (condty && condty->IsTaskTy())
        throw DumletSemaException(node->GetToken(), "ASYNC_TYPE: condition requires a bool");
    if (!condty || !condty->IsBoolTy()) // 비교 부분은 bool 타입 이어야 함
	{
		std::string err = "타입 오류 : if 문의 비교문은 bool 타입으로 평가 될수 있어야 합니다.";
		throw DumletSemaException(cur_func_->source_file(), node->GetCond()->GetToken(), err);
	}

	if (node->GetThenBody())
		node->GetThenBody()->Accept(this);
	if (node->GetElseBody())
		node->GetElseBody()->Accept(this);

	return std::any();
}

std::any dumlet::TypeChecker::Visit(WhileNode* node)
{
	std::any result;

	result = node->GetCond()->Accept(this);
	Type* condty = result.has_value() ? std::any_cast<Type*>(result) : nullptr;
	if (condty && condty->IsTaskTy())
        throw DumletSemaException(node->GetToken(), "ASYNC_TYPE: condition requires a bool");
    if (!condty || !condty->IsBoolTy()) // 비교 부분은 bool 타입 이어야 함
	{
		std::string err = "타입 오류 : while 문의 비교문은 bool 타입으로 평가 될수 있어야 합니다.";
		throw DumletSemaException(cur_func_->source_file(), node->GetCond()->GetToken(), err);
	}

	if (node->GetBody())
		node->GetBody()->Accept(this);

	return std::any();
}

std::any dumlet::TypeChecker::Visit(DoWhileNode* node)
{
	std::any result;

	if (node->GetBody())
		node->GetBody()->Accept(this);

	result = node->GetCond()->Accept(this);
	Type* condty = result.has_value() ? std::any_cast<Type*>(result) : nullptr;
	if (condty && condty->IsTaskTy())
        throw DumletSemaException(node->GetToken(), "ASYNC_TYPE: condition requires a bool");
    if (!condty || !condty->IsBoolTy()) // 비교 부분은 bool 타입 이어야 함
	{
		std::string err = "타입 오류 : do-while 문의 비교문은 bool 타입으로 평가 될수 있어야 합니다.";
		throw DumletSemaException(cur_func_->source_file(), node->GetCond()->GetToken(), err);
	}

	return std::any();
}
