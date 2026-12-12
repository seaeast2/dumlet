#pragma once

namespace dumlet
{
	enum class EResult;

	// AST 관련 class 들
	class VarDecl;
	class FunctionDecl;
	class GenericFunctionDecl;
	class ClassDecl;

	class Value;

	/*
	* Scope 는 변수들이 보여지는 영역을 결정한다.
	*/
	class Scope
	{
	public:
		enum class EScopeKind : int
		{
			eGlobalScope = 0,
			eClassScope,
			eFunctionScope,
			eBlockScope,
			eCaseScope,
			eLoopScope
		};

		using var_itr = std::unordered_map<std::string, VarDecl*>::iterator;

	private:
		EScopeKind kind_;

		Scope* parent_ = nullptr;
		std::vector<Scope*> children_; 

		// AST Symbol table
		std::unordered_map<std::string, VarDecl*> vars_;
		std::vector<FunctionDecl*> funcs_;
		std::unordered_map<std::string, ClassDecl*> clsss_;

		// Local Resolver에서 함수 추론을 할 때 Generic 함수를 instantiation 해서 매칭 할 수 있는지 파악하기 위해 GenericFunctionDecl 저장
		std::vector<GenericFunctionDecl*> generic_funcs_; // generic 함수들

	public:
		Scope() = delete;
		Scope(EScopeKind kind);
		virtual ~Scope();

		void SetKind(EScopeKind kind);
		EScopeKind GetKind();
		bool IsGlobal(); // 현재 스코프가 global 인지 여부
		EResult IsGlobalVar(std::string var_name); // 전역변수 여부
		
		// Scope Parent
		void SetParent(Scope* scope);
		Scope* GetParent();

		// Scope Child
		void AddChild(Scope* scope);
		std::vector<Scope*>& GetChildren();
		int GetChildrenCount();
		Scope* GetChild(int i);
		
		// VarDecl
		EResult AddVarDecl(VarDecl* d);
		// 전체 스코프 검색
		VarDecl* FindVarDecl(std::string name);
		// 현재 scope < limit scope 까지 검색
		VarDecl* FindVarDeclInRange(std::string name, Scope* range);

		enum class Exit { Fallthrough, Break, Continue, Return };
		std::vector<VarDecl*> GetExitingLocals(Exit exit) const;


		var_itr VarBegin();
		var_itr VarEnd();

		// FunctionDecl
		EResult AddFuncDecl(FunctionDecl* fd);
		std::vector<FunctionDecl*> FindFuncDecls(std::string name); // mangling 되기 이전의 이름으로 검색하여 일치하는 모든 FunctionDecl 들을 반환
		std::vector<FunctionDecl*>& GetFuncDecls();
		
		// GenericFunctionDecl
		EResult AddGenericFuncDecl(GenericFunctionDecl* gfd);
		std::vector<GenericFunctionDecl*> FindGenericFuncDecls(std::string name); // mangling 되기 이전의 이름으로 검색하여 일치하는 모든 FunctionDecl 들을 반환
		std::vector<GenericFunctionDecl*>& GetGenericFuncDecls();

		// ClassDecl
		EResult AddClassDecl(ClassDecl* d);
		ClassDecl* FindClassDecl(std::string name);

		void PrintDecls();
		// TODO : PrintIRs() 구현.
		//void PrintIRs();
	};
}

