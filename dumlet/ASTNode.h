#pragma once
#include "frontend/SourceManager.h"

namespace dumlet
{
	class Type;
	class ExprListNode;
	class FuncCallNode;
	enum class EAstNodeKind;
	class ASTVisitor;

	// AST base node
	class ASTNode
	{
	friend class AstBuilder;
	friend class AstLifetime;
	protected:
		bool detached_ = false;
		EAstNodeKind kind_;
		ASTNode* parent_node_;
		SourceSpan token_;

	public:
		ASTNode();
		ASTNode(const ASTNode&);
		ASTNode& operator=(const ASTNode&) = default;
		virtual ~ASTNode();

		void SetNodeKind(EAstNodeKind kind);
		EAstNodeKind GetNodeKind();
		
		// AST(Abstract Syntax Tree) 상에서 트리의 역방향(leaf -> root) 탐색을 쉽게 하려는 목적으로 추가.
		void SetParentNode(ASTNode* parent);
		ASTNode* GetParentNode();

		void SetToken(SourceSpan tk);
		SourceSpan GetToken();


		bool IsStmt();
		bool IsExpr();
		bool IsDecl();
		bool IsLHS();

		virtual std::string toString();

		virtual std::any Accept(ASTVisitor* visitor);
		// 복사본 생성
		virtual ASTNode* Clone() = 0;
	};

	// Expression 을 표현하는 class
	class ExprNode : public ASTNode {
		ExprListNode* explicit_type_args_ = nullptr;
		FuncCallNode* operator_call_ = nullptr;
	public:
		// Preserve the parsed expression for diagnostics and bind its implementation once.
		// LocalResolver binds primitive string and reflection operations.
        const char* builtinSymbol = nullptr;
        Type* builtinResult = nullptr;
        void SetOperatorCall(FuncCallNode* call) { operator_call_ = call; }
		FuncCallNode* GetOperatorCall() const { return operator_call_; }
		void SetExplicitTypeArgs(ExprListNode* args) { explicit_type_args_ = args; }
		ExprListNode* GetExplicitTypeArgs() const { return explicit_type_args_; }
	private:
		bool const_ = false; // Constant expression 표시

	public:
		ExprNode() = default;
		virtual ~ExprNode() = default;

		void SetConst(bool cnst) { const_ = cnst; }
		bool IsConst() { return const_; }

		virtual std::any Accept(ASTVisitor* visitor) override;
	};

	// Statement 를 표현. Statement 는 return value 가 없는 표현식을 의미
	class StmtNode : public ASTNode
	{
	public:
		StmtNode() = default;
		virtual ~StmtNode() = default;

		virtual std::any Accept(ASTVisitor* visitor) override;
	};
	
}