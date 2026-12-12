#include "stdafx.h"

#include "ASTContext.h"
#include "Sema.h"

#include "Scope.h"
#include "LocalResolver.h"
#include "ClosureResolver.h"
#include "TypeResolver.h"
#include "SemanticChecker.h"
#include "TypeChecker.h"




using namespace dumlet;

Sema::Sema(ASTContext* context) 
{ 
	context_ = context; 
	top_level_scope_ = new Scope(Scope::EScopeKind::eGlobalScope);
}

dumlet::Sema::~Sema()
{
	delete top_level_scope_;
}

void dumlet::Sema::SetASTContext(ASTContext* context)
{
	context_ = context;
}

int dumlet::Sema::AddConstToTable(LiteralNode* ln)
{
	int cidx;

	cidx = FindConstTableIndex(ln);
	if (cidx < 0)
	{
		const_table_.push_back(ln);
		cidx = const_table_.size()-1;
	}

	return cidx;
}

int dumlet::Sema::FindConstTableIndex(LiteralNode* ln)
{
	auto itr = const_table_.begin();
	for (int i = 0; i < const_table_.size(); i++, itr++)
	{
		if ((*itr)->GetNodeKind() == ln->GetNodeKind())
		{
			switch (ln->GetNodeKind())
			{
			case EAstNodeKind::eStringLiteralNode:
				{
					StringLiteralNode* ct_str = static_cast<StringLiteralNode*>(*itr);
					StringLiteralNode* in_str = static_cast<StringLiteralNode*>(ln);
					if (ct_str->GetValue() == in_str->GetValue())
						return i;
				}
				break;

			case EAstNodeKind::eIntegerLiteralNode:
			{
				IntegerLiteralNode* ct_int = static_cast<IntegerLiteralNode*>(*itr);
				IntegerLiteralNode* in_int = static_cast<IntegerLiteralNode*>(ln);
				if (ct_int->GetValue() == in_int->GetValue())
					return i;
			}
			break;

			case EAstNodeKind::eBoolLiteralNode:
			{
				BoolLiteralNode* ct_bool = static_cast<BoolLiteralNode*>(*itr);
				BoolLiteralNode* in_bool = static_cast<BoolLiteralNode*>(ln);
				if (ct_bool->GetValue() == in_bool->GetValue())
					return i;
			}
			break;

			case EAstNodeKind::eFloatLiteralNode:
			{
				FloatLiteralNode* ct_float = static_cast<FloatLiteralNode*>(*itr);
				FloatLiteralNode* in_float = static_cast<FloatLiteralNode*>(ln);
				if (ct_float->GetValue() == in_float->GetValue())
					return i;
			}
			break;

			case EAstNodeKind::eNullLiteralNode:
				return i;

			default:
				break;
			}
		}
	}

	return -1;
}

const std::vector<LiteralNode*>& dumlet::Sema::GetConstTable()
{
	return const_table_;
}

EResult Sema::Analyze()
{
	/*
	* Semantic Analysis 단계에서 해야 할 일
	* 
	1. 변수 참조 해결
		a. 구체적으로 어떤 변수를 참조하고 있는지 확정

	2. Closure 해결
		a. closure 가 발견되면 Closure 클래스로 변경 및 제반 작업을 수행

	3. 타입 참조 해결
		a. 정의되지 않은 타입을 참조하고 있는지 검사

	4. 타입 정의 해결
		a. 의미상 이상한 타입이 있는지 체크

	5. 식의 타당성 체크
		a. 실행 불가능한 식을 체크

	6. 정적 타입 체크
		a. 식의 타입을 체크하여 부정한 조작을 에러로 처리
	*/

	// 변수 참조 해결
	LocalResolver lr(this);
	if (!lr.Resolve())
		return EResult::eError;

	// Closure 해결
	ClosureResolver cr(this);
	if (!cr.Resolve())
		return EResult::eError;

	// 타입 참조, 타입 정의 해결
	TypeResolver tr(this);
	if (!tr.Resolve())
		return EResult::eError;

	// 식의 타당성 체크
	SemanticChecker sc(this);
	if (!sc.Check())
		return EResult::eError;

	// 정적 타입 체크
	TypeChecker tc(this);
	if (!tc.Check())
		return EResult::eError;

	return EResult::eSuccess;
}

