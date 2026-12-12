#pragma once
#include "Visitor.h"


namespace dumlet
{
	class ASTNode;
	class Sema;
	class Scope;
	class ClassDecl;

	namespace debug {
		class DebugObjWriter;
	}

	/*
	Naming rules
		global variable : $g_name
		local variable : %name 
		temp variable : %t0, %t1 ...
		constant or imm : 0 234 
		Function : $func_name
	*/
	class QBEIRGen : public Visitor
	{
	private:
		Sema* sema_;
		std::ostringstream t_os_; // type out stream
		std::ostringstream f_os_; // function front out stream
		std::ostringstream b_os_; // function back out stream

		std::ostringstream r_os_; // result = f_os_ + b_os_
		std::ostringstream g_os_; // 전역변수 초기화 스트림
		Scope* cur_scope_; // symbol table

		std::stack<int> break_bb_; // break 로 탈출 할 때 나가야 하는 bb #
		std::stack<int> continue_bb_; // continue 로 탈출 할 때 되돌려야 하는 bb #

		int target_bit_; // TODO : compile option 으로 target bit 을 선택할 수 있도록 하기

		ClassDecl* cur_cd_;
		FunctionDecl* cur_fd_;
		int last_dbg_line_; // 마지막 디버그 line

		debug::DebugObjWriter* debug_writer_; // 디버그 정보 json 출력기

	public:
		using Visitor::Visit;

		QBEIRGen(Sema* sema);
		virtual ~QBEIRGen();

		void Generate();

		void WriteDebugInfo(std::string filename);

		std::ostringstream& GetTypeStream();
		std::ostringstream& GetIRStream();
		std::ostringstream& GetGlobalStream();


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


		// StmtNode
		//virtual std::any Visit(StmtNode* node) override;
		virtual std::any Visit(BlockNode* node) override;
		virtual std::any Visit(SwitchNode* node) override;
		virtual std::any Visit(CaseNode* node) override;
		virtual std::any Visit(BreakNode* node) override;
		virtual std::any Visit(ContinueNode* node) override;
		virtual std::any Visit(ExprStmtNode* node) override;
		virtual std::any Visit(ForNode* node) override;
		//virtual std::any Visit(GotoNode* node) override;
		virtual std::any Visit(IfNode* node) override;
		//virtual std::any Visit(LabelNode* node) override;
		virtual std::any Visit(ReturnNode* node) override;
		virtual std::any Visit(WhileNode* node) override;
		virtual std::any Visit(DoWhileNode* node) override;
		//virtual std::any Visit(StmtListNode* node) override;

	private:
		// get/set =================================
		void set_last_dbg_line(int last_dbg_line);
		int last_dbg_line();

		// 유틸리티 함수들 =========================
		// Type 을 IR type 으로 변환
		char ConvertType(Type* ty);
		// prefix 가 있는 변수 이름 생성
		std::string CreateVarName(ASTNode* node, std::string prefix = "");
		// 임시 변수 생성, t0, t1 ...
		std::string CreateTempVar(int param_cnt = -1);// 파라미터를 생성할 경우 param_cnt 를 넣어서 파라미터부터 숫자가 카운트 되도록 한다.
		// std::any 에서 내용물 꺼내오기
		std::string GetResult(std::any& res, std::string error_msg);
		// null 가능한 std::any 에서 내용물 꺼내오기
		std::string GetResultNullable(std::any& res, std::string error_msg);
		// 입력 변수가 포인터 타입일 경우 dereferencing. 아래 ir type table 참고
		std::string GetDeref(std::string var);

		// 논리 and, or 의 처리
		void EmitCondExpr(ExprNode* cond, int true_bb, int false_bb);
	std::string EmitChoice(ExprNode* cond, ExprNode* then_expr, ExprNode* else_expr);
	std::string EmitBinary(BinaryOpNode* node);
		// 상수 table 방출
		void EmitConstTable();
		// vtable 정보 생성
		void BuildVTableInfo();
		void BuildVTableInfoImpl(ClassDecl* cd);
		// vtable 방출
		void EmitVTables2();
		// class type 방출
		void EmitClassType(ClassType* cty);
		// 함수 호출 방출
		std::string EmitFuncCall(char ret_ty, std::string func_name, std::vector<std::string>& avs, bool is_indirect_call);
		// case label 방출
		std::string EmitCaseLabel(ExprNode* label);
		// 배열 초기화문 방출
		void EmitArrayInit(ArrayType* aty, ExprListNode* node, std::string arr_alloc, int depth, int offset);
		// thunk 함수 방출
		void EmitThunkFunc(FunctionDecl* node);
		// interface 소멸자 thunk 함수 방출
		void EmitDtorThunkFunc(ClassDecl* mother_cd, ClassDecl* interface_cd);
		// class의 메모리 할당시 vtable 정보 채우기 방출
		void EmitVtableOffsetStore(const std::string& alloc_var, const std::string& class_name);

		/*
		ir type table
		can : canonical type 
		ptr : pointer type
		+------+---+---+
		|type  |can|ptr|
		+======+===+===+
		|int   | w | x |
		|long  | l | m |
		|float | s | t |
		|double| d | e |
		+------+---+---+
		*/
		bool IsPtrIRTy(char t); // pointer ir type 여부
		bool IsFloatIRTy(char t); // ir 이 float(single) type 여부
		char ConvertPtrToCanIRTy(char t); // 원본타입(canonical type) 얻기. ptr => can
		char ConvertCanToPtrIRTy(char t); // 포인터타입 얻기. can => ptr
		char GetPtrIRTy(); // 32bit : w, 64bit : l
		int GetPtrIRTySize(); // 32bit : 4, 64bit : 8

		// VarDecl 에서 Closure 의 FunctionDecl 얻기
		FunctionDecl* GetClosureFDFromVD(VarDecl* vd);

		// body 중간에 return, break 가 있을 경우 skip 해야 하는지 여부 반환
		bool HasReturnOrBreak(StmtNode* body);

		// 디버그 위치정보 dgbloc 출력
		void EmitDbgLoc(ASTNode* node);

	};

}

