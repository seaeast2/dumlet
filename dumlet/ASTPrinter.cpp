#include "stdafx.h"

#include "ASTContext.h"

#include "ASTPrinter.h"

using namespace dumlet;

void dumlet::ASTPrinter::Print(ASTContext* context)
{
	std::vector<VarDecl*> global_vars = context->GetVarDecls();
	for (auto gvar : global_vars)
	{
		gvar->Accept(this);
	}

	std::vector<FunctionDecl*> global_funcs = context->GetFuncDecls();
	for (auto gfunc : global_funcs)
	{
		gfunc->Accept(this);
	}

	std::vector<ClassDecl*> classes = context->GetClassDecls();
	for (auto clss : classes)
	{
		clss->Accept(this);
	}
}

std::any ASTPrinter::Visit(VarDecl* node)
{ 
	std::cout << node->toString() << ";" << std::endl;

	return std::any();
}

std::any ASTPrinter::Visit(FunctionDecl* node)
{
	if (node->IsAsync()) std::cout << "async ";
	std::cout << node->toString() << std::endl;

	return std::any();
}

std::any ASTPrinter::Visit(GenericFunctionDecl* node)
{
	if (node->IsAsync()) std::cout << "async ";
	std::cout << node->toString() << std::endl;

	return std::any();
}

std::any dumlet::ASTPrinter::Visit(EnumDecl* node)
{
	std::cout << node->toString() << std::endl;
	return std::any();
}

std::any dumlet::ASTPrinter::Visit(ClassDecl* node)
{
	std::cout << node->toString() << std::endl;
	return std::any();
}
