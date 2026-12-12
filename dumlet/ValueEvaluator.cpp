#include "stdafx.h"

#include "ASTContext.h"
#include "Sema.h"

#include "Scope.h"
#include "ValueEvaluator.h"
#include <climits>
#include <cstdint>

using namespace dumlet;


dumlet::ValueEvaluator::ValueEvaluator()
{

}

EResult dumlet::ValueEvaluator::EvaluateInt(ExprNode* expr, int& out_int)
{
	if (!expr)
	{
		return EResult::eError;
	}

	std::any result;
	mode_ = EEvalMode::eIntMode;


	result = expr->Accept(this);
	if (result.has_value())
	{
		out_int = std::any_cast<int>(result);
		return EResult::eSuccess;
	}

	return EResult::eFail;
}

EResult dumlet::ValueEvaluator::EvaluateFloat(ExprNode* expr, float& out_int)
{
	std::any result;
	mode_ = EEvalMode::eFloatMode;

	result = expr->Accept(this);
	if (result.has_value())
	{
		out_int = std::any_cast<float>(result);
		return EResult::eSuccess;
	}

	return EResult::eFail;
}

std::any dumlet::ValueEvaluator::Visit(BinaryOpNode* node)
{
	std::any result, result_lhs, result_rhs;

	if (mode_ != EEvalMode::eFloatMode)
	{
		const auto outerMode = mode_;
		if (OpKindUtil::IsBitOp(node->GetOp()))
			mode_ = EEvalMode::eBitOperand;
		result_lhs = node->GetLHS()->Accept(this);
		result_rhs = node->GetRHS()->Accept(this);
		mode_ = outerMode;

		if (result_lhs.has_value() && result_rhs.has_value())
		{
			const int64_t lhs = std::any_cast<int>(result_lhs);
			const int64_t rhs = std::any_cast<int>(result_rhs);

			// Enum initializers can be evaluated before semantic checking.
			// Widen before operating, including INT_MIN / -1.
			int64_t value;
			switch (node->GetOp())
			{
			case EBinOpKind::ePlus:
				value = lhs + rhs;
				break;
			case EBinOpKind::eMinus:
				value = lhs - rhs;
				break;
			case EBinOpKind::eMul:
				value = lhs * rhs;
				break;
			case EBinOpKind::eDiv:
				if (rhs == 0) return {};
				value = lhs / rhs;
				break;
			case EBinOpKind::eMod:
				if (rhs == 0) return {};
				value = lhs % rhs;
				break;
			case EBinOpKind::eBitAnd:
				value = lhs & rhs;
				break;
			case EBinOpKind::eBitOr:
				value = lhs | rhs;
				break;
			case EBinOpKind::eBitXor:
				value = lhs ^ rhs;
				break;
			case EBinOpKind::eBitLShift:
				if (rhs < 0 || rhs >= 32) return {};
				// Shift unsigned bits and map the result back to signed i32.
				value = static_cast<uint32_t>(lhs) << rhs;
				if (value > INT32_MAX) value -= int64_t{1} << 32;
				break;
			case EBinOpKind::eBitRShift:
				if (rhs < 0 || rhs >= 32) return {};
				// Sign-extend without shifting a negative C++ operand.
				value = lhs < 0 ? ~(~lhs >> rhs) : lhs >> rhs;
				break;
			default:
				return {};
			}
			if (value < INT_MIN || value > INT_MAX) return {};
			result = static_cast<int>(value);
		}
	}
	else
	{
		result_lhs = node->GetLHS()->Accept(this);
		result_rhs = node->GetRHS()->Accept(this);

		if (result_lhs.has_value() && result_rhs.has_value())
		{
			float lhs = std::any_cast<float>(result_lhs);
			float rhs = std::any_cast<float>(result_rhs);

			// 4가지 연산 이외에는 부정 조작으로 취급하면 빈 result 반환
			switch (node->GetOp())
			{
			case EBinOpKind::ePlus:
				result = lhs + rhs;
				break;
			case EBinOpKind::eMinus:
				result = lhs - rhs;
				break;
			case EBinOpKind::eMul:
				result = lhs * rhs;
				break;
			case EBinOpKind::eDiv:
				result = lhs / rhs;
				break;
			default:
				break;
			}
		}
	}

	return result;
}

std::any dumlet::ValueEvaluator::Visit(IntegerLiteralNode* node)
{
	std::any result;

	if (mode_ != EEvalMode::eFloatMode)
	{
		result = (int)node->GetValue();
	}
	else
	{
		result = (float)node->GetValue();
	}

	return result;
}

std::any dumlet::ValueEvaluator::Visit(FloatLiteralNode* node)
{
	if (mode_ == EEvalMode::eBitOperand) return {};
	std::any result;

	if (mode_ == EEvalMode::eIntMode)
	{
		const double value = node->GetValue();
		if (!(value >= INT_MIN && value <= INT_MAX)) return {};
		result = (int)node->GetValue();
	}
	else
	{
		result = (float)node->GetValue();
	}

	return result;
}

std::any dumlet::ValueEvaluator::Visit(BoolLiteralNode* node)
{
	if (mode_ == EEvalMode::eBitOperand) return {};
	std::any result;

	if (mode_ == EEvalMode::eIntMode)
	{
		result = (int)node->GetValue();
	}
	else
	{
		result = (float)node->GetValue();
	}

	return result;
}

std::any dumlet::ValueEvaluator::Visit(UnaryOpNode* node)
{
	std::any result;
	const auto outerMode = mode_;
	if (mode_ == EEvalMode::eIntMode && node->GetOp() == EBinOpKind::eBitNot)
		mode_ = EEvalMode::eBitOperand;
	result = node->GetExpr()->Accept(this);
	mode_ = outerMode;
	if (result.has_value())
	{
		if (mode_ != EEvalMode::eFloatMode)
		{
			int value = std::any_cast<int>(result);
			if (node->GetOp() == EBinOpKind::ePlus)
			{
				// 아무것도 안함.
			}
			else if (node->GetOp() == EBinOpKind::eMinus)
			{
				if (value == INT_MIN) return {};
				value = -value;
				result = value;
			}
			else if (node->GetOp() == EBinOpKind::eBitNot)
			{
				result = ~value;
			}
			else
			{
				// 음수, 양수 이외의 조작은 부정조작이라 비어있는 result 넘김
				result.reset();
			}
		}
		else
		{
			float value = std::any_cast<float>(result);
			if (node->GetOp() == EBinOpKind::ePlus)
			{
				// 아무것도 안함.
			}
			else if (node->GetOp() == EBinOpKind::eMinus)
			{
				value = -value; 
				result = value;
			}
			else
			{
				// 음수, 양수 이외의 조작은 부정조작이라 비어있는 result 넘김
				result.reset();
			}
		}
	}

	return result;
}

