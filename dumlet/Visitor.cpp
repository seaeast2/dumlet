#include "stdafx.h"

#include "Visitor.h"

dumlet::Visitor::Visitor()
{
	
}

dumlet::Visitor::~Visitor()
{
}

// Decls
std::any dumlet::Visitor::Visit(Decl* node)
{
	node->Accept(this);
	return std::any();
}

std::any dumlet::Visitor::Visit(VarDecl* node) 
{ 
	if (node->GetInitializer())
		Visit(node->GetInitializer());
	return std::any(); 
}

std::any dumlet::Visitor::Visit(FunctionDecl* node)
{ 
	// parameter 순회
	auto& params = node->GetParams();
	for (auto param : params)
	{
		if (param)
			Visit(param);
	}

	// body 순회
	if (node->GetBody())
		Visit(node->GetBody());

	return std::any(); 
}

std::any dumlet::Visitor::Visit(GenericFunctionDecl* node)
{ 
	if (node->GetReturnTypeNode())
		Visit(node->GetReturnTypeNode());
	
	// parameter 순회
	auto& params = node->GetParams();
	for (auto param : params)
	{
		if (param)
			Visit(param);
	}

	// body 순회
	if (node->GetBody())
		Visit(node->GetBody());
	

	return std::any(); 
}

std::any dumlet::Visitor::Visit(EnumDecl* node)
{
	// TODO : Enum Visitor 기본 처리
	return std::any();
}

std::any dumlet::Visitor::Visit(ClassDecl* node)
{ 
	//if (node->GetBaseClass())
	//	Visit(node->GetBaseClass());

	auto fields = node->GetOwnFields();
	for (auto f : fields)
	{
		Visit(f);
	}

	auto methods = node->GetOwnMethods();
	for (auto m : methods)
	{
		Visit(m);
	}

	return std::any(); 
}

std::any dumlet::Visitor::Visit(GenericClassDecl* node)
{
	auto fields = node->GetOwnFields();
	for (auto f : fields)
	{
		Visit(f);
	}

	auto methods = node->GetOwnMethods();
	for (auto m : methods)
	{
		Visit(m);
	}

	return std::any();
}

std::any dumlet::Visitor::Visit(DeclListNode* node)
{ 
	auto& decls = node->GetDecls();
	for (auto decl : decls)
	{
		if (decl)
			Visit(decl);
	}
	return std::any(); 
}

// Exprs
std::any dumlet::Visitor::Visit(ExprNode* node)
{
	node->Accept(this);
	return std::any(); 
}

std::any dumlet::Visitor::Visit(TypeNode* node)
{ 
	return std::any(); 
}

std::any dumlet::Visitor::Visit(AbstractAssignNode* node)
{ 
	return std::any(); 
}

std::any dumlet::Visitor::Visit(AssignNode* node)
{ 
	if (node->GetLHS())
		Visit(node->GetLHS());
	if (node->GetRHS())
		Visit(node->GetRHS());
	return std::any(); 
}
std::any dumlet::Visitor::Visit(OpAssignNode* node)
{ 
	if (node->GetLHS())
		Visit(node->GetLHS());
	if (node->GetRHS())
		Visit(node->GetRHS());
	return std::any(); 
}

//std::any dumlet::Visitor::Visit(AddressNode* node)
//{ 
//#ifdef _DEBUG_PRINT_AST_VISITOR
//	DEBUG_PRINT("Visitor::Visit(AddressNode*)");
//#endif
//	return std::any(); 
//}

std::any dumlet::Visitor::Visit(CastNode* node)
{
	if (node->GetCastType())
		Visit(node->GetCastType());

	if (node->GetExpr())
		Visit(node->GetExpr());
	return std::any(); 
}

std::any dumlet::Visitor::Visit(BinaryOpNode* node)
{ 
	if (node->GetLHS())
		Visit(node->GetLHS());
	if (node->GetRHS())
		Visit(node->GetRHS());
	return std::any(); 
}

//std::any dumlet::Visitor::Visit(LogicalOpNode* node)
//{ 
//#ifdef _DEBUG_PRINT_AST_VISITOR
//	DEBUG_PRINT("Visitor::Visit(LogicalOpNode*)");
//#endif
//	if (node->GetLHS())
//		Visit(node->GetLHS());
//	if (node->GetRHS())
//		Visit(node->GetRHS());
//	return std::any(); 
//}

std::any dumlet::Visitor::Visit(CondExprNode* node)
{ 
	if (node->GetCond())
		Visit(node->GetCond());
	if (node->GetThenExpr())
		Visit(node->GetThenExpr());
	if (node->GetElseExpr())
		Visit(node->GetElseExpr());
	return std::any(); 
}

std::any dumlet::Visitor::Visit(FuncCallNode* node)
{ 
	if (node->GetFuncExpr())
	{
		if (auto* types = node->GetFuncExpr()->GetExplicitTypeArgs())
			Visit(types);
		Visit(node->GetFuncExpr());
	}
	if (node->GetArgs())
		Visit(node->GetArgs());
	return std::any(); 
}

std::any dumlet::Visitor::Visit(LHSNode* node)
{ 
	return std::any(); 
}

std::any dumlet::Visitor::Visit(ArrayRefNode* node)
{ 
	if (node->GetNameExpr())
		Visit(node->GetNameExpr());
	if (node->GetIndexExpr())
		Visit(node->GetIndexExpr());
	return std::any(); 
}

//std::any dumlet::Visitor::Visit(DereferenceNode* node)
//{
//#ifdef _DEBUG_PRINT_AST_VISITOR
//	DEBUG_PRINT("Visitor::Visit(DereferenceNode*)");
//#endif
//	return std::any(); 
//}

std::any dumlet::Visitor::Visit(VariableNode* node) 
{
	return std::any(); 
}

std::any dumlet::Visitor::Visit(MemberRefNode* node)
{ 
	if (node->GetParentExpr())
		Visit(node->GetParentExpr());
	return std::any(); 
}

std::any dumlet::Visitor::Visit(LiteralNode* node)
{
	return std::any(); 
}

std::any dumlet::Visitor::Visit(IntegerLiteralNode* node)
{
	return std::any(); 
}

std::any dumlet::Visitor::Visit(FloatLiteralNode* node)
{
	return std::any(); 
}

std::any dumlet::Visitor::Visit(StringLiteralNode* node)
{
	return std::any(); 
}

std::any dumlet::Visitor::Visit(BoolLiteralNode* node)
{ 
	return std::any(); 
}

std::any dumlet::Visitor::Visit(NullLiteralNode* node)
{
	return std::any(); 
}

std::any dumlet::Visitor::Visit(EnumConstantNode* node)
{ 
	if (node->GetValue())
		Visit(node->GetValue());
	return std::any(); 
}

std::any dumlet::Visitor::Visit(UnaryOpNode* node)
{ 
	if (node->GetExpr())
		Visit(node->GetExpr());
	return std::any(); 
}

std::any dumlet::Visitor::Visit(UnaryArithmeticOpNode* node)
{
	return std::any(); 
}

//std::any dumlet::Visitor::Visit(PrefixOpNode* node)
//{
//#ifdef _DEBUG_PRINT_AST_VISITOR
//	DEBUG_PRINT("Visitor::Visit(PrefixOpNode*)");
//#endif
//	return std::any(); 
//}

std::any dumlet::Visitor::Visit(SuffixOpNode* node)
{ 
	if (node->GetExpr())
		Visit(node->GetExpr());
	return std::any(); 
}

std::any dumlet::Visitor::Visit(NewOpNode* node)
{ 
	if (node->GetTypeExpr())
		Visit(node->GetTypeExpr());
	if (node->GetInitExpr())
		Visit(node->GetInitExpr());
	return std::any(); 
}

std::any dumlet::Visitor::Visit(DeleteOpNode* node)
{ 
	if (node->GetExpr())
		Visit(node->GetExpr());

	// 종료 액션
	auto& f_actions = node->GetFinalizeActions();
	for (auto f_action : f_actions)
	{
		if (f_action)
			Visit(f_action);
	}
	return std::any(); 
}

std::any dumlet::Visitor::Visit(ExprListNode* node)
{ 
	auto& exprs = node->GetExprs();
	for (auto expr : exprs)
	{
		if (expr)
			Visit(expr);
	}
	return std::any(); 
}

std::any dumlet::Visitor::Visit(StmtExprNode* node)
{
	if (node->GetStmt())
		Visit(node->GetStmt());
	return std::any();
}

std::any dumlet::Visitor::Visit(ClosureNode* node)
{
	if (node->GetClosureClassDecl())
		Visit(node->GetClosureClassDecl());
	return std::any();
}

std::any dumlet::Visitor::Visit(AwaitNode* node)
{
    return node->GetExpr()->Accept(this);
}

std::any dumlet::Visitor::Visit(TypeOfNode* node)
{
	Visit(node->GetTypeNode());
	return {};
}

std::any dumlet::Visitor::Visit(IsNode* node)
{
	Visit(node->GetExpr());
	Visit(node->GetTypeNode());
	return std::any();
}




// StmtNode
std::any dumlet::Visitor::Visit(StmtNode* node)
{ 
	node->Accept(this);
	return std::any(); 
}

std::any dumlet::Visitor::Visit(BlockNode* node)
{ 
	auto& vars = node->GetVarDecls();
	for (auto var : vars)
	{
		if (var)
			Visit(var);
	}

	auto& stmts = node->GetStmts();
	for (auto stmt : stmts)
	{
		if (stmt)
			Visit(stmt);
	}

	// 종료 액션
	auto& f_actions = node->GetFinalizeActions();
	for (auto f_action : f_actions)
	{
		if (f_action)
			Visit(f_action);
	}

	return std::any(); 
}

std::any dumlet::Visitor::Visit(SwitchNode* node)
{ 
	if (node->GetCond())
		Visit(node->GetCond());

	auto& cases = node->GetCases();
	for (auto cse : cases)
	{
		if (cse)
			Visit(cse);
	}
	if (node->GetDefaultCase())
		Visit(node->GetDefaultCase());
	return std::any(); 
}

std::any dumlet::Visitor::Visit(CaseNode* node)
{ 
	auto& labels = node->GetLabels();
	for (auto label : labels)
	{
		if (label)
			Visit(label);
	}

	auto& vars = node->GetVarDecls();
	for (auto var : vars)
	{
		if (var)
			Visit(var);
	}

	auto& stmts = node->GetStmts();
	for (auto stmt : stmts)
	{
		if (stmt)
			Visit(stmt);
	}
	for (auto action : node->GetFinalizeActions())
		Visit(action);

	return std::any(); 
}

std::any dumlet::Visitor::Visit(BreakNode* node)
{
	// 종료 액션
	auto& f_actions = node->GetFinalizeActions();
	for (auto f_action : f_actions)
	{
		if (f_action)
			Visit(f_action);
	}
	return std::any(); 
}

std::any dumlet::Visitor::Visit(ContinueNode* node)
{
	// 종료 액션
	auto& f_actions = node->GetFinalizeActions();
	for (auto f_action : f_actions)
	{
		if (f_action)
			Visit(f_action);
	}
	return std::any(); 
}

std::any dumlet::Visitor::Visit(ExprStmtNode* node)
{ 
	if (node->GetExpr())
		Visit(node->GetExpr());
	return std::any(); 
}

std::any dumlet::Visitor::Visit(ForNode* node)
{ 
	if (!node->GetInitVarDecls().empty())
	{
		for (auto init_vd : node->GetInitVarDecls())
			Visit(init_vd);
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
	for (auto action : node->GetFinalizeActions())
		Visit(action);

	return std::any(); 
}

std::any dumlet::Visitor::Visit(GotoNode* node)
{
	return std::any(); 
}

std::any dumlet::Visitor::Visit(IfNode* node)
{ 
	if (node->GetCond())
		Visit(node->GetCond());
	if (node->GetThenBody())
		Visit(node->GetThenBody());
	if (node->GetElseBody())
		Visit(node->GetElseBody());
	return std::any(); 
}

std::any dumlet::Visitor::Visit(LabelNode* node)
{ 
	if (node->GetExprName())
		Visit(node->GetExprName());
	if (node->GetStmt())
		Visit(node->GetStmt());
	return std::any(); 
}

std::any dumlet::Visitor::Visit(ReturnNode* node)
{ 
	if (node->GetExpr())
		Visit(node->GetExpr());
	// 종료 액션
	auto& f_actions = node->GetFinalizeActions();
	for (auto f_action : f_actions)
	{
		if (f_action)
			Visit(f_action);
	}
	return std::any(); 
}

std::any dumlet::Visitor::Visit(WhileNode* node)
{ 
	if (node->GetCond())
		Visit(node->GetCond());
	if (node->GetBody())
		Visit(node->GetBody());
	return std::any(); 
}

std::any dumlet::Visitor::Visit(DoWhileNode* node)
{ 
	if (node->GetBody())
		Visit(node->GetBody());
	if (node->GetCond())
		Visit(node->GetCond());
	return std::any(); 
}

std::any dumlet::Visitor::Visit(StmtListNode* node)
{ 
	auto& stmts = node->GetStmts();
	for (auto stmt : stmts)
	{
		if (stmt)
			Visit(stmt);
	}
	return std::any(); 
}
