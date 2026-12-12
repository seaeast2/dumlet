#include "stdafx.h"

#include "ASTContext.h"
#include "Sema.h"

#include "Scope.h"
#include "ScopeStack.h"

#include "LocalResolver.h"
#include "TypeEvaluator.h"
#include "DumletExceptions.h"
#include "ValueEvaluator.h"


using namespace dumlet;

LocalResolver::LocalResolver(Sema* sema) 
{
	sema_ = sema; 
	ss_ = new ScopeStack();
	has_error_ = false;
}

dumlet::LocalResolver::~LocalResolver()
{
	delete ss_;
}

bool dumlet::LocalResolver::Resolve()
{
	// global scope 지정
	if (!ValidateOperators())
		return false;

	ss_->Push(sema_->top_level_scope_);

	// 전역 변수, 함수, class를 global scope 에 등록
	auto& gvars = sema_->context_->GetVarDecls();
	for (auto gvar : gvars)
		sema_->top_level_scope_->AddVarDecl(gvar);

	auto& gfunc = sema_->context_->GetFuncDecls();
	for (auto func : gfunc)
		sema_->top_level_scope_->AddFuncDecl(func);

	// 함수 추론을 할 때 Generic 함수를 instantiation 해서 매칭 할 수 있는지 파악하기 위해 GenericFunctionDecl 저장
	auto& global_generic_funcs = sema_->context_->GetGenericFuncDecls();
	for (auto global_generic_func : global_generic_funcs)
		sema_->top_level_scope_->AddGenericFuncDecl(global_generic_func);

	auto& classes = sema_->context_->GetClassDecls();
	for (auto clss : classes)
		sema_->top_level_scope_->AddClassDecl(clss);




	
	// 전역 순회
	for (auto gvar : gvars)// 전역 변수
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

	for (int i = 0; i < classes.size(); i++)
	{
		try
		{
			// Closure 클래스는 ClosureNode 에서 처리한다.
			if (classes[i]->GetName().find("ClosureBase.") != std::string::npos)
				classes[i]->Accept(this);
		}
		catch (DumletSemaException& e)
		{
			e.Report();
			has_error_ = true;
		}
	}
		
	/*
	* vector 순회 중간에 원소가 삽입되면 반복자가 무효화 될 수 있기 때문에
	* index 기반 순회로 한다.
	*/
	for (int i = 0; i < gfunc.size(); i++)
	{
		try
		{
			gfunc[i]->Accept(this);
		}
		catch (DumletSemaException& e)
		{
			e.Report();
			has_error_ = true;
		}
	}

	// generics 처리 때문에 항상 전역 함수 다음에 클래스를 처리 해야 함.
	for (int i = 0; i < classes.size(); i++)
	{
		try
		{
			// Closure 클래스는 ClosureNode 에서 처리한다.
			if (classes[i]->GetName().find("Closure.") != std::string::npos)
				continue;

			classes[i]->Accept(this);
		}
		catch (DumletSemaException& e)
		{
			e.Report();
			has_error_ = true;
		}
	}
	
	// Operators instantiated from a class body can be discovered after
	// the declaring class or the global functions have already been visited.
	for (size_t i = 0; !has_error_ && i < operator_instances_.size(); ++i)
	{
		auto* fd = operator_instances_[i].function;
		if (fd->GetScope())
			continue;
		auto* owner = fd->GetMotherClass();
		if (owner)
			ss_->PushTemp(owner->GetScope());
		try
		{
			Visit(fd);
		}
		catch (DumletSemaException& e)
		{
			e.Report();
			has_error_ = true;
		}
		if (owner)
			ss_->Pop();
	}

	return !has_error_;
}


std::any dumlet::LocalResolver::Visit(VarDecl* node)
{
	// 목적 : VarDecl 에 연결된 type 이 class type 일 때 enum type 의 placeholder 
	//		로서 지정되었는지 검사하고, 만약 enum type 이면, type을 변경.
	// 참고 : TypeResolver 에서 이 작업을 하지 않는 이유는, TypeResolver::Visit(FuncCallNode*) 에서 나오는
	//		type 불일치를 먼저 해결 해야 하기 때문.
	
	// 1. Type 이 class type 일 때, 동일한 이름으로 enum type 이 정의되어 있는지 검사
	if (node->GetType()->IsClassTy())
	{
		std::string name = node->GetType()->GetName();
		EnumType* ety = sema_->context_->FindEnumType(name);
		if (ety)
		{
			// 2. 만약 enum type 에 동일한 이름이 있고, 동시에 ClassDecl 이 존재하지 않으면, 
			//		현재 class type을 placeholder 로 인식하고 enum type 으로 변경.
			EnumDecl* ed = sema_->context_->FindEnumDecl(name);
			ClassDecl* cd = sema_->context_->FindClassDecl(name);
			if (cd && ed)
			{
				std::string err = "의미해석 오류 : class, enum 에 중복된 이름 " + name + "을 가진 정의가 있습니다.";
				throw DumletSemaException(cur_fd_stack_.top()->source_file(), node->GetToken(), err);
			}
			if (ed)
				node->GetTypeNode()->SetType(ety);
			else
			{
				std::string err = "의미해석 오류 : class 혹은 enum 타입의 정의를 찾을 수 없습니다.";
				throw DumletSemaException(cur_fd_stack_.top()->source_file(), node->GetToken(), err);
			}
		}
	}
	
	return std::any();
}

std::any dumlet::LocalResolver::Visit(FunctionDecl* node)
{
	// Inherited operators share their definition with the base class.
	if (IsOperatorName(node->GetName()) && node->GetScope())
		return {};
	cur_fd_stack_.push(node);
	Scope* local_scope = new Scope(Scope::EScopeKind::eFunctionScope);
	ss_->Push(local_scope);

	// 파라미터들을 함수 local scope 에 등록
	auto& params = node->GetParams();
	for (auto param : params)
	{
		Visit(param);
		local_scope->AddVarDecl(param);
	}

	BlockNode* body = node->GetBody();
	int clearmem_idx = 0; // clearmem 이 들어 있는 인덱스 저장
	if (sema_->context_->arc_enabled())
	{
		// 함수의 파라미터중 클래스 타입인 것들에 대해서 incref() 호출코드 삽입
		if (body)
		{
			for (auto param : params)
			{
				if (param->GetType()->IsObjectTy() &&
					param->GetName() != "this")
				{
					// 파라미터에 대해 incref() 삽입
					VariableNode* inc_vn = new VariableNode(param->GetName());
					inc_vn->SetVarDecl(param);
					FuncCallNode* call_incref = CreateIncRefCall(inc_vn);
					body->PushFrontStmt(new ExprStmtNode(call_incref));

					// 파라미터에 대해 incref() 삽입
					if (!body->IsLastReturnNode())
					{   // return 으로 끝나지 않는 함수 본체에 직접 decref() 삽입.
						// return 으로 끝나는 함수 본체는 ReturnNode 에서 처리된다.
						VariableNode* dec_vn = new VariableNode(param->GetName());
						dec_vn->SetVarDecl(param);
						FuncCallNode* call_decref = CreateDecRefCall(dec_vn);
						body->AddStmt(new ExprStmtNode(call_decref));
					}
				}
			}
		}

		// main 함수 마지막에 clearmem() 삽입
		if (body)
		{
			if (node->GetName() == "main")
			{
				FuncCallNode* call_clearmem = CreateClearMemCall();
				if (body->IsLastReturnNode())
				{ // return 으로 끝날 때는 return 에 finalize action 으로 추가
					ReturnNode* rn = static_cast<ReturnNode*>(body->GetStmts().back());
					rn->AddFinalizeAction(new ExprStmtNode(call_clearmem));
					clearmem_idx = rn->GetFinalizeActions().size() - 1;
				}
				else
					body->AddFinalizeAction(new ExprStmtNode(call_clearmem));
			}
		}
	}

	if (body)
		Visit(body);

	if (sema_->context_->arc_enabled())
	{
		if (body)
		{
			if (node->GetName() == "main")
			{
				if (body->IsLastReturnNode())
				{
					// clearmem()을 가장 마지막 명령으로 옮김
					ReturnNode* rn = static_cast<ReturnNode*>(body->GetStmts().back());
					std::vector<StmtNode*>& fas = rn->GetFinalizeActions();
					StmtNode* clrmem_stmt = fas[clearmem_idx];
					fas[clearmem_idx] = nullptr;
					rn->AddFinalizeAction(clrmem_stmt);
				}
			}
		}
	}

	node->SetScope(local_scope); // 다 쓴 Scope는 FunctionDecl 에 저장
	ss_->Pop();
	cur_fd_stack_.pop();

	return std::any();
}

std::any dumlet::LocalResolver::Visit(ClassDecl* node)
{
	/*if (node->GetBaseClass())
		Visit(node->GetBaseClass());*/

	Scope* local_scope = new Scope(Scope::EScopeKind::eClassScope);
	ss_->Push(local_scope);

	/*
	* 전방 선언 없이 사용 가능하게 하기 위해. 선등록 후 탐색을 하도록 한다.
	class A {
		void foo()
		{
			boo();
		}

		void boo()
		{
		}
	*/
	// Local Scope에 등록
	auto fields = node->GetAllFields();
	for (auto field : fields)
	{
		if (field)
			local_scope->AddVarDecl(field);
	}
	
	auto methods = node->GetAllMethods();
	for (auto method : methods)
	{
		if (method)
			local_scope->AddFuncDecl(method);
	}
	
	auto generic_methods = node->GetOwnGenericMethods();
	for (auto generic_method : generic_methods)
	{
		if (generic_method)
			local_scope->AddGenericFuncDecl(generic_method);
	}
	node->SetScope(local_scope);

	// 모든 소멸자에 클래스 멤버 변수에 대한 참조 삭제 코드 삽입
	if (sema_->context_->arc_enabled())
	{
		for (auto m : methods)
		{
			if (m && m->IsDtor())
			{
				BlockNode* fd_body = m->GetBody();
				if (fd_body)
				{
					if (fd_body->IsLastReturnNode())
					{
						ReturnNode* rn = static_cast<ReturnNode*>(fd_body->GetStmts().back());
						
						for (auto field : fields)
						{
							if (field->GetType()->IsObjectTy())
								rn->AddFinalizeAction(new ExprStmtNode(CreateAssignNull(field, true)));
						}
					}
					else
					{
						for (auto field : fields)
						{
							if (field->GetType()->IsObjectTy())
								fd_body->AddStmt(new ExprStmtNode(CreateAssignNull(field, true)));
						}
					}
				}
			}
		}
	}


	// AST node 순회
	for (auto f : fields)
	{
		if (f)
			Visit(f);
	}
	for (auto m : methods)
	{
		if (m)
			Visit(m);
	}
	
	ss_->Pop();


	return std::any();
}

std::any dumlet::LocalResolver::Visit(ExprNode* node)
{
	return node->Accept(this);
}

std::any dumlet::LocalResolver::Visit(TypeNode* node)
{
	// ArrayType 일 경우 length_expr_ 순회.
	if (node->GetType()->IsArrayTy())
	{
		ArrayType* aty = static_cast<ArrayType*>(node->GetType());
		if (aty->GetLengthExpr()) 
		{
			// TODO : 여기에 LengthExpr 표현식의 결과 타입이 float 이면 오류내기 => TypeResolver 에서 할수 있으면 거기서 하자
			Visit(aty->GetLengthExpr());
		}
	}

	return std::any();
}

std::any dumlet::LocalResolver::Visit(AssignNode* node)
{
	Visitor::Visit(node);
	CheckAssignmentTarget(node->GetLHS());
	if (sema_->context_->arc_enabled())
	{
		TypeEvaluator te(sema_->context_);
		Type* lhsty = te.Evaluate(node->GetLHS());
		if (lhsty && lhsty->IsObjectTy())
			node->SetDoArc(true);
	}
	return std::any();
}

std::any dumlet::LocalResolver::Visit(FuncCallNode* node)
{
	/*
	목적 : FuncCallNode 와 FunctionDecl 을 연결함.
		ex) hello(); 같은 경우

	참고 : 
		FuncCallNode 의 이름 표현으로 올 수 있는것은 아래 2가지 경우이다.
			VariableNode : 변수 참조
			VariableNode.MemberRefNode : class 멤버 참조
	 
		처리하지 않으면 다른 Visitor 를 순회하면서 함수의 이름이 아니라 일반 변수명으로 착각한다.

		a.b.c.foo() 같은 class 멤버 함수 호출은 MemberRefResolver::Visit(FuncCallNode*) 에서 처리한다.
	*/

	std::any result;

	ExprNode* func_expr = node->GetFuncExpr();
	if (!func_expr)
		throw DumletSemaException(cur_fd_stack_.top()->source_file(), node->GetToken(), "의미해석 오류 : 알 수 없는 함수명 입니다.");

	if (func_expr->GetNodeKind() == EAstNodeKind::eVariableNode)
	{
		// 먼저 모든 argument 부터 처리해야 함.
		// argument 가 함수 호출인 경우 가장 안쪽의 처리가 먼저 끝나야 한다.
		// ex) foo(1, 2, poo(koo(1, 2))); 
		if (node->GetArgs())
			Visit(node->GetArgs());

		VariableNode* vn = static_cast<VariableNode*>(func_expr);
		vn->SetFuncCall(true);

		std::string func_name = vn->GetName();
		if (IsOperatorName(func_name))
			return ResolveOperator(node, func_name, node->GetArgs()->GetExprs(), node);

		// 클로저인지 검사하기 위하여, 현재 스코프에서 변수이름으로 검색
		Scope* cur_scope = ss_->Top();
		VarDecl* vd = cur_scope->FindVarDecl(func_name);

		/*
		함수 호출은 일반 함수 호출과 Closure 함수 호출 두가지가 있다.
			- 일반 함수 호출은 현재 Scope 에서 적절한 FunctionDecl 과 FuncCallNode 를 연결 시킨다.
			- Closure 함수 호출은 Closure 클래스(VarDecl)와 FuncCallNode 를 연결시킨다.
		*/
		FunctionDecl* fd = nullptr;
		fd = ResolveClosureCall(vn, node, vd);
		if (!fd)
		{ // 클로저가 아닌 일반 함수 호출 처리
			// 현재 스코프 내의 함수들중 매치되는 함수 검색
			fd = DeduceFuncInScope(node, func_name); 
			// 일반 함수들중에 매칭되는 함수가 없으면 generic 함수에서 검색
			/*
			* Generic 함수는 전역, class 멤버 두가지가 있을 수 있으므로
			* 클래스 멤버함수 or 전역함수인지 scope 를 기준으로 정해야 한다.

			// instantiation 후보 1
			<T> void foo(T t) {...} // 전역 함수

			class AA {
				// instantiation 후보 2
				<S> void foo(S s) {...} // class 멤버 함수

				void hello() {
					foo(99); // 후보 2를 선택해야 함
				}
			}

			void main()
			{
				...
				foo(2.0f); // 후보 1을 선택해야 함.
			}
			*/
		
			// Scope 내의 Generic 함수들 중에서 함수 추론
			if (!fd)
				fd = DeduceGenericFuncInScope(node, func_name);

			if (!fd)
			{
				std::string err;
				std::vector<FunctionDecl*> candidate_fds = cur_scope->FindFuncDecls(func_name);
				if (candidate_fds.empty())
				{ // 아예 후보가 없을 때
					err = "의미해석 오류 : 함수 " + func_name + "의 정의를 찾을 수 없습니다.";
				}
				else
				{ // 이름이 같은 후보는 있었지만 파라미터가 달랐을 때 
					err = "의미해석 오류 : 함수 " + func_name + "에 입력된 인자가 정확하지 않습니다. 타입이나 인자의 갯수를 확인하십시오.";
				}
				throw DumletSemaException(cur_fd_stack_.top()->source_file(), vn->GetToken(), err);
			}

			// 함수 해결
			node->SetFuncDecl(fd);

			// this 설정
			if (cur_fd_stack_.top()->GetMotherClass())
			{
				// 현재정의중인 함수의 mother class 에서 호출 함수가 발견되면 this로 설정
				ClassDecl* mcd = cur_fd_stack_.top()->GetMotherClass();
				if (mcd->FindMethodWithMangledName(fd->GetMangledName()) != nullptr)
					vn->SetThis(true);

				// Closure 안에서 멤버함수 호출시 class 포획
				if (fd->GetMotherClass() && 
					fd->GetMotherClass()->GetName().find("Closure.") == std::string::npos && 
					 fd->GetMotherClass()->GetName().find("ClosureBase.") == std::string::npos)
				{
					ClassDecl* m = fd->GetMotherClass();
					CaptureClassForFunc(static_cast<ClassType*>(m->GetType()), vn);
				}
			}
		}
	}
	else if (func_expr->GetNodeKind() == EAstNodeKind::eMemberRefNode)
	{
		// 먼저 모든 argument 부터 처리해야 함.
		// argument 가 함수 호출인 경우 가장 안쪽의 처리가 먼저 끝나야 한다.
		// ex) foo(1, 2, poo(koo(1, 2))); 
		if (node->GetArgs())
			Visit(node->GetArgs());

		MemberRefNode* mrn = static_cast<MemberRefNode*>(func_expr);
		mrn->SetFuncCall(true); // 해당 MemberRefNode가 함수호출임을 표시

		// 클래스 멤버 변수에 접근하기 위하여 부모 클래스 검색
		if (mrn->GetParentExpr())
			result = Visit(mrn->GetParentExpr());
		if (IsOperatorName(mrn->GetName()))
		{
			auto operands = node->GetArgs()->GetExprs();
			operands.insert(operands.begin(), mrn->GetParentExpr());
			return ResolveOperator(node, mrn->GetName(), operands, node);
		}
		if (!result.has_value())
		{
			std::string err = "의미해석 오류 : 기본 클래스 " + mrn->GetName() + "의 정의를 찾을 수 없습니다.";
			throw DumletSemaException(cur_fd_stack_.top()->source_file(), mrn->GetToken(), err);
		}
		ClassDecl* cd = nullptr;
		Decl* decl = std::any_cast<Decl*>(result);
		if (decl->GetNodeKind() == EAstNodeKind::eClassDecl)
			cd = static_cast<ClassDecl*>(decl);
		result.reset();

		std::string func_name = mrn->GetName();

		// 클래스 멤버 함수중에서 일치하는 함수를 추측하여 선택
		// 만약 클래스 멤버함수중에서 일치하는 함수가 없으면 Closure 인 멤버 변수가 있는지 검색하여 선택
		FunctionDecl* fd = DeduceFuncInClassMember(cd, node, func_name);
		if (!fd)
			fd = DeduceGenericFuncInClassMember(cd, node, func_name);
		if (fd)
		{ // 클래스 멤버 함수중에서 일치하는 함수 발견
			node->SetFuncDecl(fd);
		}
		else
		{ // 클래스 멤버 함수중 일치하는 함수가 없을 때 Closure 검색
			// Class 멤버 변수중 Closure 검색
			VarDecl* vd = cd->GetField(func_name);
			fd = ResolveClosureCall(mrn, node, vd);
			if (!fd)
			{
				std::string err = "의미해석 오류 : 클래스 멤버 함수 " + func_name + "()의 정의를 찾을 수 없습니다.";
				throw DumletSemaException(cur_fd_stack_.top()->source_file(), mrn->GetToken(), err);
			}
		}

		/*
		만약 함수의 return type이 classtype 이면 ClassDecl 을 검색하여 넘김.
		a.b.c().d() 형태의 tailing call 을 처리하기 위함.
		*/
		if (fd->GetReturnTypeNode()->GetType()->IsClassTy())
		{
			ClassDecl* ret_cd = sema_->context_->FindClassDecl(fd->GetReturnTypeNode()->GetType()->GetName());
			result = static_cast<Decl*>(ret_cd);
		}
	}
	else
	{
		if (node->GetFuncExpr())
			Visit(node->GetFuncExpr());
			
		if (node->GetArgs())
			Visit(node->GetArgs());
	}

	// A global function may also be the receiver of a subsequent member call.
	if (auto* fd = node->GetFuncDecl())
	{
		auto* type = fd->GetReturnTypeNode()->GetType();
		if (type && type->IsClassTy())
			result = static_cast<Decl*>(GetClassDeclFromType(type));
	}
	return result; // MemberRefNode 일 때 부모 ClassDecl 을 반환, VariableNode 일 때는 null
}

std::any dumlet::LocalResolver::Visit(ArrayRefNode* node)
{
	/*
	목적 : ArrayRefNode, MemberRefNode 일 때 변수와 선언 VarDecl를 연결

	참고 :
		배열 참조일때 ArrayRefNode::name_expr_ 은 다음 셋중 하나를 가진다.
			* VariableNode : ex) c[3]
				- VariableNode 에서 VarDecl 을 얻어서 SetVarDecl()로 연결
			* MemberRefNode : ex) a.b[2]
				- class 의 member 인 b 에서 VarDecl 을 얻어서 SetVarDecl()로 연결
			* ArrayRefNode : ex) b[2][3]
				- 상위 차원의 ArrayRefNode::var_decl_ 의 값을 현재 차원의 var_decl_ 에 셋팅함
	*/

	std::any result;

	result = Visit(node->GetNameExpr());

	ExprNode* arr_name_expr = node->GetNameExpr();
	if (!arr_name_expr)
	{
		throw DumletSemaException(cur_fd_stack_.top()->source_file(), node->GetToken(), "의미해석 오류 : 알 수 없는 배열명 입니다.");
	}

	TypeEvaluator evaluator(sema_->context_);
	Type* receiver = evaluator.Evaluate(arr_name_expr);
	if (receiver && receiver->IsClassTy())
	{
		Visit(node->GetIndexExpr());
		return ResolveOperator(node, "operator[]", { arr_name_expr, node->GetIndexExpr() });
	}
	if (!receiver || !receiver->IsArrayTy())
		throw DumletSemaException(node->GetToken(), "indexing requires an array or operator[]");

	if (arr_name_expr->GetNodeKind() == EAstNodeKind::eVariableNode)
	{
		// LocalResolver 에서 얻은 이름과 VarDecl 을 설정해줌
		VariableNode* vn = static_cast<VariableNode*>(arr_name_expr);
		VarDecl* vd = vn->GetVarDecl();
		node->SetName(vn->GetName());
		node->SetVarDecl(vd);
	}
	else if (arr_name_expr->GetNodeKind() == EAstNodeKind::eMemberRefNode)
	{
		MemberRefNode* mrn = static_cast<MemberRefNode*>(arr_name_expr);
		std::string arr_name = mrn->GetName();
		
		if (!result.has_value())
		{	// MemberRefNode 에서 넘어오는게 없으면 Primitive type 으로 간주
			node->SetName(mrn->GetName());
			node->SetVarDecl(mrn->GetVarDecl());

			result.reset();
		}
		else
		{ // class type 일 경우
			ClassDecl* cd = nullptr;
			Decl* decl = std::any_cast<Decl*>(result);
			if (decl->GetNodeKind() == EAstNodeKind::eClassDecl)
				cd = static_cast<ClassDecl*>(decl);

			VarDecl* vd = cd->GetField(arr_name);
			if (vd)
			{
				node->SetVarDecl(vd);
				// VarDecl 의 type 이 class type 이면 ClassDecl 을 검색해서 다음으로 넘김
				Type* var_ty = vd->GetTypeNode()->GetType();
				if (var_ty->IsClassTy())
				{
					ClassDecl* arr_cd = sema_->context_->FindClassDecl(var_ty->GetName());
					if (!arr_cd)
					{
						//assert(0 && "can't find proper ClassDecl from class type.");
						std::string err = "의미해석 오류 : 배열 " + mrn->GetName() + "가 정의된 클래스를 찾을 수 없습니다.";
						throw DumletSemaException(cur_fd_stack_.top()->source_file(), mrn->GetToken(), err);
					}
					result = static_cast<Decl*>(arr_cd);
				}				
				else if (var_ty->IsArrayTy())
				{
					ArrayType* arr_ty = static_cast<ArrayType*>(var_ty);
					Type* arr_org_ty = arr_ty->GetOriginTy();
					if (arr_org_ty->IsClassTy())
					{
						ClassDecl* var_cd = sema_->context_->FindClassDecl(arr_org_ty->GetName());
						if (!var_cd)
						{
							std::string err = "의미해석 오류 : 멤버 변수 " + arr_name + "의 타입 " + arr_org_ty->GetName() + "의 정의를 찾을 수 없습니다.";
							throw DumletSemaException(cur_fd_stack_.top()->source_file(), node->GetToken(), err);
						}
						result = static_cast<Decl*>(var_cd);
					}
				}
				
			}
			else
			{
				std::string err = "의미해석 오류 : 배열 " + arr_name + "의 정의를 찾을 수 없습니다.";
				throw DumletSemaException(cur_fd_stack_.top()->source_file(), mrn->GetToken(), err);
			}
		}
	}
	else if (arr_name_expr->GetNodeKind() == EAstNodeKind::eArrayRefNode)
	{ // 다차원 배열일 경우
		ArrayRefNode* arn = static_cast<ArrayRefNode*>(arr_name_expr);
		//result = Visit(arn);// 배열의 상위 차원을 방문. 즉 현재 node가 a[][]이면 a[] 을 방문.
		if (!arn->GetVarDecl())
		{
			std::string err = "의미해석 오류 : 배열 " + arn->GetName() + "의 정의를 찾을 수 없습니다.";
			throw DumletSemaException(cur_fd_stack_.top()->source_file(), arn->GetToken(), err);
		}
		node->SetVarDecl(arn->GetVarDecl());
	}
	else
	{
		std::string err = "의미해석 오류 : 배열 " + node->GetName() + "의 정의를 찾을 수 없습니다.";
		throw DumletSemaException(cur_fd_stack_.top()->source_file(), node->GetToken(), err);
	}

	Visit(node->GetIndexExpr());
	return result;
}

std::any dumlet::LocalResolver::Visit(VariableNode* node)
{
	std::any result;

	// 목적 : 변수 참조 VariableNode 와 변수 정의 VarDecl을 연결
	VarDecl* vd = nullptr;
	EnumDecl* ed = nullptr;

	// 이미 VarDecl 이나 EnumDecl 이 연결되어 있으면 정보만 리턴
	if (node->GetVarDecl())
	{
		ClassDecl* cd = GetClassDeclFromType(node->GetVarDecl()->GetType());
		if (cd)
			result = static_cast<Decl*>(cd);
		return result;
	}
	if (node->GetEnumDecl())
	{
		ed = node->GetEnumDecl();
		result = static_cast<Decl*>(ed);
		return result;
	}

	Scope* cur_scope = ss_->Top();
	if (!cur_scope)
	{
		std::string err = "의미해석 오류 : 변수 " + node->GetName() + "가 잘못된 위치에서 사용되었습니다.";
		throw DumletSemaException(cur_fd_stack_.top()->source_file(), node->GetToken(), err);
	}

	// 클로저에서 변수 포획
	CaptureVariable(node);

	if (node->GetThis())
	{// this 일 경우에는 class field 중에서 검색. ex) this.aa = 5;
		if (node->IsCapturedClass())
		{
			// Closure.0 { AA this_; void func() { ... } } 에서 this_ 찾기
			VarDecl* this_vd = cur_scope->FindVarDecl("this_");
			if (this_vd && this_vd->GetType()->IsClassTy())
			{
				ClassType* cty = static_cast<ClassType*>(this_vd->GetType());
				ClassDecl* captured_class = cty->GetClassDecl();
				this_vd->AddRefNode(node);
				vd = captured_class->GetField(node->GetName());
			}
			else 
			{
				std::string err = "의미해석 오류 : 클로저에서 변수 " + node->GetName() + "의 포획에 실패했습니다.";
				throw DumletSemaException(cur_fd_stack_.top()->source_file(), node->GetToken(), err);
			}
		}
		else if (node->GetName() == "this")
		{ // 명시적으로 this 를 호출한 경우
			vd = cur_scope->FindVarDecl("this");
		}
		else
		{
			vd = cur_fd_stack_.top()->GetMotherClass()->GetField(node->GetName());
		}
	}
	else
	{
		// 변수중에서 이름을 검색
		vd = cur_scope->FindVarDecl(node->GetName());
		if (!vd)
		{// 변수중에 이름이 없으면 enum 중에서 검색
			ed = sema_->context_->FindEnumDecl(node->GetName());
		}
	}

	if (vd)
	{
		node->SetVarDecl(vd);
		vd->Refered(); // reference count
		vd->AddRefNode(node);

		// 목적:1. VariableNode에 연결된 타입이 class 일경우 해당 ClassDecl이 존재하는지 검사
		//		2. 만약 ClassDecl 이 존재한다면 다음 단계의 처리를 위해 ClassDecl 정보를 넘김
		//		3. 만약 VariableNode 가 class 멤버 변수일 경우, class 멤버 function 안에서 참조되는 상황이면 this 설정
		// 참고 : 앞서서 LocalResolver.Resolve() 에서 모든 VariableNode 와 VarDecl을 연결했음
		ClassDecl* cd = GetClassDeclFromType(vd->GetType());
		if (cd)
			result = static_cast<Decl*>(cd);
		else 
		{ // enum 일 경우
			ed = GetEnumDeclFromType(vd->GetType());
			if (ed) {
				node->SetEnumDecl(ed);
				result = static_cast<Decl*>(ed);
			}
		}


		/*
		* this 포인터 설정
			현재 정의중인 함수의 mother class 혹은 base class 에 
			VarDecl 의 mother class가 존재하면 this 로 정의
		*/
		if (vd->GetMotherClass() != nullptr &&
			cur_fd_stack_.top()->GetMotherClass() != nullptr)
		{
			if (vd->GetMotherClass() == cur_fd_stack_.top()->GetMotherClass())
				node->SetThis(true);
			else
			{
				ClassDecl* cur_fd_mother_cd = cur_fd_stack_.top()->GetMotherClass();
				if (cur_fd_mother_cd->IsBaseClassOf(vd->GetMotherClass()))
					node->SetThis(true);
			}
		}
	}
	else if (ed)
	{
		node->SetEnumDecl(ed);
		result = static_cast<Decl*>(ed);
	}
	else {
		std::string err = "의미해석 오류 : 변수 " + node->GetName() + "의 정의를 찾을 수 없습니다.";
		throw DumletSemaException(cur_fd_stack_.top()->source_file(), node->GetToken(), err);
	}

	return result;
}

std::any dumlet::LocalResolver::Visit(MemberRefNode* node)
{
	// a.b.c 형태의 멤버 참조 접근에서 부모 class 의 ClassDecl 을 가져온다.
	std::any result;

	// 이미 VarDecl 이나 EnumDecl 이 연결되어 있으면 정보만 리턴
	if (node->GetVarDecl())
	{
		ClassDecl* cd = GetClassDeclFromType(node->GetVarDecl()->GetType());
		if (cd)
			result = static_cast<Decl*>(cd);
		return result;
	}

	std::string var_name = node->GetName();
	
	//result = node->GetParentExpr()->Accept(this);
	result = Visit(node->GetParentExpr());
	if (!result.has_value())
	{
		std::string err = "의미해석 오류 : 멤버 변수 " + node->GetName() + "의 정의를 찾을 수 없습니다.";
		throw DumletSemaException(cur_fd_stack_.top()->source_file(), node->GetToken(), err);
	}

	// MemberRefNode 의 name 이 부모 Class 에 있는지 검사
	Decl* decl = std::any_cast<Decl*>(result);
	if (decl->GetNodeKind() == EAstNodeKind::eClassDecl)
	{
		ClassDecl* cd = static_cast<ClassDecl*>(decl);
		VarDecl* vd = cd->GetField(var_name);
		if (vd)
		{
			node->SetVarDecl(vd);
			vd->AddRefNode(node);
			// VarDecl 의 type 이 class type 이면 ClassDecl 을 검색해서 다음으로 넘김
			Type* var_ty = vd->GetTypeNode()->GetType();
			if (var_ty->IsClassTy())
			{
				ClassDecl* var_cd = sema_->context_->FindClassDecl(var_ty->GetName());
				if (!var_cd)
				{
					std::string err = "의미해석 오류 : 멤버 변수 " + var_name + "의 타입 " + var_ty->GetName() + "의 정의를 찾을 수 없습니다.";
					throw DumletSemaException(cur_fd_stack_.top()->source_file(), node->GetToken(), err);
				}
				result = static_cast<Decl*>(var_cd);
			}
			

			// result 에 아무것도 없으면 aggregate type 이 아닌 것
		}
		else
		{
			std::string err = "의미해석 오류 : 멤버 변수 " + node->GetName() + "의 정의를 찾을 수 없습니다.";
			throw DumletSemaException(cur_fd_stack_.top()->source_file(), node->GetToken(), err);
		}
	}
	else if (decl->GetNodeKind() == EAstNodeKind::eEnumDecl)
	{
		EnumDecl* ed = static_cast<EnumDecl*>(decl);
		EnumConstantNode* ecn = ed->GetEnum(var_name);
		if (ecn)
			node->SetEnumDecl(ed);
		else
		{
			std::string err = "의미해석 오류 : 열거값의 정의를 찾을 수 없습니다.";
			throw DumletSemaException(cur_fd_stack_.top()->source_file(), node->GetToken(), err);
		}
	}
	else
	{
		std::string err = "의미해석 오류 : 멤버 변수" + node->GetName() + "의 정의를 찾을 수 없습니다.";
		throw DumletSemaException(cur_fd_stack_.top()->source_file(), node->GetToken(), err);
	}

	return result;
}


std::any dumlet::LocalResolver::Visit(StringLiteralNode* node)
{
	/*
	목적 : 문자열 상수를 상수 테이블에 등록, 상수 테이블 index 할당
	*/

	int ct_idx = sema_->AddConstToTable(node);
	node->SetConstantIndex(ct_idx);

	return std::any();
}

std::any dumlet::LocalResolver::Visit(NewOpNode* node)
{
	/*
	목적 : new operator 의 뒤에 오는 타입과 초기화 구문의 선언을 찾아서 NewOpNode 에 연결한다.

	참고 1 : new operator 로 생성 가능한 객체
		1. array 객체
			ex) int[] aa = new int[] { 1, 2, 3};

		2. class 객체
			ex) AA aa = new AA(99, "hello");
	
	참고 2 :
		NewOpNode::type_ 이 nullptr 일 경우는 int[] a = {1, 2, 3}; 같은 배열 초기화 문법이다.
		NewOpNode 생성시 정확한 타입을 유추할 수 없어, 이곳에서 뒤늦게 처리한다.

	배열 초기화 문법의 암시적 변환 :
		int[] a = {1, 2, 3};	// 변경 전
		// =========> 선언과 할당을 암시적으로 분리함.
		int[] a;
		a = new int[] {1, 2, 3};// 변경 후, Parser::ParseBlockItem() 에서 수행
	*/
	Visitor::Visit(node);

	if (!node->GetTypeExpr())
		NewArrayType(node);
	else
	{
		if (node->GetTypeExpr()->GetNodeKind() != EAstNodeKind::eTypeNode)
		{
			std::string err = "타입해석 오류 : new 연산자의 타입이 잘못되었습니다.";
			throw DumletSemaException(cur_fd_stack_.top()->source_file(), node->GetToken(), err);
		}

		TypeNode* tn = static_cast<TypeNode*>(node->GetTypeExpr());
		if (tn->GetType()->IsArrayTy())
			NewArrayType(node);
		else if (tn->GetType()->IsClassTy())
			NewClassType(node);
	}

	return std::any();
}

std::any dumlet::LocalResolver::Visit(DeleteOpNode* node)
{
	/*
	목적 : 소멸자를 연결
	*/
	if (node->GetExpr())
		Visit(node->GetExpr());
	
	if (node->GetExpr()->GetNodeKind() == EAstNodeKind::eVariableNode ||
		node->GetExpr()->GetNodeKind() == EAstNodeKind::eArrayRefNode ||
		node->GetExpr()->GetNodeKind() == EAstNodeKind::eMemberRefNode)
	{
		// DeleteOpNode::expr 이 가질 수 있는 노드 종류 
		//		VariableNode
		//		ArrayRefNode
		//		MemberRefNode
		LHSNode* ln = static_cast<LHSNode*>(node->GetExpr());
		CheckAssignmentTarget(ln);
		VarDecl* vd = ln->GetVarDecl();
		if (vd && vd->GetType()->IsClassTy())
		{
			ClassDecl* cd = sema_->context_->FindClassDecl(vd->GetType()->GetName());
			std::vector<FunctionDecl*>& fds = cd->GetOwnMethods();
			for (auto fd : fds)
			{
				if (fd->IsDtor())
				{
					node->SetDtorDecl(fd);
					break;
				}
			}
		}

		// delete aa;
		// aa = null; // 이부분 자동 추가
		ExprStmtNode* estmt = new ExprStmtNode(CreateAssignNull(node->GetExpr()));
		node->AddFinalizeAction(estmt);
	}
	else
	{
		std::string err = "타입해석 오류 : delete 연산자가 잘못된 변수를 참조하고 있습니다.";
		throw DumletSemaException(cur_fd_stack_.top()->source_file(), node->GetToken(), err);
	}

	return std::any();
}

std::any dumlet::LocalResolver::Visit(ClosureNode* node)
{
	// Closure ClassDecl 를 ClosureNode 에 셋팅
	if (!node->GetClosureClassDecl())
	{
		if (!node->GetClosureGenericClassDecl())
		{
			std::string err;
			err = "의미해석 오류 : 익명함수의 정의가 올바르지 않습니다. 익명함수를 정의하시거나 오류를 확인하세요.";
			throw DumletSemaException(cur_fd_stack_.top()->source_file(), node->GetToken(), err);
		}

		std::string closure_name = node->GetClosureGenericClassDecl()->GetName();
		ClassDecl* closure_cd = sema_->context_->FindClassDecl(closure_name);
		if (!closure_cd)
		{
			std::string err;
			err = "의미해석 오류 : 익명함수중에 generics 정의에 문제가 있는것 같습니다. 익명함수에 포함되어 있는 generics 를 확인하세요.";
			throw DumletSemaException(cur_fd_stack_.top()->source_file(), node->GetToken(), err);
		}
		ClassType* cty = sema_->context_->GetClassTypeFromDecl(closure_cd);

		node->SetClosureClassDecl(closure_cd);
		sema_->context_->AddClassType(cty);
	}

	// Closure class 를 순회하면 Local Resolve 수행
	if (node->GetClosureClassDecl()) 
	{
		ClassDecl* cousure_cd = node->GetClosureClassDecl();
		// Closure ClassDecl 을 순회하면서 Local Resolve 수행
		closure_cd_stack_.push(cousure_cd);
		Visit(cousure_cd);
		// ClassDecl 을 기반으로 Closure instance 생성 AST 구성
		//ClassType* cty = sema_->context_->GetClassTypeFromDecl(node->GetClosureClassDecl());
		ClassType* cty = static_cast<ClassType*>(cousure_cd->GetType());
		
		// Closure Class 의 Local resolve 완료후, 생성된 정보를 기반으로 클로저의 생성자 생성
		FunctionDecl* ctor = nullptr;
		if (!cousure_cd->GetOwnFields().empty())
			ctor = CreateClosureCtor(cty, cousure_cd);// 클로저 생성자 생성

		// 클로저 생성 표현식 생성, ex) new Closure.0(aa, b);
		NewOpNode* new_closure = nullptr;
		if (closure_cd_stack_.size() == 1)
			new_closure = node->CreateNewClosure(cty, true);
		else
			new_closure = node->CreateNewClosure(cty, false);
		node->SetNewClosureExpr(new_closure);

		ss_->PushTemp(cousure_cd->GetScope());
		if (ctor)
		{
			cousure_cd->GetScope()->AddFuncDecl(ctor);
			Visit(ctor);
		}
		ss_->Pop();
		closure_cd_stack_.pop();

		// new Closure.0() 표현식 순회
		Visit(node->GetNewClosureExpr());
	}

	return std::any();
}

std::any dumlet::LocalResolver::Visit(BlockNode* node)
{
	Scope* local_scope = new Scope(Scope::EScopeKind::eBlockScope);
	ss_->Push(local_scope);

	// VarDecl 들을 Local scope 에 등록
	auto& vars = node->GetVarDecls();
	for (auto var : vars)
	{
		if (var)
			local_scope->AddVarDecl(var);
	}

	// 블록 스코프에 있는 변수에 대해 ARC 혹은 local 키워드 처리
	auto local_vars = local_scope->GetLocalVarDeclsInScope(Scope::EScopeKind::eBlockScope);
	for (auto local_var : local_vars)
	{
		if (sema_->context_->arc_enabled())
		{
			// ARC 옵션일 때, 모든 클래스 타입 변수에 대해 decref() 를 호출한다.
			if (!node->IsLastReturnNode())
			{ // 마지막이 return 이 아닐때만 처리한다. return 일 때는 return 문에서 따로 처리하기 때문.
				if (local_var->GetType()->IsObjectTy() && 
					local_var->GetName() != "this")
				{
					VariableNode* vn = new VariableNode(local_var->GetName());
					vn->SetVarDecl(local_var);
					FuncCallNode* call_decref = CreateDecRefCall(vn);
					node->AddFinalizeAction(new ExprStmtNode(call_decref));
				}
			}
		}
		else
		{
			// ARC 옵션이 아닐 때
			// local 키워드가 표시된 변수는 블록의 마지막에 자동으로 delete 를 수행한다.
			if (local_var->IsLocal() && !node->IsLastReturnNode())
			{ // return 문으로 끝나는 block 에는 삽입하지 않음
				if (local_var->GetType()->IsObjectTy())
				{
					IfNode* f_action = CreateIfNotNullThenDelete(local_var);
					node->AddFinalizeAction(f_action);
				}
			}
		}
	}

	//Visitor::Visit(node); 순회
	//auto& vars = node->GetVarDecls();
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

	node->SetScope(local_scope);
	ss_->Pop();
	
	return std::any();
}

std::any dumlet::LocalResolver::Visit(CaseNode* node)
{
	Scope* local_scope = new Scope(Scope::EScopeKind::eCaseScope);
	ss_->Push(local_scope);

	// VarDecl 들을 Local scope 에 등록
	auto& vars = node->GetVarDecls();
	for (auto var : vars)
		if (var)
			local_scope->AddVarDecl(var);

	Visitor::Visit(node);

	node->SetScope(local_scope);
	ss_->Pop();
	return std::any();
}

std::any dumlet::LocalResolver::Visit(BreakNode* node)
{
	// 둘러쌓인 for, while 안에 정의된 local 변수 등록
	Scope* cur_scope = ss_->Top();
	std::vector<VarDecl*> local_vars = cur_scope->GetLocalVarDeclsInScope(Scope::EScopeKind::eLoopScope);
	for (auto local_var : local_vars)
	{
		if (sema_->context_->arc_enabled())
		{
			// ARC 옵션이 있을 때는 return 전에 모든 지역변수에 대해 decref() 삽입
			if (local_var->GetType()->IsObjectTy() && 
				local_var->GetName() != "this")
			{
				VariableNode* vn = new VariableNode(local_var->GetName());
				vn->SetVarDecl(local_var);
				FuncCallNode* call_decref = CreateDecRefCall(vn);
				node->AddFinalizeAction(new ExprStmtNode(call_decref));
			}
		}
		else
		{
			if (local_var->GetType()->IsObjectTy() && local_var->IsLocal())
			{
				IfNode* f_action = CreateIfNotNullThenDelete(local_var);
				node->AddFinalizeAction(f_action);
			}
		}
	}

	Visitor::Visit(node);
	return std::any();
}

std::any dumlet::LocalResolver::Visit(ContinueNode* node)
{
	// 둘러쌓인 for, while 안에 정의된 local 변수 등록
	Scope* cur_scope = ss_->Top();
	std::vector<VarDecl*> local_vars = cur_scope->GetLocalVarDeclsInScope(Scope::EScopeKind::eLoopScope);
	for (auto local_var : local_vars)
	{
		if (sema_->context_->arc_enabled())
		{
			// ARC 옵션이 있을 때는 return 전에 모든 지역변수에 대해 decref() 삽입
			if (local_var->GetType()->IsObjectTy() && 
				local_var->GetName() != "this")
			{
				VariableNode* vn = new VariableNode(local_var->GetName());
				vn->SetVarDecl(local_var);
				FuncCallNode* call_decref = CreateDecRefCall(vn);
				node->AddFinalizeAction(new ExprStmtNode(call_decref));
			}
		}
		else
		{
			if (local_var->GetType()->IsObjectTy() && local_var->IsLocal())
			{
				IfNode* f_action = CreateIfNotNullThenDelete(local_var);
				node->AddFinalizeAction(f_action);
			}
		}
	}

	Visitor::Visit(node);
	return std::any();
}

std::any dumlet::LocalResolver::Visit(ForNode* node)
{
	Scope* local_scope = new Scope(Scope::EScopeKind::eLoopScope);
	ss_->Push(local_scope);

	if (!node->GetInitVarDecls().empty())
	{
		for (auto init_vd : node->GetInitVarDecls())
		{
			local_scope->AddVarDecl(init_vd);
			Visit(init_vd);
		}
	}
	if (!node->GetInitExprs().empty())
	{
		for (auto init_expr : node->GetInitExprs())
			Visit(init_expr);
	}

	if (node->GetCond())
		Visit(node->GetCond());
	if (node->GetInc())
		Visit(node->GetInc());

	// TODO : foreach 형태의 for 일 때도 순회 하도록 적용
	if (node->GetBody())
		Visit(node->GetBody());

	node->SetScope(local_scope);
	ss_->Pop();
	return std::any();
}

std::any dumlet::LocalResolver::Visit(ReturnNode* node)
{
	// 현재 스코프에서 함수까지에 정의된 local 변수 등록
	Scope* cur_scope = ss_->Top();
	std::vector<VarDecl*> local_vars = cur_scope->GetLocalVarDeclsInScope(Scope::EScopeKind::eFunctionScope);
	for (auto local_var : local_vars)
	{
		if (sema_->context_->arc_enabled())
		{
			// ARC 옵션이 있을 때는 return 전에 모든 지역변수에 대해 decref() 삽입
			if (local_var->GetType()->IsObjectTy() &&
				local_var->GetName() != "this")
			{
				VariableNode* vn = new VariableNode(local_var->GetName());
				vn->SetVarDecl(local_var);
				FuncCallNode* call_decref = CreateDecRefCall(vn);
				node->AddFinalizeAction(new ExprStmtNode(call_decref));
			}
		}
		else
		{
			// local 키워드가 있는 변수들은 삭제
			if (local_var->GetType()->IsObjectTy() && local_var->IsLocal())
			{
				IfNode* f_action = CreateIfNotNullThenDelete(local_var);
				node->AddFinalizeAction(f_action);
			}
		}
	}
	Visitor::Visit(node);
	return std::any();
}

std::any dumlet::LocalResolver::Visit(WhileNode* node)
{
	Scope* local_scope = new Scope(Scope::EScopeKind::eLoopScope);
	ss_->Push(local_scope);

	Visitor::Visit(node);

	node->SetScope(local_scope);
	ss_->Pop();

	return std::any();
}

std::any dumlet::LocalResolver::Visit(DoWhileNode* node)
{
	Scope* local_scope = new Scope(Scope::EScopeKind::eLoopScope);
	ss_->Push(local_scope);

	Visitor::Visit(node);

	node->SetScope(local_scope);
	ss_->Pop();
	return std::any();
}

FunctionDecl* dumlet::LocalResolver::DeduceFuncInScope(FuncCallNode* node, std::string func_name)
{
	// 함수 후보 추출
	Scope* cur_scope = ss_->Top();
	std::vector<FunctionDecl*> candidate_fds = cur_scope->FindFuncDecls(func_name);

	// argument 목록
	std::vector<ExprNode*>& args = node->GetArgs()->GetExprs();

	return DeduceFuncImpl(candidate_fds, args);
}

FunctionDecl* dumlet::LocalResolver::DeduceFuncInClassMember(ClassDecl* cd, FuncCallNode* node, std::string func_name)
{
	// ClassDecl 에서 member FunctionDecl 찾아서 연결
	auto methods = cd->GetAllMethods();
	std::vector<FunctionDecl*> candidate_fds;

	// 함수 후보 추출
	for (auto method : methods)
	{
		if (method->GetName() == func_name)
			candidate_fds.push_back(method);
	}

	// argument 목록
	std::vector<ExprNode*>& args = node->GetArgs()->GetExprs();

	return DeduceFuncImpl(candidate_fds, args);
}

// 생성자 추론
FunctionDecl* dumlet::LocalResolver::DeduceCtor(ClassDecl* cd, std::vector<ExprNode*>& args)
{
	std::vector<FunctionDecl*> candidate_fds;

	// 생성자 후보 함수 추출
	std::vector<FunctionDecl*>& fds = cd->GetOwnMethods();
	for (auto fd : fds)
	{
		if (fd->IsCtor())
			candidate_fds.push_back(fd);
	}

	return DeduceFuncImpl(candidate_fds, args);
}

FunctionDecl* dumlet::LocalResolver::DeduceFuncImpl(std::vector<FunctionDecl*>& candiate_fds, std::vector<ExprNode*>& args)
{
	// # 1666 함수 호출시 정확한 함수 정의 추측
	// 1. 함수의 파라미터 타입과 개수가 정확히 일치하는 함수가 있으면 선택
	TypeEvaluator te(sema_->context_);
	for (auto fd : candiate_fds)
	{
		int this_factor = 0; // parameter에 this 가 있는 경우 위치 보정을 위한 변수.
		std::vector<VarDecl*>& params = fd->GetParams();

		// check size
		if (!params.empty() && params[0]->GetName() == "this")
		{ // 클래스 멤버 함수일 경우
			if (params.size() - 1 != args.size())
				continue;

			// 파라미터-1 와 인자의 개수가 일치할 경우 아래로 가서 구체적인 타입을 비교
			this_factor = 1;
		}
		else
		{ // 일반 함수 일 경우
			if (params.size() != args.size())
				continue;

			// 파라미터와 인자의 개수가 일치할 경우 아래로 가서 구체적인 타입을 비교
			this_factor = 0;
		}
		/*
		if (params.size() != args.size())
		{	// parameter 목록과 argument 목록의 개수가 다를경우 this 때문이 아닌지 검사한다.
			if (!params.empty())
			{
				if (params[0]->GetName() != "this")
					continue;

				this_factor = 1;
			}
		}
		*/

		// check argument types
		bool found = true;
		for (int i = 0; i < params.size() - this_factor; i++)
		{
			Type* argty = te.Evaluate(args[i]);
			Type* paramty = params[i + this_factor]->GetType();
			if ( paramty != argty)
			{
				// foo(null) 처럼 class 나 object 위치에 null 을 입력하는 경우는 합법이다.
				if (!paramty->IsObjectTy() || 
					args[i]->GetNodeKind() != EAstNodeKind::eNullLiteralNode)
				{
					found = false;
					break;
				}
			}
		}

		if (found)
			return fd;
	}

	// 2. 정확하게 일치하는 함수 정의가 없는 경우, argument 가 함수 파라미터 타입으로 casting 가능 할 경우 선택
	for (auto fd : candiate_fds)
	{
		int this_factor = 0; // parameter에 this 가 있는 경우 위치 보정을 위한 변수.
		std::vector<VarDecl*>& params = fd->GetParams();

		// check size
		this_factor = !params.empty() && params[0]->GetName() == "this" ? 1 : 0;
		if (params.size() != args.size() + this_factor)
			continue;

		// check argument types
		bool found = true;
		for (int i = 0; i < params.size() - this_factor; i++)
		{
			if (!te.CanEvaluate(params[i + this_factor]->GetType(), args[i]))
			{
				found = false;
				break;
			}
		}

		if (found)
			return fd;
	}

	return nullptr;
}

FunctionDecl* dumlet::LocalResolver::DeduceGenericFuncInScope(FuncCallNode* node, std::string func_name)
{
	Scope* cur_scope = ss_->Top();
	std::vector<GenericFunctionDecl*> candidate_gfds = cur_scope->FindGenericFuncDecls(func_name);
	
	std::vector<ExprNode*>& args = node->GetArgs()->GetExprs();
	return DeduceGenericFuncImpl(candidate_gfds, args);
}

FunctionDecl* dumlet::LocalResolver::DeduceGenericFuncInClassMember(ClassDecl* cd, FuncCallNode* node, std::string func_name)
{
	// ClassDecl 에서 member FunctionDecl 찾아서 연결
	auto generic_methods = cd->GetOwnGenericMethods();
	std::vector<GenericFunctionDecl*> candidate_gfds;

	// 함수 후보 추출
	for (auto generic_method : generic_methods)
	{
		if (generic_method->GetName() == func_name)
			candidate_gfds.push_back(generic_method);
	}

	// argument 목록
	std::vector<ExprNode*>& args = node->GetArgs()->GetExprs();

	return DeduceGenericFuncImpl(candidate_gfds, args);
}

FunctionDecl* dumlet::LocalResolver::DeduceGenericFuncImpl(std::vector<GenericFunctionDecl*>& candiate_gfds, std::vector<ExprNode*>& args)
{
	std::vector<Type*> arg_tys; // 함수호출의 인자로 제공된 타입

	/*
	* ex)
	<T, S> void foo(List<T> t, AA<S> s) {...}

	List<int> tt;
	AA<float> ss;
	foo(tt, ss);

		- arg_tys : List<int>, AA<float>
		- generic_param_tys : List<T>, AA<S>
		- deduced_tys : T, S 에 해당하는 int, float
	*/

	// 1. 함수 호출의 모든 인자들의 타입을 arg_tys 에 저장함.
	TypeEvaluator te(sema_->context_);
	for (auto arg : args)
	{
		Type* arg_ty = te.Evaluate(arg);
		if (!arg_ty)
			return nullptr;

		if (arg_ty->GetGenericOriginTy()) // GenericType 에서 실체화된 타입이면 GenericType 을 입력한다.
			arg_tys.push_back(arg_ty->GetGenericOriginTy());
		else
			arg_tys.push_back(arg_ty);
	}

	// 2. generic 함수중 이름이 일치하는 것이 있는지 검색
	for (auto gfd : candiate_gfds)
	{
		std::vector<Type*> generic_param_tys; // generic 함수의 파라미터로 제공된 타입
		std::vector<std::pair<GenericType*, Type*>> deduced_tys; // type parameter 로 추론된 타입
		std::vector<Type*> type_arguments;

		generic_param_tys = gfd->GetParamTypes(); // 이 함수의 파라미터들의 타입의 목록
		// 3. 일치하는 generic 함수가 있으면 파라미터 개수가 일치하는지 비교
		if (generic_param_tys.size() != arg_tys.size())
			continue;

		// 4. 앞서 만들어둔 arg_types 으로 type parameter 의 타입 추측
		// arg_types 와 GenericFunctionDecl 의 Param type 을 DFS 로 탐색한다.
		deduced_tys = DeduceTypeArguments(gfd->GetGenericTypeParams(), generic_param_tys, arg_tys);

		// 5. type parameter 의 정의 순서에 따라 type argument 를 정렬한 목록을 얻는다.
		type_arguments = GetTypeArgumentInOrder(gfd->GetGenericTypeParams(), deduced_tys);

		// 5.1 결과물과 type parameter 의 개수가 맞지 않으면, 중간에 추측이 실패한 것으로 간주하고 다음 후보 함수로 넘어간다.
		if (type_arguments.size() != gfd->GetGenericTypeParams().size())
			continue;

		// 6. type arguments 로 generic 함수를 instantiation 한다.
		GenericsInstantiator gi(sema_->context_);
		FunctionDecl* result_fd = gi.Instantiate(gfd, type_arguments);

		// 7. ASTContext 와 scope 에 등록
		if (gfd->GetMotherClass())
		{ // 클래스 멤버 변수로 등록
			gfd->GetMotherClass()->AddMethod(result_fd);
			if (gfd->GetMotherClass()->GetScope())
				gfd->GetMotherClass()->GetScope()->AddFuncDecl(result_fd);
			result_fd->SetThisPtr(static_cast<ClassType*>(gfd->GetMotherClass()->GetType()));
		}
		else
		{ // 전역 함수로 등록
			sema_->context_->AddFuncDecl(result_fd);
			sema_->top_level_scope_->AddFuncDecl(result_fd);
		}

		return result_fd;
	}
	return nullptr;
}

std::vector<std::pair<GenericType*, Type*>> 
dumlet::LocalResolver::DeduceTypeArguments(
	std::vector<GenericType*>& type_params, // generic 타입 파라미터 타입
	std::vector<Type*>& generic_param_tys, // generic 함수의 파라미터 타입들
	std::vector<Type*>& arg_tys) // 함수 호출시 파라미터 타입
{
	std::vector<std::pair<GenericType*, Type*>> type_param_type_arg_pairs;

	std::vector<Type*>::iterator gpty_itr = generic_param_tys.begin();
	std::vector<Type*>::iterator arty_itr = arg_tys.begin();
	for (; gpty_itr != generic_param_tys.end(); gpty_itr++, arty_itr++)
	{
		std::vector<std::pair<GenericType*, Type*>> tmp;
		tmp = DeduceTypeArgumentsImpl(type_params, (*gpty_itr), (*arty_itr));
		if (!tmp.empty())
			std::copy(tmp.begin(), tmp.end(), std::back_inserter(type_param_type_arg_pairs));
	}

	return type_param_type_arg_pairs;
}

std::vector<std::pair<GenericType*, Type*>> 
dumlet::LocalResolver::DeduceTypeArgumentsImpl( 
	std::vector<GenericType*>& type_params, Type* generic_param_ty, Type* arg_ty)
{
	GenericType* gparam_ty = nullptr, * garg_ty = nullptr;
	std::vector<std::pair<GenericType*, Type*>> type_param_type_arg_pairs;

	// 대상이 GenericType 이 아니면 타입 추측의 대상이 아님.
	if (!generic_param_ty->IsGenericTy())
		return std::vector<std::pair<GenericType*, Type*>>();
	gparam_ty = static_cast<GenericType*>(generic_param_ty);
	
	if (!arg_ty->IsGenericTy())
	{
		if (gparam_ty->IsTerminal() && IsTypeParam(type_params, gparam_ty))
		{ // Type parameter 를 찾았을 때
			// TODO : 혹시 이미 존재하는 type param 매칭 타입이 뒤에 입력되는 매칭 타입과 다를 경우 오류 생성
			if (!HasTypeParamArgTyPair(type_param_type_arg_pairs, gparam_ty)) // 중복 체크
				type_param_type_arg_pairs.push_back(std::make_pair(gparam_ty, arg_ty));
			return type_param_type_arg_pairs;
		}
		else
			throw DumletSemaException(cur_fd_stack_.top()->source_file(), nullptr, "의미해석 오류 : generic 함수의 타입 추론과정에 오류가 있습니다. 한쪽의 타입이 generic 타입 형식이 아닙니다.");
	}
	garg_ty = static_cast<GenericType*>(arg_ty);
	if (gparam_ty->GetTypeVars().size() != garg_ty->GetTypeVars().size())
		return {};

	// type variable 을 탐색하면서 type parameter 를 찾는다.
	std::vector<Type*>::iterator gpty_itr = gparam_ty->GetTypeVars().begin();
	std::vector<Type*>::iterator arty_itr = garg_ty->GetTypeVars().begin();
	for (; gpty_itr != gparam_ty->GetTypeVars().end(); gpty_itr++, arty_itr++)
	{
		std::vector<std::pair<GenericType*, Type*>> tmp;
		tmp = DeduceTypeArgumentsImpl(type_params, (*gpty_itr), (*arty_itr));
		if (!tmp.empty())
			std::copy(tmp.begin(), tmp.end(), std::back_inserter(type_param_type_arg_pairs));
	}

	return type_param_type_arg_pairs;
}

bool dumlet::LocalResolver::IsTypeParam(std::vector<GenericType*>& type_params, GenericType* type_param_candidate)
{
	for (auto type_param : type_params)
	{
		if (type_param->GetName() == type_param_candidate->GetName())
			return true;
	}
	return false;
}

bool dumlet::LocalResolver::HasTypeParamArgTyPair(std::vector<std::pair<GenericType*, Type*>>& type_param_arg_ty_pairs, GenericType* gt)
{
	for (auto type_param_arg_ty_pair : type_param_arg_ty_pairs)
	{
		if (type_param_arg_ty_pair.first->GetName() == gt->GetName())
			return true;
	}
	return false;
}

std::vector<Type*> dumlet::LocalResolver::GetTypeArgumentInOrder(
	std::vector<GenericType*>& type_params, 
	std::vector<std::pair<GenericType*, Type*>>& type_param_arg_ty_pairs)
{
	std::vector<Type*> type_arg;

	for (auto type_param : type_params)
	{
		auto it = std::find_if(type_param_arg_ty_pairs.begin(),
			type_param_arg_ty_pairs.end(),
			[&](std::pair<GenericType*, Type*> input) -> bool
			{ 
				if (input.first->GetName() == type_param->GetName())
					return true;
				return false;
			});

		if (it != type_param_arg_ty_pairs.end())
			type_arg.push_back(it->second);
		/*else
			throw DumletSemaException(cur_fd_stack_.top()->source_file(), nullptr, "의미해석 오류 : generic 함수의 type parameter 에 타입을 알 수 없는 타입이 있습니다.");*/
	}

	return type_arg;
}


void dumlet::LocalResolver::CalcArrayDimSize(std::vector<int>& out_arr_dim, ExprListNode* el, int depth)
{
	// 목적 : ExprListNode 에서 배열의 차원별 크기 계산.
	// 참고 : 차원별 크기는 타입의 역순으로 out_arr_dim 에 담기게 된다.
	// ex)  {1, 2} => 2 : 실제 타입은 int[2]
	//		{{1, 2, 3}, {4, 5, 6}} => 3, 2 : 실제 타입은 int[2][3]
	//		{{{1, 1, 1, 1}, {2, 2, 2, 2}, {3, 3, 3, 3}}, {{4, 4, 4, 4}, {5, 5, 5, 5}, {6, 6, 6, 6}}} => 4, 3, 2 : 실제 타입은 int[2][3][4]

	if (el->GetExprListKind() != ExprListNode::EExprListNodeKind::eArrayInitializer)
		return;

	if (out_arr_dim.size() < depth)
		out_arr_dim.push_back(-1);

	std::vector<ExprNode*>& exprs = el->GetExprs();
	int cur_arr_size = out_arr_dim[depth - 1];
	int expr_size = exprs.size();
	if (cur_arr_size < expr_size)
		out_arr_dim[depth - 1] = exprs.size();

	for (auto expr : exprs)
	{
		if (expr->GetNodeKind() == EAstNodeKind::eExprListNode)
			CalcArrayDimSize(out_arr_dim, static_cast<ExprListNode*>(expr), depth + 1);
	}

	return;
}


void dumlet::LocalResolver::NewArrayType(NewOpNode* node)
{
	/*
	목적 : 배열 선언 - 초기화 표현식 처리
		ex) int[] a = {1, 2, 3};

	참고 :
		NewOpNode::type_ 이 nullptr 일 경우는 int[] a = {1, 2, 3}; 같은 배열 초기화 문법이다.
		NewOpNode::type_ 이 nullptr 인 이유는 아직 배열의 크기 계산을 하지 않았기 때문에 type을 확정할 수 없었기 때문이다.

	배열 초기화 문법의 암시적 변환 :
		int[] a = {1, 2, 3};	// 변경 전
		// =========> 선언과 할당을 암시적으로 분리함.
		int[] a;
		a = new int[] {1, 2, 3};// 변경 후, Parser::ParseBlockItem() 에서 변환 수행

	TODO : ArrayType 의 크기를 AST 단계에서 확정할 수 있는지 살펴보기
	*/
	if (!node->GetTypeExpr())
	{ // 배열 초기화 문법일 경우, lhs 에서 타입을 얻어와서 NewOpNode 에 설정한다.
		if (node->GetParentNode()->GetNodeKind() == EAstNodeKind::eAssignNode)
		{
			// 아래 코드를 실행하기 전에 먼저 MemberRefResolver 가 실행되어야 한다.
			AssignNode* an = static_cast<AssignNode*>(node->GetParentNode());
			if (an->GetLHS()->GetNodeKind() == EAstNodeKind::eVariableNode ||
				an->GetLHS()->GetNodeKind() == EAstNodeKind::eArrayRefNode ||
				an->GetLHS()->GetNodeKind() == EAstNodeKind::eMemberRefNode)
			{
				LHSNode* ln = static_cast<LHSNode*>(an->GetLHS());
				VarDecl* var = ln->GetVarDecl();
				node->SetTypeExpr(var->GetTypeNode());
			}
			else
			{
				std::string err = "타입해석 오류 : 배열의 할당에 오류가 있습니다.";
				throw DumletSemaException(cur_fd_stack_.top()->source_file(), node->GetToken(), err);
			}
		}
		else
		{
			std::string err = "타입해석 오류 : 배열의 할당에 오류가 있습니다.";
			throw DumletSemaException(cur_fd_stack_.top()->source_file(), node->GetToken(), err);
		}
	}


	// new int[2+3][5*2] 처럼 size 가 expression 으로 되어 있는 경우를 처리한다.
	ArrayType* aty = nullptr;
	TypeNode* tn = static_cast<TypeNode*>(node->GetTypeExpr());
	if (tn && tn->GetType()->IsArrayTy())
	{
		// ArrayType 등록. 다차원 배열일 때도 base type 을 하나씩 순회 하면서 등록한다.
		aty = static_cast<ArrayType*>(tn->GetType());
		for (; aty->IsArrayTy(); aty = static_cast<ArrayType*>(aty->GetBaseTy()))
		{
			ValueEvaluator eval;
			int length = 0;
			if (aty->GetLengthExpr())
			{
				if (eval.EvaluateInt(aty->GetLengthExpr(), length) == EResult::eSuccess)
					aty->SetLength(length);
			}

			// TODO : ASTContext 안에 중복 타입이 있으면 현재 들고 있는 type 은 삭제하고 ASTContext 안의 타입으로 교체하기
			sema_->context_->AddArrayType(aty);
		}
	}
	else
	{
		std::string err = "타입해석 오류 : new 연산자에서 정의된 배열의 차원과 초기화문의 배열의 차원이 다릅니다.";
		throw DumletSemaException(cur_fd_stack_.top()->source_file(), node->GetToken(), err);
	}
	

	// 배열 초기화 표현식에서 배열크기 추측
	// 각 차원에서 최대값을 구한후, 그것을 배열의 크기로 한다.
	//int[] a = { 1, 2, 3 }; // int[3] 을 추측해야 한다.
	if (node->GetInitExpr() && 
		node->GetInitExpr()->GetNodeKind() == EAstNodeKind::eExprListNode)
	{
		Visit(node->GetInitExpr());
		ExprListNode* el = static_cast<ExprListNode*>(node->GetInitExpr());
		if (el->GetExprListKind() == ExprListNode::EExprListNodeKind::eArrayInitializer)
		{
			// 배열의 차원크기를 얻어온다.
			// int[2][3][4] 라면 arr_dim 에 {2, 3, 4} 가 들어 있는 식.
			std::vector<int> arr_dim;
			CalcArrayDimSize(arr_dim, el, 1);
			std::reverse(arr_dim.begin(), arr_dim.end()); // 역순으로 들어있는 차원별 길이를 정순으로 변경
			// 만약 크기가 0 인 것이 있으면 크기를 1로 변경
			for (auto& dim : arr_dim)
				if (dim == 0)
					dim = 1;

			if (tn && tn->GetType()->IsArrayTy())
			{
				aty = static_cast<ArrayType*>(tn->GetType());
				// 입력된 타입과 초기화 타입의 차원이 다르면 오류
				if (arr_dim.size() != aty->GetDimension())
				{
					std::string err = "타입해석 오류 : new 연산자에서 정의된 배열의 차원과 초기화문의 배열의 차원이 다릅니다.";
					throw DumletSemaException(cur_fd_stack_.top()->source_file(), tn->GetToken(), err);
				}

				auto itr = arr_dim.begin();
				for (; aty->IsArrayTy(); aty = static_cast<ArrayType*>(aty->GetBaseTy()))
				{
					// 명시적으로 배열 크기를 지정한 경우에는 그것을 우선함.
					if (aty->GetLength() == 0)
						aty->SetLength(*itr);
					itr++;
				}
				aty = static_cast<ArrayType*>(tn->GetType());
				aty->UpdateSizeAndName();
				sema_->context_->AddArrayType(aty);
			}
			else
			{
				std::string err = "타입해석 오류 : new 연산자에서 정의된 배열의 차원과 초기화문의 배열의 차원이 다릅니다.";
				throw DumletSemaException(cur_fd_stack_.top()->source_file(), tn->GetToken(), err);
			}
		}
		else
		{
			std::string err = "타입해석 오류 : new 연산자의 배열 초기화문에 잘못된 형식의 초기화 리스트가 제공되었습니다.";
			throw DumletSemaException(cur_fd_stack_.top()->source_file(), tn->GetToken(), err);
		}
	}
}


void dumlet::LocalResolver::NewClassType(NewOpNode* node)
{
	TypeNode* tn = static_cast<TypeNode*>(node->GetTypeExpr());
	ClassType* cty = static_cast<ClassType*>(tn->GetType());

	if (node->GetInitExpr() &&
		node->GetInitExpr()->GetNodeKind() == EAstNodeKind::eExprListNode)
	{ // 초기화 표현식이 있으면 처리
		ExprListNode* el = static_cast<ExprListNode*>(node->GetInitExpr());
		if (el->GetExprListKind() == ExprListNode::EExprListNodeKind::eArguments)
		{
			// 생성자 선택 추측
			// 1. argument 의 type 과 constructor 의 type 이 일치하는 생성자 선택
			// 2. type 이 일치하지 않는 경우 Convert 가능한지 검사후 가능하면 가장 비슷한 생성자 선택
			//ClassDecl* cd = sema_->context_->FindClassDecl(cty->GetName());
			ClassDecl* cd = cty->GetClassDecl();
			auto& args = el->GetExprs();
			
			FunctionDecl* ctor_fd = DeduceCtor(cd, args);
			if (!ctor_fd)
			{ // 생성자 추론 실패
				std::string err = "타입해석 오류 : 적절한 생성자를 찾을 수 없습니다.";
				throw DumletSemaException(cur_fd_stack_.top()->source_file(), tn->GetToken(), err);
			}

			node->SetCtorDecl(ctor_fd);
		}
		else
		{
			std::string err = "타입해석 오류 : new 연산자의 클래스 생성자의 인자 목록에 오류가 있습니다.";
			throw DumletSemaException(cur_fd_stack_.top()->source_file(), node->GetToken(), err);
		}
	}
	else
	{
		// default constructor
		ClassDecl* cd = sema_->context_->FindClassDecl(cty->GetName());
		std::vector<FunctionDecl*>& fds = cd->GetOwnMethods();
		for (auto fd : fds)
		{
			if (fd->IsDefaultCtor())
			{
				node->SetCtorDecl(fd);
				return;
			}
		}
	}
}

ClassDecl* dumlet::LocalResolver::GetClassDeclFromType(Type* varty)
{
	ClassDecl* cd = nullptr;

	if (varty->IsClassTy())
	{
		ClassType* cty = static_cast<ClassType*>(varty);
		cd = cty->GetClassDecl();
	}
	else if (varty->IsArrayTy())
	{
		ArrayType* aty = static_cast<ArrayType*>(varty);
		if (aty->GetOriginTy()->IsClassTy())
		{
			ClassType* cty = static_cast<ClassType*>(aty->GetOriginTy());
			cd = cty->GetClassDecl();
		}
	}
	return cd;
}

EnumDecl* dumlet::LocalResolver::GetEnumDeclFromType(Type* type)
{
	EnumDecl* ed = nullptr;

	if (type->IsEnumTy())
	{
		EnumType* ety = static_cast<EnumType*>(type);
		ed = ety->get_decl();
	}

	return ed;
}

FunctionDecl* dumlet::LocalResolver::ResolveClosureCall(LHSNode* call_name, FuncCallNode* call, VarDecl* closure_decl)
{
	if (!closure_decl || !closure_decl->GetType()->IsClosureTy())
		return nullptr;

	std::string func_name = closure_decl->GetName();

	// Closure 함수 호출 처리
	if (!closure_decl->GetType()->IsClassTy())
	{
		std::string err = "의미해석 오류 : 익명 함수 변수" + func_name + "의 타입이 잘못되었습니다.";
		throw DumletSemaException(cur_fd_stack_.top()->source_file(), call_name->GetToken(), err);
	}
	ClassType* cty = static_cast<ClassType*>(closure_decl->GetType());
	ClassDecl* cd = cty->GetClassDecl();
	FunctionDecl* func_fd = cd->FindMethod("func");
	if (!func_fd)
	{
		std::string err = "의미해석 오류 : 익명 함수의 정의가 잘못되었습니다. 익명함수의 정의를 확인하세요.";
		throw DumletSemaException(cur_fd_stack_.top()->source_file(), call_name->GetToken(), err);
	}
	FunctionType* fty = nullptr;
	if (!func_fd->GetType())
		fty = sema_->context_->GetFuncTypeFromDecl(func_fd);
	else
		fty = static_cast<FunctionType*>(func_fd->GetType());

	std::vector<Type*>& param_tys = fty->GetParamTys();

	// 함수 호출의 argument 들의 타입 수집
	std::vector<Type*> arg_tys;
	TypeEvaluator te(sema_->context_);
	for (auto arg_expr : call->GetArgs()->GetExprs())
	{
		Type* ty = te.Evaluate(arg_expr);
		arg_tys.push_back(ty);
	}

	// closure의 타입과 함수 호출의 argument 타입이 일치하면 선택
	if (param_tys.size() - 1 != arg_tys.size()) // this 포인터 제외
	{
		std::string err = "의미해석 오류 : 익명 함수 " + func_name + "의 호출에 사용된 인자가 정확하지 않습니다. 타입이나 인자의 갯수를 확인하십시오.";
		throw DumletSemaException(cur_fd_stack_.top()->source_file(), call_name->GetToken(), err);
	}
	bool found = true;
	for (int i = 0; i < param_tys.size() - 1; ++i) // this 포인터 제외
	{
		if (param_tys[i + 1] != arg_tys[i])
			found = false;
	}

	// Closure 선언을 찾았으면 설정
	if (found)
	{
		call->SetClosureVarDecl(closure_decl);
		call_name->SetVarDecl(closure_decl);
		call_name->SetFuncCall(false); // 나중에 MemberRefNode 에서 설정하므로 이곳에서는 false 로 설정
		return func_fd;
	}
	else
	{
		std::string err = "의미해석 오류 : 익명 함수 " + func_name + "의 호출에 사용된 인자가 정확하지 않습니다. 타입이나 인자의 갯수를 확인하십시오.";
		throw DumletSemaException(cur_fd_stack_.top()->source_file(), call_name->GetToken(), err);
	}

	return nullptr;
}

FunctionDecl* dumlet::LocalResolver::CreateClosureCtor(ClassType* closure_ty, ClassDecl* closure_cd)
{
	std::vector<VarDecl*>& captured_vars = closure_cd->GetOwnFields();

	// Closure 클래스에 생성자 추가
	FunctionDecl* fd = CreateClosureCtorImpl(closure_cd, new TypeNode(sema_->context_->GetVoidTy()), captured_vars);
	fd->SetThisPtr(closure_ty);
	return fd;
}

FunctionDecl* dumlet::LocalResolver::CreateClosureCtorImpl(ClassDecl* mother_cd, TypeNode* retty, std::vector<VarDecl*>& params)
{
	FunctionDecl* closure_ctor = new FunctionDecl(retty, mother_cd->GetName());
	BlockNode* body = new BlockNode();

	/*
	* 다음과 같은 형태의 생성자를 생성
	Closure.0(AA a, int b, ...) {
		this.a = a;
		this.b = b;
		...
	}
	*/
	for (auto param_vd : params)
	{
		VarDecl* cur_param = static_cast<VarDecl*>(param_vd->Clone()); // 복사
		cur_param->SetMotherClass(nullptr);

		closure_ctor->AddParam(cur_param);
		// 왼쪽값
		VariableNode* lhs = new VariableNode(cur_param->GetName());
		lhs->SetThis(true);
		lhs->SetVarDecl(param_vd);
		lhs->SetDontSpreadV(true);
		// 오른쪽값
		VariableNode* rhs = new VariableNode(cur_param->GetName());
		rhs->SetVarDecl(cur_param);

		AssignNode* an = new AssignNode(lhs, rhs);
		body->AddStmt(new ExprStmtNode(an));
	}
	closure_ctor->SetBody(body);

	// 생성자 설정
	closure_ctor->SetToken(mother_cd->GetToken());
	closure_ctor->SetCtor(true);
	if (mother_cd->GetBaseClass())
		closure_ctor->SetDefaultCtorCall(mother_cd->GetBaseClass()->GetName());

	mother_cd->AddMethod(closure_ctor);
	mother_cd->GetScope()->AddFuncDecl(closure_ctor);

	return closure_ctor;
}

void dumlet::LocalResolver::CaptureVariable(VariableNode* node)
{
	// closure 의 포획변수 처리
	if (!closure_cd_stack_.empty())
	{
		// 포획변수 조건
		// 1. 현재 this 가 아님 (아직 포획변수로 등록되지 않았으므로)
		// 2. closure_cd_stack_.top() 에 멤버 변수가 없음 (아직 포획변수로 등록되지 않았으므로)
		// 3. closure 클래스의 scope 밖에서 검색이 됨. (현재 스코프)
		// 4. 현재 함수의 scope 내에서 검색되면 local 변수이므로 제외.
		if (!node->GetThis())
		{
			ClassDecl* cur_closure = closure_cd_stack_.top();
			VarDecl* closure_field_vd = cur_closure->GetField(node->GetName());
			VarDecl* outside_closure_scope_vd = cur_closure->GetScope()->GetParent()->FindVarDecl(node->GetName());
			VarDecl* local_scope_vd = ss_->Top()->FindVarDeclInRange(node->GetName(), cur_closure->GetScope());

			if (!local_scope_vd)
			{ // local scope 에 있는 변수는 가장 우선적으로 매칭됨
				if (!closure_field_vd && outside_closure_scope_vd)
				{// 포획변수를 복사하여 Closure.0 클래스의 멤버변수로 추가
					if (outside_closure_scope_vd->GetMotherClass() && 
						outside_closure_scope_vd->GetMotherClass()->GetName().find("Closure.") == std::string::npos)
					{
						// 현재 변수가 어떤 클래스의 멤버 변수일 때, 해당클래스의 멤버 함수 내에서 사용되는 멤버 변수이다.
						// 이 때는 부모 클래스 전체를 캡쳐한다.
						ClassDecl* mcd = outside_closure_scope_vd->GetMotherClass();
						VarDecl* captured_vd = new VarDecl(new TypeNode(mcd->GetType()), "this_", nullptr);
						captured_vd->SetIsCaptured(true);
						captured_vd->SetIsCapturedClass(true); // 클래스 전체를 포획할 것을 표시
						cur_closure->AddField(captured_vd);
						cur_closure->GetScope()->AddVarDecl(captured_vd);
						node->SetThis(true);
						node->SetIsCapturedClass(true); // 클래스 멤버변수로 펼칠것을 표시
					}
					else
					{
						VarDecl* captured_vd = static_cast<VarDecl*>(outside_closure_scope_vd->Clone());
						outside_closure_scope_vd->SetIsCaptured(true);
						captured_vd->SetIsCaptured(true);
						cur_closure->AddField(captured_vd);
						cur_closure->GetScope()->AddVarDecl(captured_vd);
						node->SetThis(true);
					}
				}
				else if (closure_field_vd && outside_closure_scope_vd)
				{ // 두번째 등장한 포획변수 처리
					if (outside_closure_scope_vd->GetMotherClass() &&
						outside_closure_scope_vd->GetMotherClass()->GetName().find("Closure.") == std::string::npos)
					{
						node->SetThis(true);
						node->SetIsCapturedClass(true); // 클래스 멤버변수로 펼칠것을 표시
					}
					else
					{
						node->SetThis(true);
					}
				}
			}
		}
	}
}

void dumlet::LocalResolver::CaptureClassForFunc(ClassType* cty, VariableNode* func_name)
{
	if (!closure_cd_stack_.empty())
	{
		ClassDecl* cur_closure = closure_cd_stack_.top();
		VarDecl* captured_vd = new VarDecl(new TypeNode(cty), "this_", nullptr);
		captured_vd->SetIsCaptured(true);
		captured_vd->SetIsCapturedClass(true); // 클래스 전체를 포획할 것을 표시
		func_name->SetThis(true);
		func_name->SetIsCapturedClass(true);
		captured_vd->AddRefNode(func_name);
		cur_closure->AddField(captured_vd);
		cur_closure->GetScope()->AddVarDecl(captured_vd);
	}
}

IfNode* dumlet::LocalResolver::CreateIfNotNullThenDelete(VarDecl* local_vd)
{
	/*
	* 아래 코드 생성
	if (aa != null)
		delete aa;
	*/
	VariableNode* var = new VariableNode(local_vd->GetName());
	var->SetVarDecl(local_vd);
	NullLiteralNode* nulln = new NullLiteralNode();
	BinaryOpNode* cond = new BinaryOpNode(EBinOpKind::eNotEqual, var, nulln);
	BlockNode* then_body = new BlockNode();
	then_body->AddStmt(new DeleteOpNode(static_cast<VariableNode*>(var->Clone())));
	IfNode* ifn = new IfNode(cond, then_body, nullptr);
	return ifn;
}

AssignNode* dumlet::LocalResolver::CreateAssignNull(ExprNode* expr)
{
	// aa = null; 
	AssignNode* assign = new AssignNode(expr, new NullLiteralNode());
	assign->SetToken(expr->GetToken());
	return assign;
}

AssignNode* dumlet::LocalResolver::CreateAssignNull(VarDecl* vd, bool is_this)
{
	VariableNode* var = new VariableNode(vd->GetName());
	var->SetVarDecl(vd);
	var->SetThis(is_this);
	return CreateAssignNull(var);
}

FuncCallNode* dumlet::LocalResolver::CreateIncRefCall(ExprNode* expr)
{
	ExprListNode* eln = new ExprListNode(ExprListNode::EExprListNodeKind::eArguments);
	eln->AddExpr(expr);
	FuncCallNode* fc = new FuncCallNode(new VariableNode("incref"), eln);
	return fc;
}

FuncCallNode* dumlet::LocalResolver::CreateDecRefCall(ExprNode* expr)
{
	ExprListNode* eln = new ExprListNode(ExprListNode::EExprListNodeKind::eArguments);
	eln->AddExpr(expr);
	FuncCallNode* fc = new FuncCallNode(new VariableNode("decref"), eln);
	return fc;
}

FuncCallNode* dumlet::LocalResolver::CreateClearMemCall()
{
	ExprListNode* eln = new ExprListNode(ExprListNode::EExprListNodeKind::eArguments);
	FuncCallNode* fc = new FuncCallNode(new VariableNode("clearmem"), eln);
	return fc;
}

