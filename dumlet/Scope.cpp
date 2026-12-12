#include "stdafx.h"


#include "Scope.h"


using namespace dumlet;

dumlet::Scope::Scope(EScopeKind kind)
{ 
	kind_ = kind; 
}

dumlet::Scope::~Scope()
{
	for (auto s : children_)
	{
		delete s;
	}
}

void dumlet::Scope::SetKind(EScopeKind kind)
{
	kind_ = kind;
}

dumlet::Scope::EScopeKind dumlet::Scope::GetKind()
{
	return kind_;
}

bool dumlet::Scope::IsGlobal()
{
	return kind_ == EScopeKind::eGlobalScope;
}

EResult dumlet::Scope::IsGlobalVar(std::string var_name)
{
	Scope* cur_scope = this;
	while (cur_scope != nullptr)
	{
		if (cur_scope->vars_.find(var_name) != cur_scope->vars_.end())
		{ // found!
			if (cur_scope->IsGlobal())
				return EResult::eSuccess;
			else
				return EResult::eFail;
		}
			

		cur_scope = cur_scope->parent_;
	}

	return EResult::eError;
}

void dumlet::Scope::SetParent(Scope* scope)
{ 
	parent_ = scope; 
}

Scope* dumlet::Scope::GetParent()
{ 
	return parent_; 
}


void dumlet::Scope::AddChild(Scope* scope) 
{ 
	children_.push_back(scope); 
}

std::vector<Scope*>& dumlet::Scope::GetChildren()
{ 
	return children_; 
}

int dumlet::Scope::GetChildrenCount()
{ 
	return children_.size(); 
}

Scope* dumlet::Scope::GetChild(int i)
{
	if (i < 0 || i >= children_.size())
		return nullptr;

	return children_[i];
}

EResult dumlet::Scope::AddVarDecl(VarDecl* vd)
{
	if (!vd)
		assert(0 && "invalid object.");

	// 중복검사
	if (vars_.find(vd->GetName()) != vars_.end())
	{
		//std::string err = "의미해석 오류 : 변수정의 " + vd->GetName() + "이 중복되었습니다.";
		//throw DumletException(vd->GetToken(), err);
		return EResult::eFail;
	}

	vars_.insert({ vd->GetName(), vd });
	return EResult::eSuccess;
}

VarDecl* dumlet::Scope::FindVarDecl(std::string name)
{
	Scope* cur_table = this;
	while (cur_table != nullptr)
	{
		if (cur_table->vars_.find(name) != cur_table->vars_.end())
			return cur_table->vars_[name];

		cur_table = cur_table->parent_;
	}

	return nullptr;
}

VarDecl* dumlet::Scope::FindVarDeclInRange(std::string name, Scope* range)
{
	Scope* cur_table = this;
	while (cur_table != nullptr)
	{
		if (cur_table->vars_.find(name) != cur_table->vars_.end())
			return cur_table->vars_[name];

		if (cur_table->parent_ == range)
			return nullptr;
		cur_table = cur_table->parent_;
	}

	return nullptr;
}

std::vector<VarDecl*> dumlet::Scope::GetLocalVarDeclsInScope(EScopeKind kind)
{
	bool has_fd = false;
	std::vector<VarDecl*> local_vars;
	Scope* cur_table = this;

	// 먼저 부모에 FunctionDecl Scope 가 있는지 조사
	while (cur_table != nullptr)
	{
		if (cur_table->kind_ == kind)
		{
			has_fd = true;
			break;
		}
		cur_table = cur_table->parent_;
	}

	if (!has_fd)
		return std::vector<VarDecl*>();

	// FunctionDecl Scope 가 있으면, 현재 위치부터 FunctionDecl 위치까지에 있는 지역 변수 수집
	cur_table = this;
	while (cur_table != nullptr)
	{
		if (cur_table->kind_ == kind)
		{
			for (auto itr = cur_table->vars_.begin(); itr != cur_table->vars_.end(); ++itr)
				local_vars.push_back(itr->second);
			break;
		}

		for (auto itr = cur_table->vars_.begin(); itr != cur_table->vars_.end(); ++itr)
			local_vars.push_back(itr->second);

		cur_table = cur_table->parent_;
	}

	return local_vars;
}



dumlet::Scope::var_itr dumlet::Scope::VarBegin() 
{ 
	return vars_.begin(); 
}

dumlet::Scope::var_itr dumlet::Scope::VarEnd() 
{ 
	return vars_.end(); 
}

EResult dumlet::Scope::AddFuncDecl(FunctionDecl* fd)
{
	if (!fd)
		assert(0 && "invalid object.");

	if (funcs_.empty())
	{
		funcs_.push_back(fd);
		return EResult::eSuccess;
	}

	auto it = std::find_if(funcs_.begin(), funcs_.end(), [&](FunctionDecl* input) -> bool
		{
			if (input->GetMangledName() == fd->GetMangledName())
				return true;

			return false;
		});
	if (it != funcs_.end())
	{
		//std::string err = "의미해석 오류 : 함수정의 " + fd->GetName() + "이 중복되었습니다.";
		//throw DumletException(fd->GetToken(), err);
		return EResult::eFail;
	}

	funcs_.push_back(fd);
	return EResult::eSuccess;
}

std::vector<FunctionDecl*> dumlet::Scope::FindFuncDecls(std::string name)
{
	std::vector<FunctionDecl*> result_fds;

	Scope* cur_scope = this;
	while (cur_scope != nullptr)
	{
		// 현재 scope 에서 검색
		std::vector<FunctionDecl*>& scope_fds = cur_scope->GetFuncDecls();
		for (auto fd : scope_fds)
		{
			if (fd->GetName() == name)
				result_fds.push_back(fd);
		}

		// 못찾았으면 상위 scope 로 이동
		cur_scope = cur_scope->parent_; 
	}

	return result_fds;
}

std::vector<FunctionDecl*>& dumlet::Scope::GetFuncDecls()
{
	return funcs_;
}

EResult dumlet::Scope::AddGenericFuncDecl(GenericFunctionDecl* gfd)
{
	if (!gfd)
		assert(0 && "invalid object.");

	if (generic_funcs_.empty())
	{
		generic_funcs_.push_back(gfd);
		return EResult::eSuccess;
	}

	auto it = std::find_if(generic_funcs_.begin(), generic_funcs_.end(), 
		[&](GenericFunctionDecl* input) -> bool {
			if (input->GetMangledName() == gfd->GetMangledName())
				return true;

			return false;
		}
	);
	if (it != generic_funcs_.end())
	{
		return EResult::eFail;
	}

	generic_funcs_.push_back(gfd);
	return EResult::eSuccess;
}

std::vector<GenericFunctionDecl*> dumlet::Scope::FindGenericFuncDecls(std::string name)
{
	std::vector<GenericFunctionDecl*> result_gfds;

	Scope* cur_scope = this;
	while (cur_scope != nullptr)
	{
		// 현재 scope 에서 검색
		std::vector<GenericFunctionDecl*>& gfds = cur_scope->GetGenericFuncDecls();
		for (auto gfd : gfds)
		{
			if (gfd->GetName() == name)
				result_gfds.push_back(gfd);
		}

		// 못찾았으면 상위 scope 로 이동
		cur_scope = cur_scope->parent_;
	}

	return result_gfds;
}

std::vector<GenericFunctionDecl*>& dumlet::Scope::GetGenericFuncDecls()
{
	return generic_funcs_;
}

EResult dumlet::Scope::AddClassDecl(ClassDecl* cd)
{
	if (!cd)
		assert(0 && "invalid object.");

	// 중복검사
	if (clsss_.find(cd->GetName()) != clsss_.end())
	{
		//std::string err = "의미해석 오류 : 클래스 정의 " + cd->GetName() + "이 중복되었습니다.";
		//throw DumletException(cd->GetToken(), err);
		return EResult::eFail;
	}

	clsss_.insert({ cd->GetName(), cd });
	return EResult::eSuccess;
}

ClassDecl* dumlet::Scope::FindClassDecl(std::string name)
{
	Scope* cur_scope = this;
	while (cur_scope != nullptr)
	{
		if (cur_scope->clsss_.find(name) != cur_scope->clsss_.end())
			return cur_scope->clsss_[name];

		cur_scope = cur_scope->parent_;
	}

	return nullptr;
}

void dumlet::Scope::PrintDecls()
{
	for (auto itr = vars_.begin(); itr != vars_.end(); ++itr) 
		std::cout << itr->first << " : " << PrintEAstNodeKind(itr->second->GetNodeKind()) << std::endl;

	for (auto fd : funcs_)
		std::cout << fd->GetName() << " : " << PrintEAstNodeKind(fd->GetNodeKind()) << std::endl;

	for (auto itr = clsss_.begin(); itr != clsss_.end(); ++itr)
		std::cout << itr->first << " : " << PrintEAstNodeKind(itr->second->GetNodeKind()) << std::endl;
}
