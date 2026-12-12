#pragma once

#include "Visitor.h"

namespace dumlet
{
	class Sema;

	/*
	타입 참조 해결
	- 변수가 참조 하고 있는 타입이 제대로 선언되어 있는지 확인한다.
	- 아직 ASTContext 에 등록되어 있지 않은 타입이나, 불완전 타입이 있으면 생성하고 등록한다.
	

	비고
	- TypeResolver 는 LocalResolver.Resolve() 수행하여 Scope tree 를 완성해 놓아야 제대로 작동한다.
	*/
	class TypeResolver : public Visitor
	{
	private:
		Sema* sema_;
		bool has_error_;

	public:
		using Visitor::Visit;

		TypeResolver() = delete;
		TypeResolver(Sema* sema);
		virtual ~TypeResolver();

		bool Resolve();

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
		virtual std::any Visit(AssignNode* node) override;
		//virtual std::any Visit(OpAssignNode* node) override;
		//virtual std::any Visit(AddressNode* node) override;
		virtual std::any Visit(CastNode* node) override;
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
		// ClassDecl, FunctionDecl 로부터 ClassType 과 
		// FunctionType 을 생성하고 ASTContext 에 등록. Scope Tree를 기반으로 탐색
		void BuildType();

		//void BuildClassType();

		// 함수 타입명 갱신. GenericType 의 instantiation 등으로 이름이 변경된 경우 반영
		void UpdateFuncTypeName();
		// 전역 함수 정의에서 FunctionType 생성
		void BuildFuncTypeInGlobal();
		// 클래스 멤버 함수 정의에서 FunctionType 생성
		void BuildFuncTypeInClass();
		// 함수 타입 생성 작업 함수
		//void BuildFuncTypeImpl(FunctionDecl* fd);

		// 미등록 ArrayType 등록, Casting 타입 처리
		void ResolveType(); // Visitor 를 기반으로 탐색

		// VarDecl 을 순회하면서 Type 이 올바른지 검사
		void ResolveVarDeclType(Scope* s);
		// void a; 같은 잘못된 변수 타입 검사
		void CheckInvalidVarDeclType(Scope* s);
		
		// Scope 순회자
		void TraverseScopes(Scope* s, void (TypeResolver::*Func)(Scope*));

		// ExprListNode 에서 Array 크기 계산
		//void CalcArrayDimSize(std::vector<int>& out_arr_dimen, ExprListNode* el, int depth);

		//void NewArrayType(NewOpNode* node);
		//void NewClassType(NewOpNode* node);
	};
}

