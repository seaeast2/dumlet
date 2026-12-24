#include "stdafx.h"

#include "ASTContext.h"
#include "Sema.h"

#include "Scope.h"
#include "SemanticChecker.h"

using namespace dumlet;

dumlet::SemanticChecker::SemanticChecker(Sema* sema)
{
	sema_ = sema;
	cur_func_ = nullptr;
	has_error_ = false;
}

dumlet::SemanticChecker::~SemanticChecker()
{
}

bool dumlet::SemanticChecker::Check()
{
#ifdef _DEBUG_PRINT_SEMANTICCHECKER
	DEBUG_PRINT("SemanticChecker::Check()");
#endif

	auto& gvars = sema_->context_->GetVarDecls();
	auto& gfunc = sema_->context_->GetFuncDecls();
	auto& clsss = sema_->context_->GetClassDecls();



	for (auto gvar : gvars)
	{
		try
		{
			gvar->Accept(this);
		}
		catch (DumletSemaException& e)
		{
			e.Report();
			has_error_ = true;
		}
	}

	for (auto func : gfunc)
	{
		try
		{
			func->Accept(this); // 함수 지역변수 해결
		}
		catch (DumletSemaException& e)
		{
			e.Report();
			has_error_ = true;
		}
	}

	for (auto clss : clsss)
	{
		try
		{
			clss->Accept(this);
		}
		catch (DumletSemaException& e)
		{
			e.Report();
			has_error_ = true;
		}
	}

	return !has_error_; // 오류가 있으면 false, 없으면 true 반환
}

std::any dumlet::SemanticChecker::Visit(FunctionDecl* node)
{
	// 목적 : return 타입이 있는 함수는 몸체에 ReturnNode 가 존재해야 한다.
	// 방법 : SemacticChecker 를 돌아다니면서 ReturnNode 를 만나면,
	//		  cur_func_returns 에 기록을 한다. 이것으로 ReturnNode 의 존재 유무를 판정한다.
	// 예외 : 외부 함수는 ReturnNode 유무를 판정할 수 없으므로 넘어가도록 한다.
	
	if (node->IsIntrinsic())
		return std::any();

	cur_func_ = node;

	cur_func_returns_.clear();
	Visitor::Visit(node);
	if (!node->IsAsync() && !node->GetReturnTypeNode()->GetType()->IsVoidTy() &&
		cur_func_returns_.empty())
	{
		//assert(0 && "this function should return something.");
		std::string err = "의미해석 오류 : 함수 " + node->GetName() + "는 실행문에 return 문이 있어야 합니다.";
		throw DumletSemaException(cur_func_->source_file(), node->GetToken(), err);
	}

	// 목적 : 생성자와 소멸자 이외의 class 멤버 함수가 class 와 동일한 이름을 가질 수 없다.
	// 방법 : FunctionDecl 이 class 의 member 함수인경우 이름을 비교 한다.
	// 예외 : 
	if (node->GetMotherClass())
	{
		if (!node->IsCtor() && !node->IsDtor())
		{
			if (node->GetName() == node->GetMotherClass()->GetName())
			{
				std::string err = "의미해석 오류 : 클래스 멤버 함수 " + node->GetName() + "의 이름이 잘못되었습니다. 생성자나 소멸자만이 클래스의 이름과 동일한 이름을 가질 수 있습니다.";
				throw DumletSemaException(cur_func_->source_file(), node->GetToken(), err);
			}
		}
	}

	cur_func_ = nullptr;

	return std::any();
}

std::any dumlet::SemanticChecker::Visit(ClassDecl* node)
{
	/*
	* 목적 : interface 의 정의중 불가능한 표현식이 있는지 검사한다.
	* 방법 : 
	*		1. interface 의 멤버중 data field 가 있으면 오류
	*		2. interface 의 멤버중 method의 body가 존재하면 오류
	*		3. interface 의 extends 타입들이 모두 interface 인지 검사. interface 는 class 를 상속받을 수 없다.
	*/
	if (node->IsInterface())
	{
		// 1. interface 의 멤버중 data field 가 있으면 오류
		if (!node->GetOwnFields().empty())
		{
			std::string err = "의미해석 오류 : interface 는 멤버 변수를 가질 수 없습니다.";
			throw DumletSemaException(node->source_file(), node->GetToken(), err);
		}

		// 2. interface 의 멤버중 method의 body가 존재하면 오류
		auto& methods = node->GetOwnMethods();
		for (auto f : methods)
		{
			if (f->GetBody() != nullptr)
			{
				std::string err = "의미해석 오류 : interface 는 멤버 함수의 정의를 가질 수 없습니다.";
				throw DumletSemaException(node->source_file(), node->GetToken(), err);
			}
		}

		// 3. interface 의 extends 타입들이 모두 interface 인지 검사. interface 는 class 를 상속받을 수 없다.
		auto const& interaces = node->GetInterfaces();
		for (auto interface_cd : interaces)
		{
			if (!interface_cd->IsInterface())
			{
				std::string err = "의미해석 오류 : interface 는 class 를 상속할 수 없습니다.";
				throw DumletSemaException(node->source_file(), node->GetToken(), err);
			}
		}
	}
	/*
	* 목적 : class 의 정의중 interface 상속 구문검사
	* 방법 :
			1. interface 의 method 들이 전부 구현 되었는지 검사. 
				method 의 name, return type, param type 이 일치하면 일치하는 것으로 간주.
				이때 첫번째 파라미터는 this 로 다른 타입이 될 수 있으므로 무시한다.
	* 예 : 
		interface BB {
			void func_BB();
		}

		interface CC {
			void func_CC();
		}
	  
		class AA implements BB, CC {
			void func_BB() {} // BB 의 함수 구현이 있어야 함
			void func_CC() {} // CC 의 함수 구현이 있어야 함
		};
	*/
	else
	{ // class 일 경우 처리
		// 1. interface 의 method 들이 전부 구현 되었는지 검사.
		std::vector<FunctionDecl*> interface_methods = node->GetInterfaceMethods(node);

		for (auto interface_method : interface_methods)
		{
			FunctionDecl* fd = node->GetInterfaceImplementedMethod(interface_method);
			// thunk 함수를 생성하기 위해 interface 선언과 구현체를 연결한다.
			if (!fd)
			{
				std::string err = "의미해석 오류 : interface " + static_cast<ClassDecl*>(interface_method->GetParentNode())->GetName() + 
					"의 멤버함수 " + interface_method->GetName() + "() 가 class " + 
					node->GetName() + " 내에서 정의되지 않았습니다.";
				throw DumletSemaException(node->source_file(), node->GetToken(), err);
			}
			fd->SetInterfaceMethod(interface_method);
		}
	}

	return std::any();
}

std::any dumlet::SemanticChecker::Visit(AssignNode* node)
{
#ifdef _DEBUG_PRINT_SEMANTICCHECKER
	DEBUG_PRINT("SemanticChecker::Visit(AssignNode*)");
#endif

	/* 
	* 목적 : AssignNode 의 lhs 는 lvalue 여야 한다. 
	* 방법 : lhs 로 가능한 것들은 LHSNode 를 상속받은 객체 뿐이다. 
			따라서 lhs 가 아래 세가지 경우가 아니면 오류처리를 하도록 한다.
			ArrayRefNode : a[2] = 10;
			VariableNode : a = 20;
			MemberRefNode : a.b.c = 10;
	*/

	// 대입 불가식 체크, rvalue 에 대입하는 경우 : 10 = 9
	ExprNode* lhs_expr = node->GetLHS();
	if (lhs_expr->GetNodeKind() != EAstNodeKind::eArrayRefNode &&
		lhs_expr->GetNodeKind() != EAstNodeKind::eVariableNode &&
		lhs_expr->GetNodeKind() != EAstNodeKind::eMemberRefNode)
	{
		//assert(0 && "lhs should be lvalue.");
		std::string err = "의미해석 오류 : 대입문의 왼쪽이 값을 담을 수 없는 형식입니다. 왼쪽에 올 수 있는것은 이름이 있는 변수여야 합니다.";
		throw DumletSemaException(cur_func_->source_file(), lhs_expr->GetToken(), err);
	}

	// const 대입 시도
	LHSNode* lhs = static_cast<LHSNode*>(lhs_expr);
	if (!lhs->GetVarDecl())
		throw DumletSemaException(lhs->GetToken(), "An enum constant is not writable.");
	if (lhs->GetVarDecl()->IsConst() && !node->declarationInitializer)
	{
		//assert(0 && "lhs cann't be constant.");
		std::string err = "의미해석 오류 : const variable is read-only.";
		throw DumletSemaException(cur_func_->source_file(), lhs_expr->GetToken(), err);
	}

	Visitor::Visit(node);

	return std::any();
}

std::any dumlet::SemanticChecker::Visit(OpAssignNode* node)
{
#ifdef _DEBUG_PRINT_SEMANTICCHECKER
	DEBUG_PRINT("SemanticChecker::Visit(OpAssignNode*)");
#endif
	/* 목적 : AssignNode 의 lhs 는 lvalue 여야 한다. 
	* 방법 : lhs 로 가능한 것들은 LHSNode 를 상속받은 객체 뿐이다. 
			따라서 lhs 가 아래 세가지 경우가 아니면 오류처리를 하도록 한다.
			ArrayRefNode : a[2] = 10;
			VariableNode : a = 20;
			MemberRefNode : a.b.c = 10;
	*/

	// 대입 불가식 체크, rvalue 에 대입하는 경우 : 10 = 9
	ExprNode* lhs_expr = node->GetLHS();
	if (lhs_expr->GetNodeKind() != EAstNodeKind::eArrayRefNode &&
		lhs_expr->GetNodeKind() != EAstNodeKind::eVariableNode &&
		lhs_expr->GetNodeKind() != EAstNodeKind::eMemberRefNode)
	{
		std::string err = "의미해석 오류 : 대입문의 왼쪽이 값을 담을 수 없는 형식입니다. 왼쪽에 올 수 있는것은 이름이 있는 변수여야 합니다.";
		throw DumletSemaException(cur_func_->source_file(), lhs_expr->GetToken(), err);
	}

	// const 대입 시도
	LHSNode* lhs = static_cast<LHSNode*>(lhs_expr);
	if (!lhs->GetVarDecl())
		throw DumletSemaException(lhs->GetToken(), "An enum constant is not writable.");
	if (lhs->GetVarDecl()->IsConst())
	{
		//assert(0 && "lhs cann't be constant.");
		std::string err = "의미해석 오류 : const variable is read-only.";
		throw DumletSemaException(cur_func_->source_file(), lhs_expr->GetToken(), err);
	}

	Visitor::Visit(node);


	return std::any();
}

std::any dumlet::SemanticChecker::Visit(CastNode* node)
{
#ifdef _DEBUG_PRINT_SEMANTICCHECKER
	DEBUG_PRINT("SemanticChecker::Visit(CastNode*)");
#endif
	// 목적 : 캐스팅 타입이 올바른지 검사 => TypeResolver 에서 처리 완료
	// 방법 : 배열 타입으로 캐스팅 금지
	
	// 배열 타입으로 캐스팅
	if (node->GetCastType()->GetType()->IsArrayTy())
	{
		// TODO : 나중에 알아보고 이 제약은 없앨 수 있으면 없애자.
		//assert(0 && "can't cast to array type.");
		std::string err = "의미해석 오류 : 배열 타입으로 타입 캐스팅을 할 수 없습니다.(추후 개선 예정)";
		throw DumletSemaException(cur_func_->source_file(), node->GetToken(), err);
	}

	// TODO : Class type 캐스팅은 field member의 이름과 타입이 모두 같을 경우에만 허용.

	Visitor::Visit(node);

	return std::any();
}

std::any dumlet::SemanticChecker::Visit(ArrayRefNode* node)
{
#ifdef _DEBUG_PRINT_SEMANTICCHECKER
	DEBUG_PRINT("SemanticChecker::Visit(ArrayRefNode*)");
#endif
	/*
	목적 : 배열 타입이 아닌 변수에 배열 참조 연산자 적용되었는지 검사.
	예)
	int a;
	b = a[3]; // a는 배열 타입이 아님.
	방법 : ArrayRefNode 의 선언인 VarDecl 의 타입을 조사하여, 배열이 아니면 오류 출력.
	*/
	if (!node->builtinSymbol && !node->GetVarDecl()->GetType()->IsArrayTy())
	{
		//assert(0 && "array reference should have array type.");
		std::string err = "의미해석 오류 : 변수의 타입이 배열이 아니지만, 배열접근 연산자가 사용 되었습니다.";
		throw DumletSemaException(cur_func_->source_file(), node->GetToken(), err);
	}

	Visitor::Visit(node);

	return std::any();
}

std::any dumlet::SemanticChecker::Visit(SuffixOpNode* node)
{
#ifdef _DEBUG_PRINT_SEMANTICCHECKER
	DEBUG_PRINT("SemanticChecker::Visit(SuffixOpNode*)");
#endif

	// 목적 : 단항연산자의 계산 불가식 처리 : 
	// 예)
	//	10++; // 상수에는 ++/-- 연산자를 적용할 수 없음.
	// 방법 : base 가 lvalue 인지 검사
	ExprNode* expr = node->GetExpr();
	if (expr->GetNodeKind() != EAstNodeKind::eArrayRefNode &&
		expr->GetNodeKind() != EAstNodeKind::eVariableNode &&
		expr->GetNodeKind() != EAstNodeKind::eMemberRefNode)
	{
		//assert(0 && "inc should be lvalue.");
		std::string err = "의미해석 오류 : ++/-- 증감 연산자의 대상은 변수여야 합니다.";
		throw DumletSemaException(cur_func_->source_file(), node->GetToken(), err);
	}

	// const 갱신 시도
	LHSNode* lhs = static_cast<LHSNode*>(expr);
	if (!lhs->GetVarDecl())
		throw DumletSemaException(lhs->GetToken(), "An enum constant is not writable.");
	if (lhs->GetVarDecl()->IsConst())
	{
		//assert(0 && "inc cann't be constant.");
		std::string err = "의미해석 오류 : const variable is read-only.";
		throw DumletSemaException(cur_func_->source_file(), expr->GetToken(), err);
	}

	Visitor::Visit(node);
	return std::any();
}

std::any dumlet::SemanticChecker::Visit(BlockNode* node)
{
	//Visitor::Visit(node); 순회
	auto& vars = node->GetVarDecls();
	for (auto var : vars)
	{
		try
		{
			if (var)
				Visit(var);
		}
		catch (DumletSemaException& e)
		{
			e.Report();
			has_error_ = true;
		}
	}

	auto& stmts = node->GetStmts();
	for (auto stmt : stmts)
	{
		try
		{
			if (stmt)
				Visit(stmt);
		}
		catch (DumletSemaException& e)
		{
			e.Report();
			has_error_ = true;
		}
	}

	// 종료 액션
	auto& f_actions = node->GetFinalizeActions();
	for (auto f_action : f_actions)
	{
		try
		{
			if (f_action)
				Visit(f_action);
		}
		catch (DumletSemaException& e)
		{
			e.Report();
			has_error_ = true;
		}
	}

	return std::any();
}

std::any dumlet::SemanticChecker::Visit(ReturnNode* node)
{
	cur_func_returns_.push_back(node);
	return std::any();
}
