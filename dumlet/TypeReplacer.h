#pragma once

#include "Visitor.h"

namespace dumlet
{

	/*
	* 타입 치환기
	*	- Type parameter 를 Type argument 로 대체하는 클래스
	*	T a; => int a;
	*/
	class TypeReplacer : public Visitor {
	private:
		ASTContext* context_;
		bool defer_class_types_ = false;
		std::map<std::string, Type*> type_pairs_;

		bool is_in_generic_function_decl_; // 현재 GenericFunctionDecl 내부를 처리중인지 여부

	public:
		using Visitor::Visit;

		TypeReplacer(ASTContext* context);
		virtual ~TypeReplacer();
		
		// 타입 파라미터, 인자 쌍 설정
		void SetTypeParamsArgsPair(std::vector<GenericType*>& type_params, std::vector<Type*>& type_args);
		// 교환 실행
		void Replace(Decl* target);

		// 실질적인 타입 변경 수행
		Type* ReplaceType(GenericType* param_ty);

	private:
		// GenericType 내부에 타입 파라미터(T, S)가 있는지 검사. 있으면 오류
		bool HasTypeParam(Type* ty);

		Type* ReplaceTypeImpl(GenericType* param_ty);


	private:
		// Decls
		//virtual std::any Visit(Decl* node) override;
		virtual std::any Visit(VarDecl* node) override;
		virtual std::any Visit(FunctionDecl* node) override;
		virtual std::any Visit(GenericFunctionDecl* node) override;
		virtual std::any Visit(ClassDecl* node) override;
		//virtual std::any Visit(DeclListNode* node) override;

		// Exprs
		//virtual std::any Visit(ExprNode* node) override;
		virtual std::any Visit(TypeNode* node) override;
		//virtual std::any Visit(AbstractAssignNode* node) override;
		//virtual std::any Visit(AssignNode* node) override;
		//virtual std::any Visit(OpAssignNode* node) override;
		//virtual std::any Visit(AddressNode* node) override;
		//virtual std::any Visit(CastNode* node) override;
		//virtual std::any Visit(BinaryOpNode* node) override;
		//virtual std::any Visit(LogicalOpNode* node) override;
		//virtual std::any Visit(CondExprNode* node) override;
		//virtual std::any Visit(FuncCallNode* node) override;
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
		//virtual std::any Visit(ClosureNode* node) override;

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