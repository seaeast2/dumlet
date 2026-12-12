#pragma nce
#include "Visitor.h"


namespace dumlet
{
	/*
	* Closure 처리를 위하여 코드를 변경한다.
	*/
    class ClosureResolver : public Visitor
    {
	private:
		Sema* sema_;
		int closure_count_;
		std::stack<FunctionDecl*> cur_fd_stack_;
		//std::stack<ClassDecl*> closure_cd_stack_;

    public:
        using Visitor::Visit;

        ClosureResolver(Sema* sema);
        virtual ~ClosureResolver();

		bool Resolve();

	private:
		// Decls
		//virtual std::any Visit(Decl* node) override;
		virtual std::any Visit(VarDecl* node) override;
		virtual std::any Visit(FunctionDecl* node) override;
		virtual std::any Visit(ClassDecl* node) override;
		//virtual std::any Visit(DeclListNode* node) override;

		// Exprs
		//virtual std::any Visit(ExprNode* node) override;
		//virtual std::any Visit(TypeNode* node) override;
		//virtual std::any Visit(AbstractAssignNode* node) override;
		//virtual std::any Visit(AssignNode* node) override;
		//virtual std::any Visit(OpAssignNode* node) override;
		//virtual std::any Visit(AddressNode* node) override;
		//virtual std::any Visit(CastNode* node) override;
		//virtual std::any Visit(BinaryOpNode* node) override;
		//virtual std::any Visit(LogicalOpNode* node) override;
		//virtual std::any Visit(CondExprNode* node) override;
		virtual std::any Visit(FuncCallNode* node) override;
		//virtual std::any Visit(LHSNode* node) override;
		//virtual std::any Visit(ArrayRefNode* node) override;
		//virtual std::any Visit(DereferenceNode* node) override;
		//virtual std::any Visit(VariableNode* node) override;
		//virtual std::any Visit(MemberRefNode* node) override;
		//virtual std::any Visit(LiteralNode* node) override;
		//virtual std::any Visit(IntegerLiteralNode* node) override;
		//virtual std::any Visit(FloatLiteralNode* node) override;
		//virtual std::any Visit(StringLiteralNode* node) override;
		//virtual std::any Visit(BoolLiteralNode* node) override;
		//virtual std::any Visit(NullLiteralNode* node) override;
		//virtual std::any Visit(EnumConstantNode* node) override;
		//virtual std::any Visit(UnaryOpNode* node) override;
		//virtual std::any Visit(UnaryArithmeticOpNode* node) override;
		//virtual std::any Visit(PrefixOpNode* node) override;
		//virtual std::any Visit(SuffixOpNode* node) override;
		//virtual std::any Visit(NewOpNode* node) override;
		//virtual std::any Visit(DeleteOpNode* node) override;
		//virtual std::any Visit(ExprListNode* node) override;
		//virtual std::any Visit(StmtExprNode* node) override;
		virtual std::any Visit(ClosureNode* node) override;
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

	private:
		// 부모 노드에서 자식 노드를 변경.
		void ReplaceChild(ASTNode* parent, LHSNode* from, LHSNode* to);
		AssignNode* CreateBoxingClassAssignNode(Type* boxing_ty, VarDecl* vd);
    };
}

