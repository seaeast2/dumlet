#pragma once

#include "ASTNode.h"

namespace dumlet
{
	class VarDecl;
	class ExprNode;
	class Scope;
	class ExprListNode;
	class DeclListNode;
	class LabelNode;

	// {} : Block Node
	class BlockNode : public StmtNode
	{
	protected:
		std::vector<VarDecl*> variables_;
		std::vector<StmtNode*> stmts_;

		// Sema 이후에 설정 =====================
		Scope* local_scope_;
		// Block Scope 를 벗어나기 전에 해야 할 작업 등록
		std::vector<StmtNode*> finalize_actions_; 
		
	public:
		BlockNode();
		virtual ~BlockNode();

		void AddVarDecl(VarDecl* vd);
		std::vector<VarDecl*>& GetVarDecls();

		void AddStmt(StmtNode* sn);
		std::vector<StmtNode*>& GetStmts();
		void PushFrontStmt(StmtNode* sn); // body 의 선두에 stmt 추가

		void SetScope(Scope* s);
		Scope* GetScope();

		void AddFinalizeAction(StmtNode* stmt);
		std::vector<StmtNode*>& GetFinalizeActions();

		// utility 함수들
		bool IsLastReturnNode();
		void Clear();// variable, stmt 삭제

		// body 중간에 return 이나 break 가 존재 하는지 여부
		bool HasReturnOrBreak();

		virtual std::string toString() override;
		virtual ASTNode* Clone() override;
	};

	// case
	class CaseNode : public StmtNode
	{
	private:
		std::vector<StmtNode*> labels_; // switch labels
		std::vector<VarDecl*> variables_;
		std::vector<StmtNode*> stmts_; // 실행 블록

		// Sema 이후에 설정 =====================
		Scope* local_scope_;
		std::vector<StmtNode*> finalize_actions_;
		int bb_count_{ -1 }; // label 의 bb 번호

	public:
		CaseNode();
		CaseNode(std::vector<StmtNode*>& labels, std::vector<StmtNode*>& stmts);
		virtual ~CaseNode() = default;

		void AddLabel(StmtNode* label);
		void SetLabels(std::vector<StmtNode*>& labels);
		std::vector<StmtNode*>& GetLabels();

		void AddVarDecl(VarDecl* vd);
		std::vector<VarDecl*>& GetVarDecls();

		void AddStmt(StmtNode* stmt);
		void SetStmts(std::vector<StmtNode*>& stmts);
		std::vector<StmtNode*>& GetStmts();

		void SetScope(Scope* s);
		Scope* GetScope();
		std::vector<StmtNode*>& GetFinalizeActions() { return finalize_actions_; }

		void SetBBCount(int bbc);
		int GetBBCount();

		bool IsDefault(); // default case 를 보유하고 있는지 여부

		void Clear(); // labels_, variables_, stmts_ 삭제

		virtual std::string toString() override;
		virtual ASTNode* Clone() override;
	};

	// switch
	class SwitchNode : public StmtNode
	{
	private:
		ExprNode* cond_;
		std::vector<CaseNode*> cases_;
		CaseNode* default_case_{nullptr};

		//int label_cnt_{-1}; // label 개수
	public:
		SwitchNode() = delete;
		SwitchNode(ExprNode* cond, std::vector<CaseNode*> cases = std::vector<CaseNode*>{});
		virtual ~SwitchNode() = default;

		void SetCond(ExprNode* cond);
		ExprNode* GetCond();

		void AddCase(CaseNode* cn);
		void SetCases(std::vector<CaseNode*>& cases);
		std::vector<CaseNode*>& GetCases();

		void SetDefaultCase(CaseNode* default_case);
		CaseNode* GetDefaultCase();

		std::vector<LabelNode*> GetAllLabels(); // 모든 label의 목록

		void Clear();

		virtual std::string toString() override;
		virtual ASTNode* Clone() override;
	};

	// break 문
	class BreakNode : public StmtNode
	{
	private:
		std::string label_id_;
		
		// TODO : LabelNode 는 Semantic Analysis 단계에서 구성 하도록 하자. 
		// 구체적으로 할 일은 AST 를 순회하면서 LabelNode 를 수집하고, 
		// 이름이 매칭되는 LabelNode 을 아래에 설정 해주면 된다.
		StmtNode* label_; 

		// Block Scope 를 벗어나기 전에 해야 할 작업 등록
		std::vector<StmtNode*> finalize_actions_;
	public:
		BreakNode();
		BreakNode(std::string label_id, StmtNode* label = nullptr);
		virtual ~BreakNode() = default;

		void SetLabelID(std::string label_id);
		std::string GetLabelID();

		void SetLabel(StmtNode* label);
		StmtNode* GetLabel();

		void AddFinalizeAction(StmtNode* stmt);
		std::vector<StmtNode*>& GetFinalizeActions();

		virtual std::string toString() override;
		virtual ASTNode* Clone() override;
	};

	// continue
	class ContinueNode : public StmtNode
	{
		std::string label_id_;

		// TODO : LabelNode 는 Semantic Analysis 단계에서 구성 하도록 하자. 
		// 구체적으로 할 일은 AST 를 순회하면서 LabelNode 를 수집하고, 
		// 이름이 매칭되는 LabelNode 을 아래에 설정 해주면 된다.
		StmtNode* label_;

		// Block Scope 를 벗어나기 전에 해야 할 작업 등록
		std::vector<StmtNode*> finalize_actions_;

	public:
		ContinueNode();
		ContinueNode(std::string label_id, StmtNode* label = nullptr);
		virtual ~ContinueNode() = default;

		void SetLabelID(std::string label_id);
		std::string GetLabelID();

		void SetLabel(StmtNode * label);
		StmtNode* GetLabel();

		void AddFinalizeAction(StmtNode* stmt);
		std::vector<StmtNode*>& GetFinalizeActions();

		virtual std::string toString() override;
		virtual ASTNode* Clone() override;
	};

	// ExprNode to StmtNode
	class ExprStmtNode : public StmtNode
	{
	private:
		ExprNode* expr_;
	public:
		ExprStmtNode() = delete;
		ExprStmtNode(ExprNode* expr);
		virtual ~ExprStmtNode() = default;

		void SetExpr(ExprNode* expr);
		ExprNode* GetExpr();

		virtual std::string toString() override;
		virtual ASTNode* Clone() override;
	};

	// for
	class ForNode : public StmtNode
	{
	private:
		// for문의 init 구문은 변수 선언 or 표현식 두가지 형태가 있다.
		// 두가지 형태를 분리하여 저장 하도록 한다.
		// ex) for(int i = 0, a = 20; i < 10; i++)
		std::vector<VarDecl*> init_vds_;
		std::vector<ExprNode*> init_exprs_;
		ExprNode* cond_;
		StmtNode* inc_;
		StmtNode* body_;

		// Sema 이후에 설정 =====================
		Scope* local_scope_;
		std::vector<StmtNode*> finalize_actions_;

	public:
		ForNode();
		virtual ~ForNode() = default;

		void AddInitVarDecl(VarDecl* init_vd);
        // Retain the range even when only syntax analysis is requested.
        ExprNode* GetIterable() const { return iterable_; }
        void SetIterable(ExprNode* expr) { iterable_ = expr; }
    private:
        ExprNode* iterable_ = nullptr;
    public:
		std::vector<VarDecl*>& GetInitVarDecls();

		void AddInitExpr(ExprNode* init_expr);
		std::vector<ExprNode*>& GetInitExprs();

		void SetCond(ExprNode* cond);
		ExprNode* GetCond();

		void SetInc(StmtNode* inc);
		StmtNode* GetInc();

		void SetBody(StmtNode* body);
		StmtNode* GetBody();

		void SetScope(Scope* s);
		Scope* GetScope();
		std::vector<StmtNode*>& GetFinalizeActions() { return finalize_actions_; }

		void Clear();

		virtual std::string toString() override;
		virtual ASTNode* Clone() override;
	};

	// TODO : 삭제 예정
	class GotoNode : public StmtNode
	{
	public:
		GotoNode() = default;
		virtual ~GotoNode() = default;
	};

	// if
	class IfNode : public StmtNode
	{
	private:
		bool arc_delete_guard_ = false;
		ExprNode* cond_; // 조건

		StmtNode* then_body_; // then
		StmtNode* else_body_; // else

	public:
		void MarkArcDeleteGuard() { arc_delete_guard_ = true; }
		bool IsArcDeleteGuard() const { return arc_delete_guard_; }

		IfNode() = delete;
		IfNode(ExprNode* cond, StmtNode* then_body, StmtNode* else_body);
		virtual ~IfNode() = default;

		void SetCond(ExprNode* cond);
		ExprNode* GetCond();

		void SetThenBody(StmtNode* then_body);
		StmtNode* GetThenBody();

		void SetElseBody(StmtNode* else_body);
		StmtNode* GetElseBody();

		virtual std::string toString() override;
		virtual ASTNode* Clone() override;
	};

	// switch label
	class LabelNode : public StmtNode
	{
	public:
		enum class ELabelNodeKind : int
		{
			eCase, // switch-case
			eDefualt, // switch-default
			eLabel  // 일반 label
		};

	private:
		ELabelNodeKind label_kind_;
		std::string name_;
		ExprNode* expr_name_; // label 이름이 표현식 으로 주어 졌을 때.
		StmtNode* stmt_; // label 뒤에 따라오는 statement 

		// Sema 이후에 설정 =====================
		int bb_count_{-1}; // label 의 bb 번호

	public:
		LabelNode() = delete;
		LabelNode(ELabelNodeKind label_kind, std::string name = std::string{}, ExprNode* expr_name = nullptr, StmtNode* stmt = nullptr);
		virtual ~LabelNode() = default;

		void SetLabelNodeKind(ELabelNodeKind label_kind);
		ELabelNodeKind GetLabelNodeKind();

		void SetName(std::string name);
		std::string GetName();

		void SetExprName(ExprNode* expr_name);
		ExprNode* GetExprName();

		void SetStmt(StmtNode* stmt);
		StmtNode* GetStmt();

		void SetBBCount(int bbc);
		int GetBBCount();

		virtual std::string toString() override;
		virtual ASTNode* Clone() override;
	};

	// return
	class ReturnNode : public StmtNode
	{
	private:
		ExprNode* expr_;

		// LocalResolver 에서 추가 =================
		// return 전에 종료시 해야 할 작업들을 추가
		std::vector<StmtNode*> finalize_actions_;

	public:
		ReturnNode();
		ReturnNode(ExprNode* expr);
		virtual ~ReturnNode() = default;

		void SetExpr(ExprNode* expr);
		ExprNode* GetExpr();

		void AddFinalizeAction(StmtNode* stmt);
		std::vector<StmtNode*>& GetFinalizeActions();

		virtual std::string toString() override;
		virtual ASTNode* Clone() override;
	};


	// while
	class WhileNode : public StmtNode
	{
	private:
		ExprNode* cond_;
		StmtNode* body_;

		// Sema 이후에 설정 =====================
		Scope* local_scope_;

	public:
		WhileNode() = delete;
		WhileNode(ExprNode* cond, StmtNode* body);
		virtual ~WhileNode() = default;

		void SetCond(ExprNode* cond);
		ExprNode* GetCond();

		void SetBody(StmtNode* body);
		StmtNode* GetBody();

		void SetScope(Scope* s);
		Scope* GetScope();

		virtual std::string toString() override;
		virtual ASTNode* Clone() override;
	};

	// do-while
	class DoWhileNode : public StmtNode
	{
	private:
		ExprNode* cond_;
		StmtNode* body_;

		// Sema 이후에 설정 =====================
		Scope* local_scope_;

	public:
		DoWhileNode() = delete;
		DoWhileNode(ExprNode* cond, StmtNode* body);
		virtual ~DoWhileNode() = default;

		void SetCond(ExprNode * cond);
		ExprNode* GetCond();

		void SetBody(StmtNode * body);
		StmtNode* GetBody();

		void SetScope(Scope* s);
		Scope* GetScope();

		virtual std::string toString() override;
		virtual ASTNode* Clone() override;
	};

	class StmtListNode : public StmtNode
	{
	public:
		enum class EStmtListNodeKind : int
		{
			eCase,
			eField, // class field
			eNone
		} list_kind_ = EStmtListNodeKind::eNone;

		std::vector<StmtNode*> items_;

	public:
		StmtListNode();
		StmtListNode(EStmtListNodeKind list_kind);
		virtual ~StmtListNode();

		void SetStmtListKind(EStmtListNodeKind list_kind) { list_kind_ = list_kind; }
		EStmtListNodeKind GetStmtListKind() { return list_kind_; }

		void AddStmt(StmtNode* item);
		void SetStmts(std::vector<StmtNode*>& items);
		std::vector<StmtNode*>& GetStmts() { return items_; }

		bool IsEmpty();
		int Size();
		void Clear();

		StmtNode* operator[] (int index);

		virtual std::string toString() override;
		virtual ASTNode* Clone() override;
	};

	/*
	delete 연산자의 역할
		1. 소멸자 호출
		2. 내장함수 void vmfree() 호출

	참고
		- 소멸자도 생성자와 동일하게, 기본 클래스의 소멸자를 호출 해야 함.
	*/
	class DeleteOpNode : public StmtNode
	{
	private:
		ExprNode* expr_; // 삭제할 대상

		// Sema 단계에서 설정됨 =============================
		FunctionDecl* dtor_decl_; // 소멸자

		// LocalResolver 에서 추가 =================
		// return 전에 종료시 해야 할 작업들을 추가
		std::vector<StmtNode*> finalize_actions_;

	public:
		DeleteOpNode() = delete;
		DeleteOpNode(ExprNode* expr);
		virtual ~DeleteOpNode() = default;

		void SetExpr(ExprNode* expr);
		ExprNode* GetExpr();

		void SetDtorDecl(FunctionDecl* dtor_decl);
		FunctionDecl* GetDtorDecl();

		void AddFinalizeAction(StmtNode* stmt);
		std::vector<StmtNode*>& GetFinalizeActions();

		virtual std::string toString() override;
		virtual ASTNode* Clone() override;
	};
}
