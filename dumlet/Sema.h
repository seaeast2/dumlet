#pragma once

#include "enums.h"

namespace dumlet
{
	class ASTContext;
	class Scope;
	class LiteralNode;

	// Semantic Analysis Context
	class Sema
	{
	private:
		// 상수 영역에 저장될 것들
		std::vector<LiteralNode*> const_table_; 

	public:
		ASTContext* context_;
		Scope* top_level_scope_;

	public:
		Sema(ASTContext* context);
		~Sema();

		void SetASTContext(ASTContext* context);

		int AddConstToTable(LiteralNode* ln);
		int FindConstTableIndex(LiteralNode* ln);
		const std::vector<LiteralNode*>& GetConstTable();

		// 문법 분석 실행
		EResult Analyze();
	};
}
