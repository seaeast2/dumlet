#pragma once
#include "ASTVisitor.h"


namespace dumlet
{
	class ASTContext;

    class ASTPrinter : public ASTVisitor
    {

	public:
		ASTPrinter() = default;
		virtual ~ASTPrinter() = default;

		void Print(ASTContext* context);

		// Decls
		virtual std::any Visit(Decl* node) { return std::any(); }
		virtual std::any Visit(VarDecl* node) override;
		virtual std::any Visit(FunctionDecl* node) override;
		virtual std::any Visit(GenericFunctionDecl* node) override;
		virtual std::any Visit(EnumDecl* node) override;
		virtual std::any Visit(ClassDecl* node) override;
		virtual std::any Visit(GenericClassDecl* node) { return std::any(); }
		virtual std::any Visit(DeclListNode* node) { return std::any(); }

		// Exprs
		virtual std::any Visit(ExprNode* node) { return std::any(); }
		virtual std::any Visit(TypeNode* node) { return std::any(); }
		virtual std::any Visit(AbstractAssignNode* node) { return std::any(); }
		virtual std::any Visit(AssignNode* node) { return std::any(); }
		virtual std::any Visit(OpAssignNode* node) { return std::any(); }
		//virtual std::any Visit(AddressNode* node) { return std::any(); }
		virtual std::any Visit(CastNode* node) { return std::any(); }
		virtual std::any Visit(BinaryOpNode* node) { return std::any(); }
		//virtual std::any Visit(LogicalOpNode* node) { return std::any(); }
		virtual std::any Visit(CondExprNode* node) { return std::any(); }
		virtual std::any Visit(FuncCallNode* node) { return std::any(); }
		virtual std::any Visit(LHSNode* node) { return std::any(); }
		virtual std::any Visit(ArrayRefNode* node) { return std::any(); }
		//virtual std::any Visit(DereferenceNode* node) { return std::any(); }
		virtual std::any Visit(VariableNode* node) { return std::any(); }
		virtual std::any Visit(MemberRefNode* node) { return std::any(); }
		virtual std::any Visit(LiteralNode* node) { return std::any(); }
		virtual std::any Visit(IntegerLiteralNode* node) { return std::any(); }
		virtual std::any Visit(FloatLiteralNode* node) { return std::any(); }
		virtual std::any Visit(StringLiteralNode* node) { return std::any(); }
		virtual std::any Visit(BoolLiteralNode* node) { return std::any(); }
		virtual std::any Visit(NullLiteralNode* node) { return std::any(); }
		virtual std::any Visit(EnumConstantNode* node) { return std::any(); }
		virtual std::any Visit(UnaryOpNode* node) { return std::any(); }
		virtual std::any Visit(UnaryArithmeticOpNode* node) { return std::any(); }
		//virtual std::any Visit(PrefixOpNode* node) { return std::any(); }
		virtual std::any Visit(SuffixOpNode* node) { return std::any(); }
		virtual std::any Visit(NewOpNode* node) { return std::any(); };
		virtual std::any Visit(DeleteOpNode* node) { return std::any(); }
		virtual std::any Visit(ExprListNode* node) { return std::any(); }
		virtual std::any Visit(StmtExprNode* node) { return std::any(); }
		virtual std::any Visit(ClosureNode* node) { return std::any(); }
		virtual std::any Visit(IsNode* node) { return std::any(); }
		virtual std::any Visit(TypeOfNode* node) { return std::any(); }
		virtual std::any Visit(AwaitNode* node) { return std::any(); }
		

		// StmtNode
		virtual std::any Visit(StmtNode* node) { return std::any(); }
		virtual std::any Visit(BlockNode* node) { return std::any(); }
		virtual std::any Visit(SwitchNode* node) { return std::any(); }
		virtual std::any Visit(CaseNode* node) { return std::any(); }
		virtual std::any Visit(BreakNode* node) { return std::any(); }
		virtual std::any Visit(ContinueNode* node) { return std::any(); }
		virtual std::any Visit(ExprStmtNode* node) { return std::any(); }
		virtual std::any Visit(ForNode* node) { return std::any(); }
		virtual std::any Visit(GotoNode* node) { return std::any(); }
		virtual std::any Visit(IfNode* node) { return std::any(); }
		virtual std::any Visit(LabelNode* node) { return std::any(); }
		virtual std::any Visit(ReturnNode* node) { return std::any(); }
		virtual std::any Visit(WhileNode* node) { return std::any(); }
		virtual std::any Visit(DoWhileNode* node) { return std::any(); }
		virtual std::any Visit(StmtListNode* node) { return std::any(); }
    };
}


