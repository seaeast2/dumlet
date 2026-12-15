#pragma once
#include "frontend/SourceManager.h"

#include "Visitor.h"
#include <set>

namespace dumlet
{
	class ASTContext;
	class TypeReplacer;
	class ClassDecl;
	class GenericClassDecl;

	// Instantiation 의 주체가 되는 클래스
	// 세부적인 기능은 다른 클래스에 위임 하지만, 전체적인 흐름은 이곳에서 관리한다.
	class GenericsInstantiator : public Visitor
	{
	public:
		ASTContext* context_;

	private:
		SourceSpan cur_err_token_;
		std::deque<ClassDecl*> worklist_for_classes_;
		bool has_error_;
		std::set<GenericClassDecl*> resolving_;

	public:
		using Visitor::Visit;

		GenericsInstantiator(ASTContext* context);
		virtual ~GenericsInstantiator() = default;

		// ASTContext 에 등록된 객체 전체를 instantiation 한다.
		bool Instantiate();
		// type argument 로 generic function 을 instantiation 한다.
		FunctionDecl* Instantiate(GenericFunctionDecl* gfd, std::vector<Type*>& type_arguments, SourceSpan use);

	private:
		Type* ResolvePattern(Type* pattern, TypeReplacer& substitutions);
		void CheckBounds(std::vector<GenericType*>& params, std::vector<Type*>& args, TypeReplacer& substitutions);
		// Type Parameter 가 없는 GenericClassDecl => ClassDecl 변환
		ClassDecl* ConvertNoneGenericClassDeclToClassDecl(GenericClassDecl* gcd);
		// ClassDecl 에 암시적인 생성자/소멸자 설정
		void SetupCtorDtor(ClassDecl* in_cd);
		// ClassDecl 설정
		void SetupClassDecl(ClassDecl* new_cd, GenericClassDecl* gcd, TypeReplacer& substitutions);
		// gtv 가 mother_gcd 의 Type Variable 인지 여부
		bool IsTypeVar(GenericClassDecl * mother_gcd, GenericType * in_gtv);
		// GenericType 의 instantiation 실행
		Type* InstantiateType(GenericType* type_arg);
		// GenericClassDecl => ClassDecl, GenericClassDecl 를 ClassDecl 로 실체화
		ClassDecl* InstantiateGenericClassDecl(GenericClassDecl* gcd, std::vector<Type*>& type_args, TypeReplacer& substitutions);
		// GenericFunctionDecl => FunctionDecl, GenericFunctionDecl 를 FunctionDecl 로 실체화
		FunctionDecl* InstantiateGenericFunctionDecl(GenericFunctionDecl* gfd, std::vector<Type*>& type_args);
		// ClassDecl 의 member method 들에 this pointer 설정
		void SetThisPtrToClassDeclMethods(ClassType* cty, ClassDecl* cd);
		// Generic 함수명 생성
		std::string GenInstantiatedFunctionName(std::string func_name, std::vector<Type*>& type_args);

	private:
		// Decls
		//virtual std::any Visit(Decl* node) override;
		virtual std::any Visit(VarDecl* node) override;
		virtual std::any Visit(FunctionDecl* node) override;
		//virtual std::any Visit(GenericFunctionDecl* node) override;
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