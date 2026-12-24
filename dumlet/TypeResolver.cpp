#include "stdafx.h"

#include "ASTContext.h"
#include "Sema.h"

#include "Scope.h"
#include "TypeEvaluator.h"
#include "TypeResolver.h"
#include "ValueEvaluator.h"

using namespace dumlet;

dumlet::TypeResolver::TypeResolver(Sema* sema)
{
	sema_ = sema;
	has_error_ = false;
}

dumlet::TypeResolver::~TypeResolver()
{
}

bool dumlet::TypeResolver::Resolve()
{
	if (!sema_)
		return false;

	BuildType();

	ResolveType();

	TraverseScopes(sema_->top_level_scope_, &dumlet::TypeResolver::ResolveVarDeclType);
	TraverseScopes(sema_->top_level_scope_, &dumlet::TypeResolver::CheckInvalidVarDeclType);

	return !has_error_;
}

std::any dumlet::TypeResolver::Visit(AssignNode* node)
{
	/*
	목적 : 배열의 경우 new 연산자를 통해서 크기가 정해진다. 
		따라서 new 연산자의 실행 후 생성된 배열 타입을 lhs 에 적용하도록 한다.
	*/
	ExprNode *lhs, *rhs;
	lhs = node->GetLHS();
	rhs = node->GetRHS();
	if (lhs)
		Visit(lhs);
	if (rhs)
		Visit(rhs);

	// Propagate extents only. Replacing the declared type on a mismatch
	// would hide invalid assignments from the type checker.
	auto* allocation = dynamic_cast<NewOpNode*>(rhs);
	auto* type = allocation ? dynamic_cast<TypeNode*>(allocation->GetTypeExpr()) : nullptr;
	auto* array = type ? dynamic_cast<ArrayType*>(type->GetType()) : nullptr;
	auto* target = dynamic_cast<LHSNode*>(lhs);
	auto* var = target ? target->GetVarDecl() : nullptr;
	auto* declared = var ? dynamic_cast<ArrayType*>(var->GetType()) : nullptr;
	if (array && declared && !dynamic_cast<ArrayRefNode*>(lhs) &&
		declared->GetDimension() == array->GetDimension() &&
		declared->GetOriginTy() == array->GetOriginTy())
	{
		// Every constructor has a copy of the same field initializer. Reuse
		// its fixed shape so all stores carry the same stride information.
		if (var->GetMotherClass() && node->declarationInitializer &&
			declared->GetLength() && declared->GetName() == array->GetName())
			type->SetType(declared);
		else
			var->GetTypeNode()->SetType(array);
	}
	return std::any();
}

std::any dumlet::TypeResolver::Visit(CastNode* node)
{
	// casting 영역에 primitive 타입 이외의 타입이 올 수 있는 경우는 class 타입일 때 뿐이다.
	Type* castty = node->GetCastType()->GetType();
	if (castty->IsClassTy())
	{
		// 해당 class type 이 정의 되었는지 검사
		if (!sema_->context_->FindClassDecl(castty->GetName()))
		{
			std::string err = "타입해석 오류 : 캐스트 대상 타입 " + castty->GetName()+ "의 정의를 찾을 수 없습니다.";
			throw DumletSemaException(node->GetToken(), err);
		}
	}

	Visitor::Visit(node);

	return std::any();
}

void dumlet::TypeResolver::BuildType()
{
	UpdateFuncTypeName();
	BuildFuncTypeInGlobal();
	BuildFuncTypeInClass();
}

void dumlet::TypeResolver::UpdateFuncTypeName()
{
	auto& ftys = sema_->context_->GetFuncTypes();
	for (auto fty : ftys)
	{
		fty->GenName();
	}
}

void dumlet::TypeResolver::BuildFuncTypeInGlobal()
{
	/*
	목적 : Global Function의 FunctionType 생성 및 등록
	방법 : ASTContext에 등록된 FunctionDecl 을 순회하면서 
		FunctionType 구성에 필요한 자료들을 수집하여 FunctionType 을 완성한다.
	*/

	auto& fds = sema_->context_->GetFuncDecls();
	for (auto fd : fds)
	{
		//BuildFuncTypeImpl(fd);
		sema_->context_->GetFuncTypeFromDecl(fd);
	}
}

void dumlet::TypeResolver::BuildFuncTypeInClass()
{
	/*
	목적 : 클래스 멤버 함수의 FunctionType 생성 및 ASTContext 등록
	방법 : ASTContext에 등록된 ClassDecl 을 순회하면서 
		멤버 함수들의 FD 에서 FunctionType 을 생성한다.
	*/

	auto& cds = sema_->context_->GetClassDecls();
	for (auto cd : cds)
	{
		for (auto md : cd->GetOwnMethods())
		{
			//BuildFuncTypeImpl(md);
			sema_->context_->GetFuncTypeFromDecl(md);
		}
	}
}

void dumlet::TypeResolver::ResolveType()
{
	/*
	1.	new 연산자가 들고 있는 미등록 ArrayType 처리
		int[] a = new int[foo() + b.c[boo()]] 같이 runtime 에 결정되는 
		배열 크기가 있는 경우 배열 size 를 확정할 수가 없어서 이곳에서
		정확한 ArrayType 을 등록하는건 불가. 단지 차원만 있는 배열을 등록 하도록 한다.

	2. type casting 시에 타입이 아닌 값으로 casting 을 시도 하는지 검사
	*/
	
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
}

void dumlet::TypeResolver::ResolveVarDeclType(Scope* s)
{
	// 목적 : VarDecl 을 순회하면서 Type 이 올바른지 검사

	for (Scope::var_itr itr = s->VarBegin(); itr != s->VarEnd(); itr++)
	{
		VarDecl* var = itr->second;

		// TypeNode 가 설정되어 있지 않으면 오류
		if (!var->GetTypeNode())
		{
			std::string err = "타입해석 오류 : 변수 " + var->GetName() + "의 타입을 찾을 수 없습니다.";
			throw DumletSemaException(var->source_file(), var->GetToken(), err);
		}

		// TypeNode 는 있으나 Type 이 없는경우 오류
		Type* varty = var->GetTypeNode()->GetType();
		if (!varty)
		{
			std::string err = "타입해석 오류 : 변수 " + var->GetName() + "의 타입을 찾을 수 없습니다.";
			throw DumletSemaException(var->source_file(), var->GetToken(), err);
		}
		
		if (varty->IsPrimitiveTy())
			continue;
		else if (varty->IsClassTy())
		{
			// ClassType 명으로 ClassDecl이 정의 되어 있지 않으면 오류
			ClassDecl* cd = sema_->context_->FindClassDecl(varty->GetName());
			if (!cd)
			{
				std::string err = "타입해석 오류 : class 변수 " + var->GetName() + "의 타입 " + varty->GetName() +"의 정의을 찾을 수 없습니다.";
				throw DumletSemaException(var->source_file(), var->GetToken(), err);
			}
		}
		else if (varty->IsEnumTy())
		{
			// ClassType 명으로 ClassDecl이 정의 되어 있지 않으면 오류
			EnumDecl* ed = sema_->context_->FindEnumDecl(varty->GetName());
			if (!ed)
			{
				std::string err = "타입해석 오류 : enum 변수 " + var->GetName() + "의 타입 " + varty->GetName() + "의 정의을 찾을 수 없습니다.";
				throw DumletSemaException(var->source_file(), var->GetToken(), err);
			}
		}
		else if (varty->IsArrayTy())
		{
			// ASTContext 에 array type 이 등록되어 있지 않으면 오류
			ArrayType* at = static_cast<ArrayType*>(varty);
			if (!sema_->context_->HasArrayType(at))
			{
				//std::string err = "타입해석 오류 : 배열 변수 " + var->GetName() + "의 타입 " + at->GetName() + "의 정의을 찾을 수 없습니다.";
				//throw DumletSemaException(var->GetToken(), err);
				
				// 이 단계에서 배열의 타입이 등록되지 않았으면, 초기화 되지 않은 것.
				std::string warning = "배열 변수 " + var->GetName() + "가 할당 되지 않았습니다.";
				std::cout << "경고 : " << warning << "\n";
			}
		}
		else if (varty->IsFunctionTy())
		{
			// 변수가 function type 일 경우 처리
			FunctionType* fty = static_cast<FunctionType*>(varty);
			if (!sema_->context_->FindFuncType(fty->GetName()))
			{
				std::string err = "타입해석 오류 : 변수 " + var->GetName() + "의 타입이 잘못되었습니다.";
				throw DumletSemaException(var->source_file(), var->GetToken(), err);
			}
		}
		else if (varty->IsObjectTy() && 
			varty->GetName() == "object.")
			continue;
		else // 알 수 없는 오류
		{
			std::string err = "타입해석 오류 : 변수 " + var->GetName() + "의 타입이 잘못되었습니다.";
			throw DumletSemaException(var->source_file(), var->GetToken(), err);
		}
	}
}

void dumlet::TypeResolver::CheckInvalidVarDeclType(Scope* s)
{
	// 목적 : 'void a;' 같은 잘못된 변수 타입 검사

	for (Scope::var_itr itr = s->VarBegin(); itr != s->VarEnd(); itr++)
	{
		// VarDecl 을 순회하면서 Type 이 올바른지 검사
		VarDecl* var = itr->second;
		Type* varty = var->GetTypeNode()->GetType();

		if (varty->IsVoidTy())
		{
			std::string err = "타입해석 오류 : 변수 " + var->GetName() + "의 타입이 void 입니다. 변수는 void 를 타입으로 가질 수 없습니다.";
			throw DumletSemaException(var->source_file(), var->GetToken(), err);
		}
		// var가 class type 일 때 이미 정의 되어 있는 타입인지 검사
		else if (varty->IsArrayTy())
		{
			ArrayType* aty = static_cast<ArrayType*>(varty);
			if (aty->GetOriginTy()->IsVoidTy())
			{
				std::string err = "타입해석 오류 : 배열 " + var->GetName() + "의 타입이 void 입니다. 배열은 void 를 타입으로 가질 수 없습니다.";
				throw DumletSemaException(var->source_file(), var->GetToken(), err);

			}
		}
	}
}


void dumlet::TypeResolver::TraverseScopes(Scope* s, void (TypeResolver::*Func)(Scope*))
{
	(this->*Func)(s);

	auto& scopes = s->GetChildren();
	for (auto child_scope : scopes)
	{
		try
		{
			TraverseScopes(child_scope, Func);
		}
		catch (DumletSemaException& e)
		{
			e.Report();
			has_error_ = true;
		}
	}
}


