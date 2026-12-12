#pragma once


#include "Visitor.h"

namespace dumlet
{

	class ValueEvaluator : public Visitor
	{
	private:
		enum class EEvalMode : int
		{
			eIntMode,
			eBitOperand, // Strict int operands, without float or bool conversion.
			eFloatMode
		} mode_ = EEvalMode::eIntMode;

	public:
		using Visitor::Visit;

		ValueEvaluator();
		virtual ~ValueEvaluator() = default;

		EResult EvaluateInt(ExprNode* expr, int& out_int);
		EResult EvaluateFloat(ExprNode* expr, float& out_int);

	private:
		// TODO : ArrayRefNode, MemberRefNode, VariableNode 가 있을 경우에도 가능하도록 기능 추가

		// Decls
		//virtual std::any Visit(Decl* node) override;
		//virtual std::any Visit(VarDecl* node) override;
		//virtual std::any Visit(FunctionDecl* node) override;
		//virtual std::any Visit(ClassDecl* node) override;
		//virtual std::any Visit(DeclListNode* node) override;

		// Exprs
		//virtual std::any Visit(ExprNode* node) override;
		//virtual std::any Visit(TypeNode* node) override;
		//virtual std::any Visit(AbstractAssignNode* node) override;
		//virtual std::any Visit(AssignNode* node) override;
		//virtual std::any Visit(OpAssignNode* node) override;
		//virtual std::any Visit(AddressNode* node) override;
		//virtual std::any Visit(CastNode* node) override;
		virtual std::any Visit(BinaryOpNode* node) override;
		//virtual std::any Visit(LogicalOpNode* node) override;
		//virtual std::any Visit(CondExprNode* node) override;
		//virtual std::any Visit(FuncCallNode* node) override;
		//virtual std::any Visit(LHSNode* node) override;
		//virtual std::any Visit(ArrayRefNode* node) override;
		//virtual std::any Visit(DereferenceNode* node) override;
		//virtual std::any Visit(VariableNode* node) override;
		//virtual std::any Visit(MemberRefNode* node) override;
		//virtual std::any Visit(LiteralNode* node) override;
		virtual std::any Visit(IntegerLiteralNode* node) override;
		virtual std::any Visit(FloatLiteralNode* node) override;
		//virtual std::any Visit(StringLiteralNode* node) override;
		virtual std::any Visit(BoolLiteralNode* node) override;
		//virtual std::any Visit(NullLiteralNode* node) override;
		//virtual std::any Visit(EnumConstantNode* node) override;
		virtual std::any Visit(UnaryOpNode* node) override;
		//virtual std::any Visit(UnaryArithmeticOpNode* node) override;
		//virtual std::any Visit(PrefixOpNode* node) override;
		//virtual std::any Visit(SuffixOpNode* node) override;
		//virtual std::any Visit(NewOpNode* node) override;
		//virtual std::any Visit(DeleteOpNode* node) override;
		//virtual std::any Visit(ExprListNode* node) override;
		//virtual std::any Visit(StmtExprNode* node) override;
		//virtual std::any Visit(ClosureNode* node) override;
		//virtual std::any Visit(InstanceOfNode* node) override;


		// StmtNode
		//virtual std::any Visit(StmtNode* node) override;
		//virtual std::any Visit(BlockNode* node) override;
		//virtual std::any Visit(SwitchNode* node) override;
		//virtual std::any Visit(CaseNode* node) override;
		//virtual std::any Visit(BreakNode* node) override;
		//virtual std::any Visit(ContinueNode* node) override;
		//virtual std::any Visit(ExprStmtNode* node) override;
		//virtual std::any Visit(ForNode* node) override;
		//virtual std::any Visit(GotoNode* node) override;
		//virtual std::any Visit(IfNode* node) override;
		//virtual std::any Visit(LabelNode* node) override;
		//virtual std::any Visit(ReturnNode* node) override;
		//virtual std::any Visit(WhileNode* node) override;
		//virtual std::any Visit(DoWhileNode* node) override;
		//virtual std::any Visit(StmtListNode* node) override;
	};
}
