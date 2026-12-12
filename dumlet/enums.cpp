#include "enums.h"

using namespace dumlet;

bool dumlet::OpKindUtil::IsBinOp(EBinOpKind kind)
{
	// binary op
	switch (kind)
	{
	case EBinOpKind::ePlus:			// +
	case EBinOpKind::eMinus:		// -
	case EBinOpKind::eMul:			// *
	case EBinOpKind::eDiv:			// /
	case EBinOpKind::eMod:			// %
		return true;
	}
	return false;
}

bool dumlet::OpKindUtil::IsLogicalOp(EBinOpKind kind)
{
	// logical op
	switch(kind)
	{
	case EBinOpKind::eLogicalAnd:	// &&
	case EBinOpKind::eLogicalOr:	// ||
	case EBinOpKind::eLogicalNot:	// !
		return true;
	}
	return false;
}

bool dumlet::OpKindUtil::IsBitOp(EBinOpKind kind)
{
	// bit op
	switch (kind)
	{
	case EBinOpKind::eBitAnd:		// &
	case EBinOpKind::eBitOr:		// |
	case EBinOpKind::eBitXor:		// ^
	case EBinOpKind::eBitNot:		// ~
	case EBinOpKind::eBitLShift:	// <<
	case EBinOpKind::eBitRShift:	// >>
		return true;
	}
	return false;
}

bool dumlet::OpKindUtil::IsUnaryOp(EBinOpKind kind)
{
	// unary op
	switch (kind)
	{
	case EBinOpKind::eUnaryAdd:		// ++
	case EBinOpKind::eUnarySub:		// --
		return true;
	}
	return false;
}

bool dumlet::OpKindUtil::IsOpAssign(EBinOpKind kind)
{
	// binary op assign
	switch (kind)
	{
	case EBinOpKind::ePlusAssign:	// +=
	case EBinOpKind::eMinusAssign:	// -=
	case EBinOpKind::eMulAssign:	// *=
	case EBinOpKind::eDivAssign:	// /=
	case EBinOpKind::eModAssign:	// %=
		return true;
	}
	return false;
}

bool dumlet::OpKindUtil::IsBitOpAssign(EBinOpKind kind)
{
	// bit op assign
	switch (kind)
	{
	case EBinOpKind::eBitAndAssign:	// &=
	case EBinOpKind::eBitOrAssign:	// |=
	case EBinOpKind::eBitXorAssign:	// ^=
	case EBinOpKind::eBitLShiftAssign: // <<=
	case EBinOpKind::eBitRShiftAssign: // >>=
		return true;
	}
	return false;
}

bool dumlet::OpKindUtil::IsCondOp(EBinOpKind kind)
{
	// Conditional op
	switch (kind)
	{
	case EBinOpKind::eEqual:		// ==
	case EBinOpKind::eNotEqual:		// !=
	case EBinOpKind::eGT:			// >
	case EBinOpKind::eLT:			// <
	case EBinOpKind::eGE:			// >=
	case EBinOpKind::eLE:			// <=
		return true;
	}
	return false;
}
