#pragma once

#include "Visitor.h"

namespace dumlet
{
	class Sema;
	enum class EBinOpKind : int;

	/*
	* ExprNode의 type 을 리턴한다.
	* - ExprNode 내부에 type 변환이 있을 경우 casting 타입을 고려하여 최종 타입을 리턴한다.
	*/
	class TypeEvaluator : public Visitor
	{
	private:
		//Sema* sema_;
		ASTContext* context_;

	public:
		using Visitor::Visit;

		TypeEvaluator(ASTContext* context);
		virtual ~TypeEvaluator();

		// expr 에 해당하는 type 을 반환
		Type* Evaluate(ExprNode* expr);

		// expr 을 cmpty 으로 평가 가능 여부를 반환
		bool CanEvaluate(Type* cmpty, ExprNode* expr);

		// Shared by overload resolution and the final type checker.
		static Type* BitwiseResult(EBinOpKind op, Type* lhs, Type* rhs = nullptr);

	private:

		// Decls
		//virtual std::any Visit(Decl* node) override;
		//virtual std::any Visit(VarDecl* node) override;
		//virtual std::any Visit(FunctionDecl* node) override;
		//virtual std::any Visit(ClassDecl* node) override;
		//virtual std::any Visit(DeclListNode* node) override;

		// Exprs
		virtual std::any Visit(ExprNode* node) override;
		virtual std::any Visit(TypeNode* node) override;
		//virtual std::any Visit(AbstractAssignNode* node) override;
		virtual std::any Visit(AssignNode* node) override;
		virtual std::any Visit(OpAssignNode* node) override;
		//virtual std::any Visit(AddressNode* node) override;
		virtual std::any Visit(CastNode* node) override;
		virtual std::any Visit(BinaryOpNode* node) override;
		//virtual std::any Visit(LogicalOpNode* node) override;
		virtual std::any Visit(CondExprNode* node) override;
		virtual std::any Visit(FuncCallNode* node) override;
		//virtual std::any Visit(LHSNode* node) override;
		virtual std::any Visit(ArrayRefNode* node) override;
		//virtual std::any Visit(DereferenceNode* node) override;
		virtual std::any Visit(VariableNode* node) override;
		virtual std::any Visit(MemberRefNode* node) override;
		//virtual std::any Visit(LiteralNode* node) override;
		virtual std::any Visit(IntegerLiteralNode* node) override;
		virtual std::any Visit(FloatLiteralNode* node) override;
		virtual std::any Visit(StringLiteralNode* node) override;
		virtual std::any Visit(BoolLiteralNode* node) override;
		virtual std::any Visit(NullLiteralNode* node) override;
		virtual std::any Visit(EnumConstantNode* node) override;
		virtual std::any Visit(UnaryOpNode* node) override;
		//virtual std::any Visit(UnaryArithmeticOpNode* node) override;
		//virtual std::any Visit(PrefixOpNode* node) override;
		virtual std::any Visit(SuffixOpNode* node) override;
		virtual std::any Visit(NewOpNode* node) override;
		//virtual std::any Visit(DeleteOpNode* node) override;
		//virtual std::any Visit(ExprListNode* node) override;
		//virtual std::any Visit(StmtExprNode* node) override;
		virtual std::any Visit(ClosureNode* node) override;
		virtual std::any Visit(IsNode* node) override;
		virtual std::any Visit(TypeOfNode* node) override;
		virtual std::any Visit(AwaitNode* node) override;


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
