#pragma once

#include "ASTNode.h"


namespace dumlet
{
	class Type;
	class VarDecl;
	class FunctionDecl;
	class EnumDecl;
	class ClassDecl;
	enum class EAstNodeKind;
	enum class EBinOpKind;
	class ExprListNode;
	class Constant;

	class TypeNode : public ExprNode
	{
	protected:
		Type* type_ = nullptr;

	public:
		TypeNode() = delete;
		TypeNode(Type* type);
		virtual ~TypeNode() = default;

		void SetType(Type* type) { type_ = type; }
		Type* GetType() { return type_; }

		int GetSize();

		virtual std::string toString() override;

		virtual ASTNode* Clone() override;

		bool operator==(const TypeNode& other) const;
		bool operator!=(const TypeNode& other) const;
	};

	class AbstractAssignNode : public ExprNode
	{
	public:
		AbstractAssignNode() = default;
		virtual ~AbstractAssignNode() = default;
	};

	// = : assign 표현
	class AssignNode : public AbstractAssignNode {
	protected:
		ExprNode* lhs_ = nullptr; // 할당문 왼쪽 표현
		ExprNode* rhs_ = nullptr; // 할당문 오른쪽 표현

		bool do_arc_; // ARC 처리 여부
	public:
		bool declarationInitializer = false;
		AssignNode() = delete;
		AssignNode(ExprNode* lhs, ExprNode* rhs);

		virtual ~AssignNode() = default;

		void SetLHS(ExprNode* lhs);
		ExprNode* GetLHS();
		void SetRHS(ExprNode* rhs);
		ExprNode* GetRHS();

		void SetDoArc(bool arc);
		bool DoArc();

		virtual std::string toString() override;
		virtual ASTNode* Clone() override;
	};

	// +=, -=, *=, /= : op assign 표현
	class OpAssignNode : public AbstractAssignNode {
	private:
		EBinOpKind op_; // Operation 종류
		ExprNode* lhs_ = nullptr; // 할당문 왼쪽 표현
		ExprNode* rhs_ = nullptr; // 할당문 오른쪽 표현

	public:
		OpAssignNode() = delete;
		OpAssignNode(EBinOpKind op, ExprNode* lhs, ExprNode* rhs);
		virtual ~OpAssignNode() = default;

		void SetOp(EBinOpKind op);
		EBinOpKind GetOp();
		void SetLHS(ExprNode* lhs);
		ExprNode* GetLHS();
		void SetRHS(ExprNode* rhs);
		ExprNode* GetRHS();

		virtual std::string toString() override;
		virtual ASTNode* Clone() override;
	};
	
	// & 주소 얻기 연산
	// TODO : 삭제 예정
	/*class AddressNode : public ExprNode
	{
	public:
		AddressNode() = default;
		virtual ~AddressNode() = default;
	};*/

	// (int)a : 타입 캐스팅
	class CastNode : public ExprNode
	{
	private:
		TypeNode* cast_type_;
		ExprNode* expr_; // base expression

	public:
		CastNode() = delete;
		CastNode(TypeNode* cast_type, ExprNode* expr);
		virtual ~CastNode() = default;

		void SetCastType(TypeNode* cast_type);
		TypeNode* GetCastType();

		void SetExpr(ExprNode* expr);
		ExprNode* GetExpr();

		virtual std::string toString() override;
		virtual ASTNode* Clone() override;
	};


	// +, -, *, / 연산
	class BinaryOpNode : public ExprNode
	{
	protected:
		EBinOpKind op_;
		ExprNode *lhs_, *rhs_;
		//Type* type_;

	public:
		BinaryOpNode();
		BinaryOpNode(EBinOpKind op, ExprNode* lhs, ExprNode* rhs);
		virtual ~BinaryOpNode() = default;

		void SetOp(EBinOpKind op);
		EBinOpKind GetOp();
		void SetLHS(ExprNode* lhs);
		ExprNode* GetLHS();
		void SetRHS(ExprNode* rhs);
		ExprNode* GetRHS();

		// toString() 구현
		virtual std::string toString() override;
		virtual ASTNode* Clone() override;
	};

	// &&, || : 논리연산, 굳이 필요 없을 것 같음. 왜 따로 만들었지?
	// TODO : 나중에 필요없으면 삭제 요망
	/*class LogicalOpNode : public BinaryOpNode
	{
	public:
		LogicalOpNode();
		virtual ~LogicalOpNode() = default;
	};*/

	// '?:' : 삼항연산자
	class CondExprNode : public ExprNode
	{
	private:
		ExprNode* cond_;
		ExprNode* then_expr_;
		ExprNode* else_expr_;

	public:
		CondExprNode() = delete;
		CondExprNode(ExprNode* cond, ExprNode* then_expr, ExprNode* else_expr);
		virtual ~CondExprNode() = default;

		void SetCond(ExprNode* cond);
		ExprNode* GetCond();
		void SetThenExpr(ExprNode* then_expr);
		ExprNode* GetThenExpr();
		void SetElseExpr(ExprNode* else_expr);
		ExprNode* GetElseExpr();

		virtual std::string toString() override;
		virtual ASTNode* Clone() override;
	};

	// test() : 함수호출
	class FuncCallNode : public ExprNode
	{
	private:
		/*
		func_expr_ 로 올수 있는 Node 는 다음과 같다.
			VariableNode : printf() 같은 일반 함수일 경우
			MemberRefNode : aa.foo() 같은 클래스의 멤버 함수일 경우
		*/
		ExprNode* func_expr_;
		//std::vector<ExprNode*> args_;
		ExprListNode* args_; // ExprListNode

		// Sema 단계에서 연결 ==========================
		FunctionDecl* func_decl_; // 연결된 함수 정의. Local Resolver 에서 해결되지 않으면, Closure Resolver 에서 해결한다.
		VarDecl* closure_; // 해당 호출이 Closure의 호출일 경우 설정. AssignNode 가 나올 때 마다 ClosureResolver 에서 처리한다.

	public:
		FuncCallNode() = delete;
		bool implicitArcCall = false;
		// Non-null only for a source-qualified ancestor call. The implementation
		// in func_decl_ can belong to an even earlier base.
		ClassDecl* qualifiedAncestor = nullptr;
		FuncCallNode(ExprNode* func_expr, ExprListNode* args);
		virtual ~FuncCallNode() = default;

		void SetFuncExpr(ExprNode* func_expr);
		ExprNode* GetFuncExpr();

		void SetArgs(ExprListNode* args);
		ExprListNode* GetArgs();

		void AddArg(ExprNode* arg);
		ExprNode* GetArg(int index);

		void SetFuncDecl(FunctionDecl* fd);
		FunctionDecl* GetFuncDecl();

		void SetClosureVarDecl(VarDecl* vd);
		VarDecl* GetClosureVarDecl();

		virtual std::string toString() override;
		virtual ASTNode* Clone() override;
	};


	// 왼쪽 값 표현. 
	// 이것들은 IR Generation 을 수행 할 때 메모리에 할당된다.
	class LHSNode : public ExprNode
	{
	protected:
		std::string name_;

		// Sema 단계에서 연결 =============================
		VarDecl* var_decl_; // 이 변수 선언 노드. 
		EnumDecl* enum_decl_; // class 가 아닌 enum 선언일 경우
		
		bool func_call_; 

	public:
		LHSNode();
		virtual ~LHSNode() = default;

		void SetName(std::string name);
		std::string GetName();

		void SetVarDecl(VarDecl* vd); // VarDecl 은 재할당 금지
		void ResetVarDecl(); // 재할당을 위해서 미리 nullptr 로 초기화
		VarDecl* GetVarDecl();

		void SetEnumDecl(EnumDecl* ed);
		EnumDecl* GetEnumDecl();

		/*
			a.b.hello(); 처럼 하위 노드가 멤버 함수 호출 일때,
			AST Node 구조는 아래와 같이 형성된다.
			이 때 FuncCallNode 의 바로 위에 껴있는 MemberRefNode 에서
			인식하기 위해 아래 func_call_ 로 표시한다.

			FuncCallNode : ()
				MemberRefNode : .hello <== 여기 처리
					MemberRefNode : .b
						VariableNode : a
		*/
		void SetFuncCall(bool fc);
		bool IsFuncCall();
	};

	// a[3] : array elelemt 접근 표현
	class ArrayRefNode : public LHSNode
	{
	private:
		// name_expr_ 로 올 수 있는 것은
		//		ArrayRefNode : a[][] , 다중 배열 
		//		VariableNode : a[], 1차원 배열
		//		MemberRefNode : aa.bb[], 멤버 접근 배열
		ExprNode* name_expr_; // array base

		ExprNode* index_expr_; // array index

	public:
		ArrayRefNode() = delete;
		ArrayRefNode(ExprNode* name_expr, ExprNode* index_expr);
		virtual ~ArrayRefNode() = default;

		void SetNameExpr(ExprNode* name_expr);
		ExprNode* GetNameExpr();

		void SetIndexExpr(ExprNode* index);
		ExprNode* GetIndexExpr();

		// 현재 배열 참조 노드의 차원수를 리턴
		int GetDimension(); // ex) a[2][3] : 2, a[3] : 1, a[2][1][0] : 3

		virtual std::string toString() override;
		virtual ASTNode* Clone() override;
	};

	// *a = 10 : lvalue 에서 값 꺼내기/넣기. 위치에 따라서 행동이 다름.
	// 포인터가 없는 언어라 필요가 없을 것 같음.
	// TODO : 나중에 필요없으면 삭제 요망
	/*class DereferenceNode : public LHSNode
	{
	public:
		DereferenceNode() = default;
		virtual ~DereferenceNode() = default;
	};*/

	// 변수 Expression
	// a = 10; // 변수 값 할당시 lvalue 으로 사용됨
	// b = a; // 변수 값 참조시 lvalue to rvalue 으로 사용됨
	class VariableNode : public LHSNode
	{
	private:
		// 이 변수가 같은 class method 안에서 class field에 접근 할 때 true
		// IR emit 할 때 this 접근 코드를 추가로 emit 한다.
		bool this_;

		// ClosureResolver 에서 사용
		bool dont_spread_v_; // Boxing 멤버 .v_ 로 펼쳐지지 않도록 설정
		bool spread_this_; // 캡쳐된 클래스 멤버변수로서 this_ 로 펼침
	public:
		VariableNode() = delete;
		VariableNode(std::string name);
		virtual ~VariableNode() = default;

		ClassDecl* GetMotherClass(); // 상속이 아닌 포함관계일 때 모 클래스

		// class 멤버 변수일 경우 true 로 셋팅
		void SetThis(bool ths);
		bool GetThis();

		// Boxing 변수 .v_ 펼치지 않도록 설정
		void SetDontSpreadV(bool v);
		bool GetDontSpreadV();

		void SetIsCapturedClass(bool v);
		bool IsCapturedClass();

		virtual std::string toString() override;
		virtual ASTNode* Clone() override;
	};

	// class/struct 멤버 참조.
	// a.b.c
	class MemberRefNode : public LHSNode
	{
	private:
		// parent_expr_ 로 올 수 있는 것은
		// VariableNode, MemberRefNode, ArrayRefNode, FuncCallNode
		ExprNode* parent_expr_;

		// 뒤에 따라 붙는 노드 종류
		// nullptr, MemberRefNode, ArrayRefNode, FuncCallNode
		ExprNode* child_expr_;
		
	public:
		MemberRefNode() = delete;
		MemberRefNode(ExprNode* parent_expr, std::string name);
		virtual ~MemberRefNode() = default;

		// 부모 표현식
		void SetParentExpr(ExprNode* parent_expr);
		ExprNode* GetParentExpr();

		void SetChildExpr(ExprNode* child_expr);
		ExprNode* GetChildExpr();

		virtual std::string toString() override;
		virtual ASTNode* Clone() override;
	};


	class LiteralNode : public ExprNode
	{
	private:
		int const_tbl_idx_; // constant table index

	public:
		LiteralNode();
		virtual ~LiteralNode() = default;

		void SetConstantIndex(int idx);
		int GetConstantIndex();
	};

	class IntegerLiteralNode : public LiteralNode
	{
	private:
		int value_;
	
	public:
		IntegerLiteralNode();
		IntegerLiteralNode(int v);
		virtual ~IntegerLiteralNode() = default;

		void SetValue(int v) { value_ = v; }
		int GetValue() { return value_; }

		virtual std::string toString() override;
		virtual ASTNode* Clone() override;
	};

	class FloatLiteralNode : public LiteralNode
	{
	private:
		float value_;

	public:
		FloatLiteralNode();
		FloatLiteralNode(float v);
		virtual ~FloatLiteralNode() = default;

		void SetValue(float v) { value_ = v; }
		float GetValue() { return value_; }

		virtual std::string toString() override;
		virtual ASTNode* Clone() override;
	};

	class StringLiteralNode : public LiteralNode
	{
	private:
		std::string value_;

	public:
		StringLiteralNode();
		StringLiteralNode(std::string v);
		virtual ~StringLiteralNode() = default;

		void SetValue(std::string v) { value_ = v; }
		std::string GetValue() { return value_; }

		virtual std::string toString() override;
		virtual ASTNode* Clone() override;
	};

	class BoolLiteralNode : public LiteralNode
	{
	private:
		bool value_;

	public:
		BoolLiteralNode();
		BoolLiteralNode(bool v);
		virtual ~BoolLiteralNode() = default;

		void SetValue(bool v) { value_ = v; }
		bool GetValue() { return value_; }

		virtual std::string toString() override;
		virtual ASTNode* Clone() override;
	};

	class NullLiteralNode : public LiteralNode
	{
	public:
		NullLiteralNode();
		virtual ~NullLiteralNode() = default;

		virtual std::string toString() override;
		virtual ASTNode* Clone() override;
	};

	// Enum 원소
	class EnumConstantNode : public LiteralNode
	{
	private:
		std::string key_; // enum 이름
		ExprNode* value_; // enum 이름에 대응하는 값

	public:
		EnumConstantNode() = delete;
		EnumConstantNode(std::string key, ExprNode* value);
		virtual ~EnumConstantNode() = default;

		EnumDecl* GetEnumClass();

		void SetKey(std::string key);
		std::string GetKey();

		void SetValue(ExprNode* value);
		ExprNode* GetValue();

		virtual std::string toString() override;
		virtual ASTNode* Clone() override;
	};

	// +a, -a : 단항 연산자 추상 클래스
	class UnaryOpNode : public ExprNode
	{
	protected:
		EBinOpKind op_;
		ExprNode* expr_;

	public:
		UnaryOpNode();
		UnaryOpNode(EBinOpKind op, ExprNode* expr);
		virtual ~UnaryOpNode() = default;

		void SetOp(EBinOpKind op);
		EBinOpKind GetOp();

		void SetExpr(ExprNode* expr);
		ExprNode* GetExpr();

		virtual std::string toString() override;
		virtual ASTNode* Clone() override;
	};

	// ++, -- 등의 단항 연산자 추상 클래스
	class UnaryArithmeticOpNode : public UnaryOpNode
	{
	public:
		UnaryArithmeticOpNode() = default;
		virtual ~UnaryArithmeticOpNode() = default;
	};

	//  ++a, --a : 접두 단항 연산자, 
	// TODO : 삭제예정. dumlet 에서는 ++a, --a 가 없으므로 구현 안할 수도 있음.
	/*class PrefixOpNode : public UnaryArithmeticOpNode
	{
	public:
		PrefixOpNode() = default;
		virtual ~PrefixOpNode() = default;
	};*/

	// a-- : 접미 단항 연산자
	class SuffixOpNode : public UnaryArithmeticOpNode
	{
	public:
		SuffixOpNode() = delete;
		SuffixOpNode(EBinOpKind op, ExprNode* expr);
		virtual ~SuffixOpNode() = default;

		virtual std::string toString() override;
		virtual ASTNode* Clone() override;
	};

	// Heap references point at the first data field. Relative to that address,
	// -4 holds refcount/vtable count, -8 the type ID, -12 the primary vtable.
	// Additional interface vtables follow at -16, -20, ...
	class NewOpNode : public ExprNode
	{
	private:
		ExprNode* type_expr_; // 할당할 타입 표현식

		// initializer
		// 1. array 초기화
		//	{1, 2, 3} 형태
		// 2. class 초기화
		//	(a, b[2], 3) 형태
		ExprNode* init_expr_; // 초기화 표현식

		// Sema 단계에서 설정됨 =============================
		FunctionDecl* ctor_decl_; // 생성자

	public:
		NewOpNode() = delete;
		NewOpNode(ExprNode* type_expr, ExprNode* init_expr);
		virtual ~NewOpNode() = default;

		void SetTypeExpr(ExprNode* type_expr);
		ExprNode* GetTypeExpr();

		void SetInitExpr(ExprNode* init_expr);
		ExprNode* GetInitExpr();

		void SetCtorDecl(FunctionDecl* ctor_decl);
		FunctionDecl* GetCtorDecl();

		virtual std::string toString() override;
		virtual ASTNode* Clone() override;
	};

	

	// 배열 초기화, 파라메터 리스트등...
	// int[] a = {1, 10, b, foo(), 20 };
	class ExprListNode : public ExprNode
	{
	public:
		enum class EExprListNodeKind : int
		{
			eArrayInitializer,
			eArguments,
			eForInit,
			eTypeList,
			eGenericTypeList,
			eNone
		} list_kind_ = EExprListNodeKind::eNone;

		std::vector<ExprNode*> items_;

	public:
		ExprListNode() = delete;
		ExprListNode(EExprListNodeKind list_kind);

		virtual ~ExprListNode() = default;

		void SetExprListKind(EExprListNodeKind list_kind);
		EExprListNodeKind GetExprListKind();

		void AddExpr(ExprNode* item);
		void SetExprs(std::vector<ExprNode*> items);
		std::vector<ExprNode*>& GetExprs();
		void Clear();

		bool IsEmpty();
		int Size();

		ExprNode* operator[] (int index);

		virtual std::string toString() override;
		virtual ASTNode* Clone() override;
	};

	// StmtNode to ExprNode Wrapper
	class StmtExprNode : public ExprNode
	{
	private:
		StmtNode* stmt_;
	public:
		StmtExprNode() = delete;
		StmtExprNode(StmtNode* stmt);
		virtual ~StmtExprNode() = default;

		void SetStmt(StmtNode* stmt);
		StmtNode* GetStmt();

		virtual std::string toString() override;
		virtual ASTNode* Clone() override;
	};

	// Closure 표현식
	class ClosureNode : public ExprNode
	{
	private:
		// Closure 클래스 정의. AST 구축시 설정됨
		class GenericClassDecl* closure_gcd_;
		// Generics 처리후 closure_gcd_ => closure_cd_ 변환됨
		ClassDecl* closure_cd_;
		// Clousre 생성 표현식. ClosureResolver 에서 생성됨
		ExprNode* new_closure_expr_; // new Closure.1()

	public:
		ClosureNode();
		virtual ~ClosureNode();

		// 원시 ClassDecl
		void SetClosureGenericClassDecl(GenericClassDecl* gcd);
		GenericClassDecl* GetClosureGenericClassDecl();

		// Generics 처리를 끝낸 ClassDecl
		void SetClosureClassDecl(ClassDecl* cd);
		ClassDecl* GetClosureClassDecl();

		// Closure 생성 표현식
		void SetNewClosureExpr(ExprNode* e);
		ExprNode* GetNewClosureExpr();

		// Closure 생성 표현식 생성
		NewOpNode* CreateNewClosure(ClassType* closure_ty, bool is_outermost_closure_node);

		virtual std::string toString() override;
		virtual ASTNode* Clone() override;
	};

	class AwaitNode : public ExprNode
	{
		ExprNode* operand_;
	public:
		explicit AwaitNode(ExprNode* operand);
		ExprNode* GetExpr() const { return operand_; }
		std::string toString() override;
		ASTNode* Clone() override;
	};

	class TypeOfNode : public ExprNode
	{
		TypeNode* type_node_;
	public:
		explicit TypeOfNode(TypeNode* type);
		TypeNode* GetTypeNode() const { return type_node_; }
		std::string toString() override;
		ASTNode* Clone() override;
	};

	class IsNode : public ExprNode
{
	ExprNode* expr_;
	TypeNode* type_node_;

public:
	IsNode(ExprNode* expr, TypeNode* type);
		void SetExpr(ExprNode* expr) { expr_ = expr; expr->SetParentNode(this); }
	ExprNode* GetExpr() const { return expr_; }
	TypeNode* GetTypeNode() const { return type_node_; }

	virtual std::string toString() override;
		virtual ASTNode* Clone() override;
	};
}
