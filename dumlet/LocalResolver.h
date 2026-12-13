#pragma once

#include "Visitor.h"

namespace dumlet
{
	class Sema;
	class ScopeStack;
	

	/*
	* 변수 참조 해결
	* - 구체적으로 소스중에 나오는 변수들을 선언과 연결시키는 작업이다.
	* ex) int a;
	*     ...
	*     a = 20; // 이곳의 변수 a 는 앞에 있는 선언 int a; 와 연결을 해야 뒷부분의 작업을 쉽게 할 수 있다.
	*/
	class LocalResolver : public Visitor
	{
	private:
		Sema* sema_;
		ScopeStack* ss_;
		std::stack<FunctionDecl*> cur_fd_stack_;
		std::stack<ClassDecl*> closure_cd_stack_;
		bool has_error_;
		// Captures can be discovered after a branch that exits the variable's scope.
		std::vector<std::pair<VarDecl*, std::vector<StmtNode*>*>> pending_box_exits_;

	public:
		using Visitor::Visit;

		LocalResolver(Sema* sema);
		virtual ~LocalResolver();

		bool Resolve();

	private:
		struct GenericInstance
		{
			GenericFunctionDecl* declaration;
			std::vector<Type*> arguments;
			FunctionDecl* function;
		};
		std::vector<GenericInstance> instances_;
		FunctionDecl* InstantiateMethod(GenericFunctionDecl* generic, std::vector<Type*>& types);
		ClassDecl* BindAncestor(MemberRefNode* member);
		std::any ResolveAncestor(FuncCallNode* call, MemberRefNode* member, ClassDecl* ancestor);

		bool ValidateOperators();
		std::any ResolveOperator(ExprNode* node, const std::string& name,
			const std::vector<ExprNode*>& operands, FuncCallNode* direct = nullptr);
		static bool IsOperatorName(const std::string& name);
		static void CheckAssignmentTarget(ExprNode* target);

	private:
		
		// Decls
		//virtual std::any Visit(Decl* node) override;
		virtual std::any Visit(VarDecl* node) override;
		virtual std::any Visit(FunctionDecl* node) override;
		virtual std::any Visit(ClassDecl* node) override;
		//virtual std::any Visit(DeclListNode* node) override;

		// Exprs
		virtual std::any Visit(ExprNode* node) override;
		virtual std::any Visit(TypeNode* node) override;
		//virtual std::any Visit(AbstractAssignNode* node) override;
		virtual std::any Visit(AssignNode* node) override;
		virtual std::any Visit(OpAssignNode* node) override;
		//virtual std::any Visit(AddressNode* node) override;
		//virtual std::any Visit(CastNode* node) override;
		virtual std::any Visit(BinaryOpNode* node) override;
		//virtual std::any Visit(LogicalOpNode* node) override;
		//virtual std::any Visit(CondExprNode* node) override;
		virtual std::any Visit(FuncCallNode* node) override;
		//virtual std::any Visit(LHSNode* node) override;
		virtual std::any Visit(ArrayRefNode* node) override;
		//virtual std::any Visit(DereferenceNode* node) override;
		virtual std::any Visit(VariableNode* node) override;
		virtual std::any Visit(MemberRefNode* node) override;
		//virtual std::any Visit(LiteralNode* node) override;
		//virtual std::any Visit(IntegerLiteralNode* node) override;
		//virtual std::any Visit(FloatLiteralNode* node) override;
		virtual std::any Visit(StringLiteralNode* node) override;
		//virtual std::any Visit(BoolLiteralNode* node) override;
		//virtual std::any Visit(NullLiteralNode* node) override;
		//virtual std::any Visit(EnumConstantNode* node) override;
		virtual std::any Visit(UnaryOpNode* node) override;
		//virtual std::any Visit(UnaryArithmeticOpNode* node) override;
		//virtual std::any Visit(PrefixOpNode* node) override;
		virtual std::any Visit(SuffixOpNode* node) override;
		virtual std::any Visit(NewOpNode* node) override;
		virtual std::any Visit(DeleteOpNode* node) override;
		//virtual std::any Visit(ExprListNode* node) override;
		//virtual std::any Visit(StmtExprNode* node) override;
		virtual std::any Visit(ClosureNode* node) override;
		//virtual std::any Visit(InstanceOfNode* node) override;


		//// StmtNode
		//virtual std::any Visit(StmtNode* node) override;
		virtual std::any Visit(BlockNode* node) override;
		//virtual std::any Visit(SwitchNode* node) override;
		virtual std::any Visit(CaseNode* node) override;
		virtual std::any Visit(BreakNode* node) override;
		virtual std::any Visit(ContinueNode* node) override;
		//virtual std::any Visit(ExprStmtNode* node) override;
		virtual std::any Visit(ForNode* node) override;
		//virtual std::any Visit(GotoNode* node) override;
		//virtual std::any Visit(IfNode* node) override;
		//virtual std::any Visit(LabelNode* node) override;
		virtual std::any Visit(ReturnNode* node) override;
		virtual std::any Visit(WhileNode* node) override;
		virtual std::any Visit(DoWhileNode* node) override;
		//virtual std::any Visit(StmtListNode* node) override;
		

	private:
		// Scope 기반 일반 함수 추론
		FunctionDecl* DeduceFuncInScope(FuncCallNode* node, std::string func_name);
		// class 멤버 함수 기반 일반 함수 추론
		FunctionDecl* DeduceFuncInClassMember(ClassDecl* cd, FuncCallNode* node, std::string func_name);
		// 생성자 추론 : 가장 적절한 생성자 추론
		FunctionDecl* DeduceCtor(ClassDecl* cd, std::vector<ExprNode*>& args);
		// 일반 함수 추론 구현
		FunctionDecl* DeduceFuncImpl(std::vector<FunctionDecl*>& candiate_fds, std::vector<ExprNode*>& args);
		// Scope 기반 generic 함수 추론
		FunctionDecl* DeduceGenericFuncInScope(FuncCallNode* node, std::string func_name);
		// class 멤버 함수 기반 generic 함수 추론
		FunctionDecl* DeduceGenericFuncInClassMember(ClassDecl* cd, FuncCallNode* node, std::string func_name);
		// generic 함수 추론 구현
		FunctionDecl* DeduceGenericFuncImpl(std::vector<GenericFunctionDecl*>& candiate_gfds, std::vector<ExprNode*>& args);

		// TODO : 아래 함수들은 클래스 추출하기 리팩터링을 해야 함.
		// 타입 인자 추측
		std::vector<std::pair<GenericType*, Type*>> DeduceTypeArguments(std::vector<GenericType*>& type_params, std::vector<Type*>& generic_param_tys, std::vector<Type*>& arg_tys);
		// 타입 인자 추측 (재귀적으로 탐색)
		std::vector<std::pair<GenericType*, Type*>> DeduceTypeArgumentsImpl(std::vector<GenericType*>& type_params, Type* generic_param_ty, Type* arg_ty);
		// 입력된 타입이 Type parameter 가 맞는지 여부 반환
		bool IsTypeParam(std::vector<GenericType*>& type_params, GenericType* type_param_candidate);
		// 입력된 타입이 Type parameter 매칭 테이블이 이미 존재 하는지 여부 반환
		bool HasTypeParamArgTyPair(std::vector<std::pair<GenericType*, Type*>>& type_param_arg_ty_pairs, GenericType* gt);
		// Type parameter 순서로 된 Type Arguments 를 얻는다.
		std::vector<Type*> GetTypeArgumentInOrder(std::vector<GenericType*>& type_params, std::vector<std::pair<GenericType*, Type*>>& type_param_arg_ty_pairs);

		// ExprListNode 에서 Array 크기 계산
		void CalcArrayDimSize(std::vector<int>& out_arr_dimen, ExprListNode* el, int depth);
		void NewArrayType(NewOpNode* node);
		void NewClassType(NewOpNode* node);

		ClassDecl* GetClassDeclFromType(Type* type);
		EnumDecl* GetEnumDeclFromType(Type* type);

		// Closure 관련 함수들 =======================================
		/*
		* Closure 호출 해결
		call_node : 함수 호출의 이름에 해당하는 노드. VariableNode or MemberRefNode
		closure_decl : Closure 변수 정의
		func_name : 호출함수 이름
		*/
		FunctionDecl* ResolveClosureCall(LHSNode* call_name, FuncCallNode* call, VarDecl* closure_decl);
		// Closure 포획변수가 인자로 되어 있는 생성자 생성
		FunctionDecl* CreateClosureCtor(ClassType* closure_ty, ClassDecl* closure_cd);
		FunctionDecl* CreateClosureCtorImpl(ClassDecl* mother_cd, TypeNode* retty, std::vector<VarDecl*>& params);

		// 클로저에서 변수 포획
		void CaptureVariable(VariableNode* node);
		VarDecl* CaptureReceiver(Type* type, ClassDecl* closure = nullptr);
		// 클로저에서 멤버 함수 호출을 위해 클래스 캡쳐. cty : 캡쳐할 class 의 타입
		void CaptureClassForFunc(ClassType* cty, VariableNode* func_name);

		// local, ARC 관련 함수들 =======================================
		/*
		* 아래 코드를 만들어줌
		if (aa != null)
			delete aa;
		*/
		IfNode* CreateIfNotNullThenDelete(VarDecl* local_vd);
		/*
		* delete 후에 자동으로 null 초기화 코드를 만들어 줌.
		delete aa; 
		aa = null; 
		*/
		AssignNode* CreateAssignNull(ExprNode* expr);
		AssignNode* CreateAssignNull(VarDecl* vd, bool is_this);

		// incref() 호출 생성
		FuncCallNode* CreateIncRefCall(ExprNode* expr);

		void AppendCleanup(std::vector<StmtNode*>& actions, const std::vector<VarDecl*>& locals);
		void AppendFunctionCleanup(std::vector<StmtNode*>& actions);
		// clearmem() 호출 생성
		FuncCallNode* CreateClearMemCall();
	};
}
