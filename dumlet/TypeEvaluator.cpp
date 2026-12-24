#include "stdafx.h"

#include "ASTContext.h"
#include "Sema.h"

#include "TypeEvaluator.h"

using namespace dumlet;

dumlet::TypeEvaluator::TypeEvaluator(ASTContext* context)
{
	context_ = context;
}

dumlet::TypeEvaluator::~TypeEvaluator()
{
}

Type* dumlet::TypeEvaluator::Evaluate(ExprNode* expr)
{
	std::any result = expr->Accept(this);
	if (!result.has_value())
		return nullptr;

	Type* type = std::any_cast<Type*>(result);
	return type;
}

bool dumlet::TypeEvaluator::CanEvaluate(Type* cmpty, ExprNode* expr)
{
	Type* ty = Evaluate(expr);
	if (!ty || !cmpty)
		return false;
	if (expr->GetNodeKind() == EAstNodeKind::eNullLiteralNode)
		return cmpty->IsObjectTy();
	if (cmpty->IsEnumTy() || ty->IsEnumTy())
		return cmpty == ty;

	return context_->ExplicitTypeCasting(cmpty, ty) != nullptr;
}

Type* dumlet::TypeEvaluator::BitwiseResult(EBinOpKind op, Type* lhs, Type* rhs)
{
	if (!lhs) return nullptr;
	if (op == EBinOpKind::eBitNot)
		return lhs->IsIntTy() || lhs->IsEnumTy() ? lhs : nullptr;
	if (!rhs) return nullptr;
	if (lhs->IsIntTy() && rhs->IsIntTy()) return lhs;
	if (!lhs->IsEnumTy() || lhs != rhs) return nullptr;

	// Flag combinations preserve the enum type. Shifts require explicit
	// conversion to int, even when the amount has the same enum type.
	switch (op)
	{
	case EBinOpKind::eBitAnd: case EBinOpKind::eBitAndAssign:
	case EBinOpKind::eBitOr:  case EBinOpKind::eBitOrAssign:
	case EBinOpKind::eBitXor: case EBinOpKind::eBitXorAssign:
		return lhs;
	default:
		return nullptr;
	}
}

std::any dumlet::TypeEvaluator::Visit(ExprNode* node)
{
	/*std::any result;
	result = Visit(node);
	return result;*/

	return node->Accept(this);
}

std::any dumlet::TypeEvaluator::Visit(IsNode*) { return context_->GetBoolTy(); }
std::any dumlet::TypeEvaluator::Visit(AwaitNode* node)
{
    auto* type = Evaluate(node->GetExpr());
    if (!type || !type->IsTaskTy())
        throw DumletSemaException(node->GetToken(), "ASYNC_TYPE: await requires a Task");
    return type->taskResult;
}

std::any dumlet::TypeEvaluator::Visit(TypeOfNode*) { return context_->GetReflectionTy(); }

std::any dumlet::TypeEvaluator::Visit(TypeNode* node)
{
	std::any result;
	result = node->GetType();

	return result;
}

std::any dumlet::TypeEvaluator::Visit(AssignNode* node)
{
	std::any result;

	result = node->GetRHS()->Accept(this);

	return result;
}

std::any dumlet::TypeEvaluator::Visit(OpAssignNode* node)
{
	// a += 1;
	// a = a + 1;
	std::any result;
	// lhs
	result = node->GetLHS()->Accept(this);
	Type* lhsty = result.has_value() ? std::any_cast<Type*>(result) : nullptr ;
	// rhs
	result = node->GetRHS()->Accept(this);
	Type* rhsty = result.has_value() ? std::any_cast<Type*>(result) : nullptr;

	result.reset();
	if (!lhsty || !rhsty)
		return result;

	
	if (lhsty->IsStringTy() && node->GetOp() == EBinOpKind::ePlusAssign) return lhsty;
    if (OpKindUtil::IsOpAssign(node->GetOp()))
	{ // 사칙연산일 경우
		result = context_->ImplicitTypeCasting(lhsty, rhsty);
	}
	else if (OpKindUtil::IsBitOpAssign(node->GetOp()))
	{
		result = BitwiseResult(node->GetOp(), lhsty, rhsty);
	}

	return result;
}

std::any dumlet::TypeEvaluator::Visit(CastNode* node)
{
	std::any result;
	
	// casting type 얻기
	result = node->GetCastType()->Accept(this);
	Type* castty = result.has_value() ? std::any_cast<Type*>(result) : nullptr;
	
	// base type 얻기
	result = node->GetExpr()->Accept(this);
	Type* basety = result.has_value() ? std::any_cast<Type*>(result) : nullptr;

	result.reset();
	if (!castty || !basety)
		return result;

	// casting 결과 반환
	result = context_->ExplicitTypeCasting(castty, basety);

	return result;
}

std::any dumlet::TypeEvaluator::Visit(BinaryOpNode* node)
{
	std::any result;
	// lhs
	result = node->GetLHS()->Accept(this);
	Type* lhsty = result.has_value() ? std::any_cast<Type*>(result) : nullptr;
	// rhs
	result = node->GetRHS()->Accept(this);
	Type* rhsty = result.has_value() ? std::any_cast<Type*>(result) : nullptr;

	result.reset();
	if (!lhsty || !rhsty)
		return result;

	if (OpKindUtil::IsBinOp(node->GetOp()))
	{ // 사칙연산일 경우
		if (lhsty->IsObjectTy() || rhsty->IsObjectTy())
			return {};
		result = context_->TypePromotionInBinOp(lhsty, rhsty);
	}
	else if (OpKindUtil::IsLogicalOp(node->GetOp()))
	{ // 논리 연산일 경우
		// 양쪽이 모두 bool 이어야 함.
		if (lhsty->IsBoolTy() && rhsty->IsBoolTy())
		{
			result = context_->GetBoolTy();
		}
	}
	else if (OpKindUtil::IsCondOp(node->GetOp()))
	{
		result = context_->GetBoolTy();
	}
	else if (OpKindUtil::IsBitOp(node->GetOp()))
	{
		result = BitwiseResult(node->GetOp(), lhsty, rhsty);
	}

	return result;
}

std::any dumlet::TypeEvaluator::Visit(CondExprNode* node)
{
	std::any result;
	// then
	result = node->GetThenExpr()->Accept(this);
	Type* thenty = result.has_value() ? std::any_cast<Type*>(result) : nullptr;
	// else
	result = node->GetElseExpr()->Accept(this);
	Type* elsety = result.has_value() ? std::any_cast<Type*>(result) : nullptr;

	result.reset();
	if (!thenty || !elsety)
		return result;

	// BinOp 시의 형변환 테이블 적용
	result = context_->TypePromotionInBinOp(thenty, elsety);

	return result;
}

std::any dumlet::TypeEvaluator::Visit(FuncCallNode* node)
{
    if (node->builtinResult) return node->builtinResult;
	std::any result;
	if (node->GetFuncDecl())
	{
		// 함수 호출의 타입은 리턴 타입으로 한다.
		result = node->GetFuncDecl()->GetReturnTypeNode()->GetType();
	}
	else if (node->GetClosureVarDecl())
	{
		VarDecl* closure_vd = node->GetClosureVarDecl();
		if (!closure_vd->GetType()->IsClosureTy())
			assert(0 && "incomplete closure call");
		ClassType* closure_cty = static_cast<ClassType*>(closure_vd->GetType());
		ClassDecl* closure_cd = closure_cty->GetClassDecl();
		FunctionDecl* closure_fd = closure_cd->FindMethod("func");
		result = closure_fd->GetReturnTypeNode()->GetType();
	}
	else
	{
		assert(0 && "incomplete function call");
	}

	return result;
}

std::any dumlet::TypeEvaluator::Visit(ArrayRefNode* node)
{
    if (node->builtinResult) return node->builtinResult;
	std::any result;

	/*
	배열 참조의 타입은, 배열의 한차원 낮은 차원의 타입이다.
	ex) int[][] a;
		=> a 의 타입       : int[][]
		=> a[1] 의 타입    : int[]
		=> a[1][2] 의 타입 : int
	*/
	if (!node->GetVarDecl())
		assert(0 && "incomplete array ref");

	if (!node->GetVarDecl()->GetType()->IsArrayTy())
		assert(0 && "invalid array ref type");

	ArrayType* aty = static_cast<ArrayType*>(node->GetVarDecl()->GetType());

	int dim = aty->GetDimension() - node->GetDimension();
	if (dim < 0)
		assert(0 && "invalid array ref");
	if (dim == 0)
	{
		result = aty->GetOriginTy();
	}
	else
	{
		Type* arefty = context_->FindArrayTypeWithDim(aty->GetOriginTy(), dim);
		result = arefty;
	}

	/* TODO : 기존 버그가 있는 소스. 추후 삭제 요망
	if (!node->GetVarDecl())
		assert(0 && "incomplete array ref");
	int dim = node->GetDimension()-1;
	if (dim < 0)
		assert(0 && "invalid array ref");

	if (!node->GetVarDecl()->GetType()->IsArrayTy())
		assert(0 && "invalid array type");
	ArrayType* aty = static_cast<ArrayType*>(node->GetVarDecl()->GetType());

	if (dim == 0)
	{
		result = aty->GetOriginTy();
		return result;
	}

	result.reset();
	Type* arefty = context_->FindArrayTypeWithDim(aty->GetOriginTy(), dim);
	if (arefty)
		result = arefty;
	*/
	return result;
}

std::any dumlet::TypeEvaluator::Visit(VariableNode* node)
{
	std::any result;
	if (node->GetVarDecl())
	{
		// 변수 참조의 타입은, 선언 타입으로 한다.
		result = node->GetVarDecl()->GetType();
	}
	else if (node->GetEnumDecl())
	{
		result = node->GetEnumDecl()->GetType();
	}
	else
	{
		//std::string err = "타입 평가 오류 : " + node->GetName() + "의 타입을 알 수 없습니다.";
		//throw DumletException(node->GetToken(), err);
		assert(0 && "Can't evaluate Type");
	}

	return result;
}

std::any dumlet::TypeEvaluator::Visit(MemberRefNode* node)
{
    if (node->builtinResult) return node->builtinResult;
	std::any result;

	if (node->GetVarDecl())
	{
		// 변수 참조의 타입은, 선언 타입으로 한다.
		result = node->GetVarDecl()->GetType();
	}
	else if (node->GetEnumDecl())
	{
		result = node->GetEnumDecl()->GetType();
	}
	else
	{
		//std::string err = "타입 평가 오류 : " + node->GetName() + "의 타입을 알 수 없습니다.";
		//throw DumletException(node->GetToken(), err);
		assert(0 && "Can't evaluate Type");
	}

	return result;
}

std::any dumlet::TypeEvaluator::Visit(IntegerLiteralNode* node)
{
	std::any result;
	result = context_->GetIntTy();
	return result;
}

std::any dumlet::TypeEvaluator::Visit(FloatLiteralNode* node)
{
	std::any result;
	result = context_->GetFloatTy();
	return result;
}

std::any dumlet::TypeEvaluator::Visit(StringLiteralNode* node)
{
	std::any result;
	result = context_->GetStringTy();
	return result;
}

std::any dumlet::TypeEvaluator::Visit(BoolLiteralNode* node)
{
	std::any result;
	result = context_->GetBoolTy();
	return result;
}

std::any dumlet::TypeEvaluator::Visit(NullLiteralNode* node)
{
	std::any result;
	result = context_->GetObjectTy();
	return result;
}

std::any dumlet::TypeEvaluator::Visit(EnumConstantNode* node)
{
	std::any result;
	result = context_->GetIntTy();
	return result;
}

std::any dumlet::TypeEvaluator::Visit(UnaryOpNode* node)
{
	if (node->GetOp() == EBinOpKind::eBitNot)
		return BitwiseResult(node->GetOp(), Evaluate(node->GetExpr()));
	return node->GetExpr()->Accept(this);
}

std::any dumlet::TypeEvaluator::Visit(SuffixOpNode* node)
{
	std::any result;

	result = Visit(node->GetExpr());
	Type* expr = result.has_value() ? std::any_cast<Type*>(result) : nullptr;
	// 후위 증감 연산자는 int 타입만 허용
	if (expr && expr->IsIntTy())
		result = context_->GetIntTy();

	return result;
}

std::any dumlet::TypeEvaluator::Visit(NewOpNode* node)
{
	std::any result;

	result = Visit(node->GetTypeExpr());
	Type* typeexprty = result.has_value() ? std::any_cast<Type*>(result) : nullptr;
	result = typeexprty;

	return result;
}

std::any dumlet::TypeEvaluator::Visit(ClosureNode* node)
{
	std::any result;
	result = Visit(node->GetNewClosureExpr());
	return result;
}
