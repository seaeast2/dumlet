#include "Common.h"


#include "Scope.h"
#include "ScopeStack.h"

using namespace dumlet;

dumlet::ScopeStack::~ScopeStack()
{
	while (!ss_.empty())
	{
		Pop();
	}
}

void dumlet::ScopeStack::Push(Scope* scope)
{
	// Scope 의 부모 자식관계 형성
	Scope* parent = Top();
	scope->SetParent(parent);
	if (parent)
		parent->AddChild(scope);

	ss_.push(scope);
}

void dumlet::ScopeStack::PushTemp(Scope* scope)
{
	ss_.push(scope);
}

void dumlet::ScopeStack::Pop()
{
	if (ss_.empty())
		return;

	ss_.pop();
}

Scope* dumlet::ScopeStack::Top()
{
	if (ss_.empty())
		return nullptr;

	return ss_.top();
}

bool dumlet::ScopeStack::Empty()
{
	return ss_.empty();
}
