#pragma once

namespace dumlet
{
	class Scope;

	class ScopeStack
	{
	private:
		std::stack<Scope*> ss_;

	public:
		ScopeStack() = default;
		~ScopeStack(); 

		void Push(Scope* scope);
		void PushTemp(Scope* scope); // 임시 Push. Child 로 추가하지 않음
		void Pop();
		Scope* Top();
		bool Empty();
	};
}

