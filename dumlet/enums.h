#pragma once

namespace dumlet
{
	enum class ETypeKind : int
	{
		eNone,
		ePrimitiveType,
		eObjectType,
		eClassType,
		eArrayType,
		eFunctionType,
		eEnumType,
		eGenericType,
	};

	/*enum class ETypeModifier : int
	{
		eNone,
		eConst
	};*/

	/*
	* 추가/삭제시 수정 위치 목록
	* 1. enums.h
	* 2. ASTNode.cpp toString(), Accept(), IsDecl(), IsExpr(), IsStmt()
	* 3. ASTVisitor.h 
	* 4. IRGen.h 
	* 5. LocalResolver.h
	* 6. ASTPrinter.h
	*/
	enum class EAstNodeKind : int
	{
		eNodeBase = 0,	// error
		// Decls
		eVarDecl,
		eFunctionDecl,
		eGenericFunctionDecl,
		eEnumDecl,
		eClassDecl,
		eGenericClassDecl,
		eDeclListNode,

		// ExprNode
		eExprNode,
		eTypeNode,
		eAbstractAssignNode,
		eAssignNode,
		eOpAssignNode,
		//eAddressNode,
		eCastNode,
		eBinaryOpNode,
		//eLogicalOpNode,
		eCondExprNode,
		eFuncCallNode,
		eLHSNode,
		eArrayRefNode,
		//eDereferenceNode,
		eVariableNode,
		eMemberRefNode,
		eLiteralNode,
		eIntegerLiteralNode,
		eFloatLiteralNode,
		eStringLiteralNode,
		eBoolLiteralNode,
		eNullLiteralNode,
		eEnumConstantNode,
		eUnaryOpNode,
		eUnaryArithmeticOpNode,
		//ePrefixOpNode,
		eSuffixOpNode,
		eNewOpNode,
		eExprListNode,
		eStmtExprNode,
		eClosureNode,
		eIsNode,
		eTypeOfNode,
		eAwaitNode,
		
		// StmtNode
		eStmtNode,
		eBlockNode,
		eSwitchNode,
		eCaseNode,
		eBreakNode,
		eContinueNode,
		eExprStmtNode,
		eForNode,
		eGotoNode,
		eIfNode,
		eLabelNode,
		eReturnNode,
		eWhileNode,
		eDoWhileNode,
		eStmtListNode,
		eDeleteOpNode
	};

	enum class EResult : int
	{
		eError = -1,
		eFail = 0,
		eSuccess = 1
	};

	enum class EBinOpKind : int
	{
		// binary op
		ePlus = 0,			// +
		eMinus,			// -
		eMul,			// *
		eDiv,			// /
		eMod,			// %

		// logical op
		eLogicalAnd,	// &&
		eLogicalOr,		// ||
		eLogicalNot,	// !

		// bit op
		eBitAnd,		// &
		eBitOr,			// |
		eBitXor,		// ^
		eBitNot,		// ~
		eBitLShift,		// <<
		eBitRShift,		// >>

		// unary op
		eUnaryAdd,		// ++
		eUnarySub,		// --

		// assign
		eAssign,		// =

		// binary op assign
		ePlusAssign,	// +=
		eMinusAssign,	// -=
		eMulAssign,		// *=
		eDivAssign,		// /=
		eModAssign,		// %=
		
		// bit op assign
		eBitAndAssign,	// &=
		eBitOrAssign,	// |=
		eBitXorAssign,	// ^=
		// TODO : eBitNotAssign 추가 요망
		eBitLShiftAssign, // <<=
		eBitRShiftAssign, // >>=

		// Conditional op
		eEqual,			// ==
		eNotEqual,		// !=
		eGT,			// >
		eLT,			// <
		eGE,			// >=
		eLE,			// <=

		// 3항 연산자
		eCondExpr,		// ?:

		eNone			// unselected
	};

	class OpKindUtil
	{
	public:
		static bool IsBinOp(EBinOpKind kind);
		static bool IsLogicalOp(EBinOpKind kind);
		static bool IsBitOp(EBinOpKind kind);

		static bool IsUnaryOp(EBinOpKind kind);

		static bool IsOpAssign(EBinOpKind kind);
		static bool IsBitOpAssign(EBinOpKind kind);

		static bool IsCondOp(EBinOpKind kind);
	};
}
