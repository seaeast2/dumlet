#include "stdafx.h"
#include "ASTContext.h"
#include "Sema.h"

#include "ClosureResolver.h"


using namespace dumlet;

dumlet::ClosureResolver::ClosureResolver(Sema* sema)
{
	sema_ = sema;
	closure_count_ = 0;
}

dumlet::ClosureResolver::~ClosureResolver()
{
}

bool dumlet::ClosureResolver::Resolve()
{
	auto& gvars = sema_->context_->GetVarDecls();
	auto& gfunc = sema_->context_->GetFuncDecls();
	auto& clsss = sema_->context_->GetClassDecls();

	try
	{
		for (auto gvar : gvars)// 전역 변수
			gvar->Accept(this);
		
		for (auto func : gfunc)
			func->Accept(this); // 함수 지역변수 해결

		/*
		* vector 순회 중간에 원소가 삽입되면 반복자가 무효화 될 수 있기 때문에
		* index 기반 순회로 한다.
		*/
		for (int i = 0; i < clsss.size(); i++)
		{
			clsss[i]->Accept(this);
		}
	}
	catch (DumletException& e)
	{
		e.Report();
		return false;
	}
	return true;
}

std::any dumlet::ClosureResolver::Visit(VarDecl* node)
{
    if (node->IsCaptured() && node->GetType()->IsTaskTy())
        throw DumletSemaException(node->GetToken(), "ASYNC_LIFETIME: pass Task as an explicit parameter");
	// TODO : 캡쳐 표시 변수의 타입이 int, float, bool, string 일 경우 타입을 Int, Float, Bool, String 로 변경
	if (node->IsCaptured() && !node->IsCapturedClass())
	{ // primitive type 포획의 경우
		ClassType* boxing_ty = nullptr;

		bool boxing = false;
		// 캡쳐변수의 타입을 Boxing 클래스로 변경
		if (node->GetType()->IsBoolTy())
		{
			boxing_ty = sema_->context_->FindClassType("Bool");
			if (!boxing_ty)
			{
				std::string err = "의미해석 오류 : bool 타입의 박싱클래스인 Bool 클래스가 정의되지 않았습니다.";
				throw DumletException(cur_fd_stack_.top()->source_file(), node->GetToken(), err);
			}
			node->SetType(boxing_ty);
			boxing = true;
		}
		else if (node->GetType()->IsIntTy())
		{
			boxing_ty = sema_->context_->FindClassType("Int");
			if (!boxing_ty)
			{
				std::string err = "의미해석 오류 : int 타입의 박싱클래스인 Int 클래스가 정의되지 않았습니다.";
				throw DumletException(cur_fd_stack_.top()->source_file(), node->GetToken(), err);
			}
			node->SetType(boxing_ty);
			boxing = true;
		}
		else if (node->GetType()->IsFloatTy())
		{
			boxing_ty = sema_->context_->FindClassType("Float");
			if (!boxing_ty)
			{
				std::string err = "의미해석 오류 : float 타입의 박싱클래스인 Float 클래스가 정의되지 않았습니다.";
				throw DumletException(cur_fd_stack_.top()->source_file(), node->GetToken(), err);
			}
			node->SetType(boxing_ty);
			boxing = true;
		}
		else if (node->GetType()->IsStringTy())
		{
			node->capturedStringBox = true;
			boxing_ty = sema_->context_->FindClassType("String");
			if (!boxing_ty)
			{
				std::string err = "capturing a string requires import boxing";
				throw DumletException(cur_fd_stack_.top()->source_file(), node->GetToken(), err);
			}
			node->SetType(boxing_ty);
			boxing = true;
		}

		// 캡쳐 변수의 참조 노드를 변경
		/*
		int a;

		// 기존
		a = 99;
		- VariableNode : a

		// 변경
		a.v_ = 99;
		- MemberRefNode : .v_  
			ㄴ VariableNode : a

		// 기존
		class BB {
			int c;
		}

		BB bb = new BB();
		bb.c = 88;
		- MemberRefNode : .c	
			ㄴ VariableNode : bb

		// 변경
		bb.c.v_ = 88;
		- MemberRefNode : .v_
			ㄴ MemberRefNode : .c
				ㄴ VariableNode : bb
		*/

		if (boxing)
		{
			for (auto ref_node : node->GetRefNodes())
			{
				if (ref_node->GetNodeKind() == EAstNodeKind::eVariableNode)
				{
					VariableNode* origin = static_cast<VariableNode*>(ref_node);
					if (!origin->GetDontSpreadV())
					{ // 펼치기 옵션이 없을 때만 펼친다.
						ASTNode* parent = origin->GetParentNode();
						MemberRefNode* dot_v_ = new MemberRefNode(origin, "v_"); // a.v_ 생성

						// dot_v_ 에 대한 Local Resolve 를 수동으로 실행
						ClassDecl* boxing_cd = boxing_ty->GetClassDecl();
						VarDecl* v_vd = boxing_cd->GetField("v_");
						dot_v_->SetVarDecl(v_vd);

						ReplaceChild(parent, origin, dot_v_);
					}
				}
				else
					assert(0 && "invalid ref node");
			}

			if (!cur_fd_stack_.empty())
			{
				// A boxed local lives in the same scope as its source declaration.
				// Allocate a fresh box on each entry into a loop body.
				auto* init = CreateBoxingClassAssignNode(boxing_ty, node);
				init->SetDoArc(sema_->context_->arc_enabled());
				auto* parent = node->GetParentNode();
				if (!sema_->context_->arc_enabled())
					cur_fd_stack_.top()->PushFrontStmt(new ExprStmtNode(init));
				else if (auto* loop = dynamic_cast<ForNode*>(parent))
					loop->GetInitExprs().insert(loop->GetInitExprs().begin(), init);
				else if (auto* group = dynamic_cast<CaseNode*>(parent))
					group->GetStmts().insert(group->GetStmts().begin(), new ExprStmtNode(init));
				else if (auto* block = dynamic_cast<BlockNode*>(parent))
					block->PushFrontStmt(new ExprStmtNode(init));
				else
					cur_fd_stack_.top()->PushFrontStmt(new ExprStmtNode(init));
			}
		}
	}
	else if (node->IsCaptured() && node->IsCapturedClass())
	{ // Class 통채로 포획되었을 경우
		for (auto ref_node : node->GetRefNodes())
		{
			if (ref_node->GetNodeKind() == EAstNodeKind::eVariableNode)
			{
				VariableNode* origin = static_cast<VariableNode*>(ref_node);
				if (!origin->IsCapturedClass())
					continue;
					//assert(0 && "invalid ref node. captured class needed.");

				// bb2.b;               =======>    this_.bb2.b; 로 변환
				// MemberRefNode : .b				MemberRefNode : .b
				//     ㄴ VariableNode : bb2			ㄴ MemberRefNode : .bb2
				//											   ㄴ VariableNode : this_
				ASTNode* parent = origin->GetParentNode();

				// .bb2 생성
				MemberRefNode* dot_origin = new MemberRefNode(origin, origin->GetName());
				dot_origin->SetVarDecl(origin->GetVarDecl());
				if (origin->IsFuncCall())
					dot_origin->SetFuncCall(true); // 함수 호출이면 표시
				
				// bb2 => this_ 로 변경
				origin->SetName("this_"); 
				ClassDecl* mcd = node->GetMotherClass();
				VarDecl* this_vd = mcd->GetField("this_");
				origin->ResetVarDecl();
				origin->SetVarDecl(this_vd);

				// this_.bb2 로 설정
				dot_origin->SetParentExpr(origin);

				// this_.bb2.b 로 변경
				ReplaceChild(parent, origin, dot_origin);
			}
			else
				assert(0 && "invalid ref node");
		}
	}

	return std::any();
}

std::any dumlet::ClosureResolver::Visit(FunctionDecl* node)
{
	// Keep the original primitive calling convention. Existing references bind
	// to a local box and the incoming parameter initializes its value.
	if (auto* body = node->GetBody())
	{
		for (auto& param : node->GetParams())
		{
			if (!param->IsCaptured() || !param->GetType()->IsPrimitiveTy() ||
                (!sema_->context_->arc_enabled() && !param->GetType()->IsStringTy()))
				continue;

			auto* local = param;
			param = static_cast<VarDecl*>(local->Clone());
			param->SetParentNode(node);
			param->SetName(local->GetName() + ".input");
			local->SetParam(false);
			body->AddVarDecl(local);

			auto* lhs = new VariableNode(local->GetName());
			lhs->SetVarDecl(local);
			local->AddRefNode(lhs);
			auto* rhs = new VariableNode(param->GetName());
			rhs->SetVarDecl(param);
			body->PushFrontStmt(new ExprStmtNode(new AssignNode(lhs, rhs)));
		}
	}

	cur_fd_stack_.push(node);
	Visitor::Visit(node);
	cur_fd_stack_.pop();
	return std::any();
}

std::any dumlet::ClosureResolver::Visit(ClassDecl* node)
{
	if (node->GetName().find("Closure.") != std::string::npos)
	{ // 클로저 클래스의 생성자가 primitive type 을 인자로 가지고 있을 경우 boxing 타입으로 변경
		for (auto m : node->GetOwnMethods())
		{
			if (m->IsCtor() && m->GetParams().size() > 1)
			{
				auto params = m->GetParams();
				for (auto param : params)
				{
					Type* boxing_ty = param->GetType();
					if (param->GetType()->IsIntTy())
						boxing_ty = sema_->context_->FindClassType("Int");
					else if (param->GetType()->IsFloatTy())
						boxing_ty = sema_->context_->FindClassType("Float");
					else if (param->GetType()->IsBoolTy())
						boxing_ty = sema_->context_->FindClassType("Bool");
					else if (param->GetType()->IsStringTy())
						boxing_ty = sema_->context_->FindClassType("String");
					param->SetType(boxing_ty);
				}
			}
		}
	}
	Visitor::Visit(node);
	return std::any();
}

std::any dumlet::ClosureResolver::Visit(FuncCallNode* node)
{
	Visitor::Visit(node);
	// Closure 변수 일 경우 변환.
	//	ex) hello(); => hello.func();
	if (node->GetClosureVarDecl())
	{
		/*
		* 변환 전
		FuncCallNode : ()
			VariableNode : hello

		* 변환 후
		FuncCallNode : ()
			MemberRefNode : .func
				VariableNode : hello
		*/
		MemberRefNode* closure_func = new MemberRefNode(node->GetFuncExpr(), "func");
		closure_func->SetChildExpr(node);
		closure_func->SetFuncCall(true);
		node->SetFuncExpr(closure_func);
	}
	return std::any();
}

std::any dumlet::ClosureResolver::Visit(ClosureNode* node)
{
//	/*closure_cd_stack_.push(node->GetClosureClassDecl());
//	if (node->GetClosureClassDecl())
//		Visit(node->GetClosureClassDecl());
//	closure_cd_stack_.pop();*/
//
//	/*if (node->GetNewClosureExpr())
//		Visit(node->GetNewClosureExpr());*/
	return std::any();
}

void dumlet::ClosureResolver::ReplaceChild(ASTNode* parent, LHSNode* from, LHSNode* to)
{
	// TODO : ReplaceChild. 노드의 자식들을 검색해서 변경
	switch (parent->GetNodeKind())
	{
	case EAstNodeKind::eMemberRefNode:
	{
		MemberRefNode* mn = static_cast<MemberRefNode*>(parent);
		if (mn->GetParentExpr() == from)
			mn->SetParentExpr(to);
		if (mn->GetChildExpr() == from)
			mn->SetChildExpr(to);
	}
	break;

	case EAstNodeKind::eFuncCallNode:
	{
		FuncCallNode* fc = static_cast<FuncCallNode*>(parent);
		if (fc->GetFuncExpr() == from)
			fc->SetFuncExpr(to);

		std::vector<ExprNode*>& args = fc->GetArgs()->GetExprs();
		for (int i = 0; i < args.size(); i++)
			if (args[i] == from)
				args[i] = to;
	}
	break;

	case EAstNodeKind::eReturnNode:
	{
		auto* ret = static_cast<ReturnNode*>(parent);
		if (ret->GetExpr() == from)
			ret->SetExpr(to);
	}
	break;

	case EAstNodeKind::eOpAssignNode:
    {
        auto* op = static_cast<OpAssignNode*>(parent);
        if (op->GetLHS() == from) op->SetLHS(to);
        if (op->GetRHS() == from) op->SetRHS(to);
        break;
    }
    case EAstNodeKind::eArrayRefNode:
    {
        auto* ref = static_cast<ArrayRefNode*>(parent);
        if (ref->GetNameExpr() == from) ref->SetNameExpr(to);
        if (ref->GetIndexExpr() == from) ref->SetIndexExpr(to);
        break;
    }
    case EAstNodeKind::eCondExprNode:
    {
        auto* cond = static_cast<CondExprNode*>(parent);
        if (cond->GetCond() == from) cond->SetCond(to);
        if (cond->GetThenExpr() == from) cond->SetThenExpr(to);
        if (cond->GetElseExpr() == from) cond->SetElseExpr(to);
        break;
    }
    case EAstNodeKind::eCastNode:
        static_cast<CastNode*>(parent)->SetExpr(to);
        break;
    case EAstNodeKind::eUnaryOpNode:
        static_cast<UnaryOpNode*>(parent)->SetExpr(to);
        break;
    case EAstNodeKind::eAssignNode:
	{
		AssignNode* an = static_cast<AssignNode*>(parent);
		if (an->GetLHS() == from)
			an->SetLHS(to);
		if (an->GetRHS() == from)
			an->SetRHS(to);
	}
	break;

	case EAstNodeKind::eExprListNode:
	{
		ExprListNode* en = static_cast<ExprListNode*>(parent);
		std::vector<ExprNode*>& exprs = en->GetExprs();
		for (int i = 0; i < exprs.size(); i++)
		{
			if (exprs[i] == from)
				exprs[i] = to;
		}
	}
	break;

	case EAstNodeKind::eSuffixOpNode:
	{
		SuffixOpNode* sn = static_cast<SuffixOpNode*>(parent);
		if (sn->GetExpr() == from)
			sn->SetExpr(to);
	}
	break;

	case EAstNodeKind::eIsNode:
		static_cast<IsNode*>(parent)->SetExpr(to);
		break;
	case EAstNodeKind::eBinaryOpNode:
	{
		BinaryOpNode* bn = static_cast<BinaryOpNode*>(parent);
		if (bn->GetLHS() == from)
			bn->SetLHS(to);
		if (bn->GetRHS() == from)
			bn->SetRHS(to);
	}
	break;

	default:
		assert(0 && "invalid child");
		break;
	}
}

AssignNode* dumlet::ClosureResolver::CreateBoxingClassAssignNode(Type* boxing_ty, VarDecl* vd)
{
	ExprListNode* args = new ExprListNode(ExprListNode::EExprListNodeKind::eArguments);
	NewOpNode* rhs_new_op = new NewOpNode(new TypeNode(boxing_ty), args);
	VariableNode* lhs = new VariableNode(vd->GetName());
	lhs->SetVarDecl(vd);
	return new AssignNode(lhs, rhs_new_op);
}
