#include "stdafx.h"
#include "Scope.h"


using namespace dumlet;


//== utility functions ========================================================

std::string BinOpToStr(EBinOpKind op)
{
	switch (op)
	{
	case EBinOpKind::ePlus:			// +
		return "+";
	case EBinOpKind::eMinus:		// -
		return "-";
	case EBinOpKind::eMul:			// *
		return "*";
	case EBinOpKind::eDiv:			// /
		return "/";
	case EBinOpKind::eMod:			// %
		return "%";
	case EBinOpKind::eLogicalAnd:	// &&
		return "&&";
	case EBinOpKind::eLogicalOr:	// ||
		return "||";
	case EBinOpKind::eLogicalNot:	// ! => unary operation
		return "!";
	case EBinOpKind::eBitAnd:		// &
		return "&";
	case EBinOpKind::eBitOr:		// |
		return "|";
	case EBinOpKind::eBitXor:		// ^
		return "^";
	case EBinOpKind::eBitNot:		// ~
		return "~";
	case EBinOpKind::eBitLShift:	// <<
		return "<<";
	case EBinOpKind::eBitRShift:	// >>
		return ">>";
	case EBinOpKind::eUnaryAdd:		// ++
		return "++";
	case EBinOpKind::eUnarySub:		// --
		return "--";
	case EBinOpKind::eAssign:		// =
		return "=";
	case EBinOpKind::ePlusAssign:	// +=
		return "+=";
	case EBinOpKind::eMinusAssign:	// -=
		return "-=";
	case EBinOpKind::eMulAssign:	// *=
		return "*=";
	case EBinOpKind::eDivAssign:	// /=
		return "/=";
	case EBinOpKind::eModAssign:	// %=
		return "%=";
	case EBinOpKind::eBitAndAssign:	// &=
		return "&=";
	case EBinOpKind::eBitOrAssign:	// |=
		return "|=";
	case EBinOpKind::eBitXorAssign:	// ^=
		return "^=";
	case EBinOpKind::eBitLShiftAssign: // <<=
		return "<<=";
	case EBinOpKind::eBitRShiftAssign: // >>=
		return ">>=";
	case EBinOpKind::eEqual:		// ==
		return "==";
	case EBinOpKind::eNotEqual:		// !=
		return "!=";
	case EBinOpKind::eCondExpr:		// ?:
		return "%s ? %s : %s";
	case EBinOpKind::eGT:			// >
		return ">";
	case EBinOpKind::eLT:			// <
		return "<";
	case EBinOpKind::eGE:			// >=
		return ">=";
	case EBinOpKind::eLE:			// <=
		return "<=";
	default:
		return "invalid operator";
	}
}

// "a, b, c" : 형태로 출력
//std::string VecExprsToCommaStr(std::vector<ExprNode*>& v)
//{
//	std::string outstr;
//	auto v_itr = v.begin();
//	for (; v_itr != v.end();)
//	{
//		outstr += (*v_itr)->toString();
//		v_itr++;
//		if (v_itr != v.end())
//			outstr += ",";
//	}
//	
//	return outstr;
//}

//== TypeNode =================================================================

TypeNode::TypeNode(Type* type)
{
	kind_ = EAstNodeKind::eTypeNode;
	type_ = type;
}

int dumlet::TypeNode::GetSize()
{
	if (type_)
		return type_->GetSize();

	assert(0 && "invalid TypeNode");
	return 0;
}

std::string dumlet::TypeNode::toString()
{
	std::ostringstream o;
	o << type_->toString();

	return o.str();
}

ASTNode* dumlet::TypeNode::Clone()
{
	TypeNode* new_tn = new TypeNode(*this);
	if (type_)
	{
		if (type_->IsGenericTy())
		{
			GenericType* gty = static_cast<GenericType*>(type_);
			GenericType* cloned_gty = gty->Clone();
			new_tn->SetType(cloned_gty);
		}

		// 배열의 base type 이 GenericType 일 경우
		if (type_->IsArrayTy())
		{
			ArrayType* arr = static_cast<ArrayType*>(type_);
			if (arr->GetBaseTy()->IsGenericTy())
			{
				ArrayType* cloned_arr = arr->CloneGenericTy();
				
				new_tn->SetType(cloned_arr);
			}
		}
	}
	return new_tn;
}

bool dumlet::TypeNode::operator==(const TypeNode& other) const
{
	if (!type_)
		return false;

	return *type_ == *other.type_;
}

bool dumlet::TypeNode::operator!=(const TypeNode& other) const
{
	return !(*this == other);
}

//== AssignNodes ==============================================================

dumlet::AssignNode::AssignNode(ExprNode* lhs, ExprNode* rhs)
{
	kind_ = EAstNodeKind::eAssignNode;
	if (lhs)
		lhs->SetParentNode(this);
	lhs_ = lhs;

	if (rhs)
		rhs->SetParentNode(this);
	rhs_ = rhs;

	do_arc_ = false;
}

void dumlet::AssignNode::SetLHS(ExprNode* lhs) 
{ 
	if (lhs)
		lhs->SetParentNode(this);
	lhs_ = lhs; 
}
ExprNode* dumlet::AssignNode::GetLHS() { return lhs_; }
void dumlet::AssignNode::SetRHS(ExprNode* rhs) 
{ 
	if (rhs)
		rhs->SetParentNode(this);
	rhs_ = rhs; 
}
ExprNode* dumlet::AssignNode::GetRHS() { return rhs_; }

void dumlet::AssignNode::SetDoArc(bool arc)
{
	do_arc_ = arc;
}

bool dumlet::AssignNode::DoArc()
{
	return do_arc_;
}

std::string dumlet::AssignNode::toString()
{
	std::ostringstream o;

	o << INDENT_PRINT();

	// lhs 가 VarDecl 일 경우
	if (lhs_->GetNodeKind() == EAstNodeKind::eStmtExprNode)
	{
		o << "=";
		INDENT_TMPRESET();
		o << rhs_->toString();
		INDENT_RESTORE();
		return o.str();
	}

	o << lhs_->toString() << "=";
	INDENT_TMPRESET();
	o << rhs_->toString();
	INDENT_RESTORE();
	return o.str();
}

ASTNode* dumlet::AssignNode::Clone()
{
	AssignNode* new_an = new AssignNode(*this);

	ExprNode* new_lhs = static_cast<ExprNode*>(lhs_->Clone());
	ExprNode* new_rhs = static_cast<ExprNode*>(rhs_->Clone());

	new_an->SetLHS(new_lhs);
	new_an->SetRHS(new_rhs);

	return new_an;
}
//== OpAssignNode ==============================================================
dumlet::OpAssignNode::OpAssignNode(EBinOpKind op, ExprNode* lhs, ExprNode* rhs)
{
	kind_ = EAstNodeKind::eOpAssignNode;
	op_ = op;
	if (lhs)
		lhs->SetParentNode(this);
	lhs_ = lhs;

	if (rhs)
		rhs->SetParentNode(this);
	rhs_ = rhs;
}

void dumlet::OpAssignNode::SetOp(EBinOpKind op) { op_ = op; }
EBinOpKind dumlet::OpAssignNode::GetOp() { return op_; }
void dumlet::OpAssignNode::SetLHS(ExprNode* lhs) 
{ 
	if (lhs)
		lhs->SetParentNode(this);
	lhs_ = lhs; 
}
ExprNode* dumlet::OpAssignNode::GetLHS() { return lhs_; }
void dumlet::OpAssignNode::SetRHS(ExprNode* rhs) 
{ 
	if (rhs)
		rhs->SetParentNode(this);
	rhs_ = rhs; 
}
ExprNode* dumlet::OpAssignNode::GetRHS() { return rhs_; }

std::string dumlet::OpAssignNode::toString()
{
	std::ostringstream o;

	if (lhs_->GetNodeKind() == EAstNodeKind::eVarDecl)
	{
		o << BinOpToStr(op_) << rhs_->toString();
		return o.str();
	}

	o << lhs_->toString() << BinOpToStr(op_) << rhs_->toString();

	return o.str();
}

ASTNode* dumlet::OpAssignNode::Clone()
{
	OpAssignNode* new_osn = new OpAssignNode(*this);
	ExprNode* new_lhs = static_cast<ExprNode*>(lhs_->Clone());
	ExprNode* new_rhs = static_cast<ExprNode*>(rhs_->Clone());
	
	new_osn->SetLHS(new_lhs);
	new_osn->SetRHS(new_rhs);

	return new_osn;
}

//== CastNode =================================================================

CastNode::CastNode(TypeNode* cast_type, ExprNode* expr)
{
	kind_ = EAstNodeKind::eCastNode;
	if (cast_type)
		cast_type->SetParentNode(this);
	cast_type_ = cast_type;

	if (expr)
		expr->SetParentNode(this);
	expr_ = expr;
}

void dumlet::CastNode::SetCastType(TypeNode* cast_type) 
{ 
	if (cast_type)
		cast_type->SetParentNode(this);
	cast_type_ = cast_type; 
}
TypeNode* dumlet::CastNode::GetCastType() { return cast_type_; }

void dumlet::CastNode::SetExpr(ExprNode* expr) 
{ 
	if (expr)
		expr->SetParentNode(this);
	expr_ = expr; 
}
ExprNode* dumlet::CastNode::GetExpr() { return expr_; }

std::string dumlet::CastNode::toString()
{
	std::ostringstream o;
	o << "(" << cast_type_->toString() << ")" << expr_->toString();
	return o.str();
}

ASTNode* dumlet::CastNode::Clone()
{
	CastNode* new_cn = new CastNode(*this);
	TypeNode* new_tn = static_cast<TypeNode*>(cast_type_->Clone());
	ExprNode* new_expr = static_cast<ExprNode*>(expr_->Clone());

	new_cn->SetCastType(new_tn);
	new_cn->SetExpr(new_expr);

	return new_cn;
}


//== BinaryOpNode =============================================================
BinaryOpNode::BinaryOpNode()
{
	kind_ = EAstNodeKind::eBinaryOpNode;
	op_ = EBinOpKind::eNone;
	lhs_ = nullptr;
	rhs_ = nullptr;
	//type_ = nullptr;
}

dumlet::BinaryOpNode::BinaryOpNode(EBinOpKind op, ExprNode* lhs, ExprNode* rhs)
{
	kind_ = EAstNodeKind::eBinaryOpNode;
	op_ = op;
	if (lhs)
		lhs->SetParentNode(this);
	lhs_ = lhs;

	if (rhs)
		rhs->SetParentNode(this);
	rhs_ = rhs;
}

void dumlet::BinaryOpNode::SetOp(EBinOpKind op) { op_ = op; }
EBinOpKind dumlet::BinaryOpNode::GetOp() { return op_; }
void dumlet::BinaryOpNode::SetLHS(ExprNode* lhs) 
{ 
	if (lhs)
		lhs->SetParentNode(this);
	lhs_ = lhs; 
}
ExprNode* dumlet::BinaryOpNode::GetLHS() { return lhs_; }
void dumlet::BinaryOpNode::SetRHS(ExprNode* rhs) 
{ 
	if (rhs)
		rhs->SetParentNode(this);
	rhs_ = rhs; 
}
ExprNode* dumlet::BinaryOpNode::GetRHS() { return rhs_; }

std::string dumlet::BinaryOpNode::toString()
{
	std::ostringstream o;

	if (op_ == EBinOpKind::eCondExpr)
		assert(0 && "삼항연산자 출력은 CondExpr 에서 해야 함.");

	o << lhs_->toString() << BinOpToStr(op_) << rhs_->toString();

	return o.str();
}

ASTNode* dumlet::BinaryOpNode::Clone()
{
	BinaryOpNode* new_bon = new BinaryOpNode(*this);
	ExprNode* new_lhs = static_cast<ExprNode*>(lhs_->Clone());
	ExprNode* new_rhs = static_cast<ExprNode*>(rhs_->Clone());
	new_bon->SetLHS(new_lhs);
	new_bon->SetRHS(new_rhs);

	return new_bon;
}

//== LogicalOpNode ============================================================
//LogicalOpNode::LogicalOpNode()
//{
//	kind_ = EAstNodeKind::eBinaryOpNode;
//	op_ = EBinOpKind::eNone;
//	lhs_ = nullptr;
//	rhs_ = nullptr;
//	//type_ = nullptr;
//}

//== CondExprNode =============================================================
dumlet::CondExprNode::CondExprNode(ExprNode* cond, ExprNode* then_expr, ExprNode* else_expr)
{
	kind_ = EAstNodeKind::eCondExprNode;
	if (cond)
		cond->SetParentNode(this);
	cond_ = cond;

	if (then_expr)
		then_expr->SetParentNode(this);
	then_expr_ = then_expr;

	if (else_expr)
		else_expr->SetParentNode(this);
	else_expr_ = else_expr;
}

void dumlet::CondExprNode::SetCond(ExprNode* cond) 
{ 
	if (cond)
		cond->SetParentNode(this);
	cond_ = cond; 
}
ExprNode* dumlet::CondExprNode::GetCond() { return cond_; }

void dumlet::CondExprNode::SetThenExpr(ExprNode* then_expr)
{
	if (then_expr)
		then_expr->SetParentNode(this);
	then_expr_ = then_expr; 
}
ExprNode* dumlet::CondExprNode::GetThenExpr() { return then_expr_; }

void dumlet::CondExprNode::SetElseExpr(ExprNode* else_expr) 
{ 
	if (else_expr)
		else_expr->SetParentNode(this);
	else_expr_ = else_expr; 
}
ExprNode* dumlet::CondExprNode::GetElseExpr() { return else_expr_; }

std::string dumlet::CondExprNode::toString()
{
	std::ostringstream o;

	o << cond_->toString() << "?" << then_expr_->toString() << ":" << else_expr_->toString();

	return o.str();
}

ASTNode* dumlet::CondExprNode::Clone()
{
	CondExprNode* new_cen = new CondExprNode(*this);
	ExprNode* new_cond = static_cast<ExprNode*>(cond_->Clone());
	ExprNode* new_then_expr = static_cast<ExprNode*>(then_expr_->Clone());
	ExprNode* new_else_expr = static_cast<ExprNode*>(else_expr_->Clone());
	new_cen->SetCond(new_cond);
	new_cen->SetThenExpr(new_then_expr);
	new_cen->SetElseExpr(new_else_expr);

	return new_cen;
}

//== FuncCallNode =============================================================
dumlet::FuncCallNode::FuncCallNode(ExprNode* func_expr, ExprListNode* args)
{
	kind_ = EAstNodeKind::eFuncCallNode;
	if (func_expr)
		func_expr->SetParentNode(this);
	func_expr_ = func_expr;

	if (args)
		args->SetParentNode(this);
	else
		assert(0 && "args can't be null");
	auto& exprs = args->GetExprs();
	for (auto expr : exprs)
	{
		if (expr)
			expr->SetParentNode(this);
	}
	args_ = args;

	func_decl_ = nullptr;
	closure_ = nullptr;
}

void dumlet::FuncCallNode::SetFuncExpr(ExprNode* func_expr) 
{ 
	if (func_expr)
		func_expr->SetParentNode(this);
	func_expr_ = func_expr; 
}
ExprNode* dumlet::FuncCallNode::GetFuncExpr() { return func_expr_; }

void dumlet::FuncCallNode::SetArgs(ExprListNode* args) 
{ 
	if (args)
		args->SetParentNode(this);
	auto& exprs = args->GetExprs();
	for (auto expr : exprs)
	{
		if (expr)
			expr->SetParentNode(this);
	}
	args_ = args; 
}
ExprListNode* dumlet::FuncCallNode::GetArgs() { return args_; }

void dumlet::FuncCallNode::AddArg(ExprNode* arg)
{
	if (arg)
		arg->SetParentNode(this);
	args_->AddExpr(arg);
	//args_.push_back(arg);
}
ExprNode* dumlet::FuncCallNode::GetArg(int index)
{
	if (args_->IsEmpty())
		return nullptr;
	if (index < 0 || args_->Size() <= index)
		return nullptr;

	return (*args_)[index];
}

void dumlet::FuncCallNode::SetFuncDecl(FunctionDecl* fd)
{
	func_decl_ = fd;
}

FunctionDecl* dumlet::FuncCallNode::GetFuncDecl()
{
	return func_decl_;
}

void dumlet::FuncCallNode::SetClosureVarDecl(VarDecl* vd)
{
	closure_ = vd;
}

VarDecl* dumlet::FuncCallNode::GetClosureVarDecl()
{
	return closure_;
}

std::string dumlet::FuncCallNode::toString()
{
	std::ostringstream o;
	o << INDENT_PRINT();
	o << func_expr_->toString();
	
	o << "(";
	//o << VecExprsToCommaStr(args_->GetExprs());
	o << VecToCommaStr(args_->GetExprs());
	o << ")";

	return o.str();
}

ASTNode* dumlet::FuncCallNode::Clone()
{
	FuncCallNode* new_fcn = new FuncCallNode(*this);
	ExprNode* new_func_expr = static_cast<ExprNode*>(func_expr_->Clone());
	ExprListNode* new_args = static_cast<ExprListNode*>(args_->Clone());
	new_fcn->SetFuncExpr(new_func_expr);
	if (new_func_expr->GetNodeKind() == EAstNodeKind::eMemberRefNode)
		static_cast<MemberRefNode*>(new_func_expr)->SetChildExpr(new_fcn);
	new_fcn->SetArgs(new_args);

	return new_fcn;
}

//== LHSNode =============================================================
dumlet::LHSNode::LHSNode()
{
	kind_ = EAstNodeKind::eLHSNode;
	var_decl_ = nullptr;
	enum_decl_ = nullptr;
	func_call_ = false;
}

void dumlet::LHSNode::SetName(std::string name) 
{ 
	name_ = name; 
}

std::string dumlet::LHSNode::GetName() 
{ 
	return name_;
}

void dumlet::LHSNode::SetVarDecl(VarDecl* vd)
{
	if (!var_decl_)
		var_decl_ = vd;
	else
		assert(0 && "invalid VarDecl assignment.");
}
void dumlet::LHSNode::ResetVarDecl()
{
	var_decl_ = nullptr;
}
VarDecl* dumlet::LHSNode::GetVarDecl() 
{ 
	return var_decl_; 
}

void dumlet::LHSNode::SetEnumDecl(EnumDecl* ed)
{
	enum_decl_ = ed;
}

EnumDecl* dumlet::LHSNode::GetEnumDecl()
{
	return enum_decl_;
}

void dumlet::LHSNode::SetFuncCall(bool fc)
{
	func_call_ = fc;
}

bool dumlet::LHSNode::IsFuncCall()
{
	return func_call_;
}

//== ArrayRefNode =============================================================

dumlet::ArrayRefNode::ArrayRefNode(ExprNode* name_expr, ExprNode* index_expr)
{
	kind_ = EAstNodeKind::eArrayRefNode;
	if (name_expr)
		name_expr->SetParentNode(this);
	name_expr_ = name_expr;
	if (index_expr)
		index_expr->SetParentNode(this);
	index_expr_ = index_expr;
}

void dumlet::ArrayRefNode::SetNameExpr(ExprNode* name_expr) 
{
	if (name_expr)
		name_expr->SetParentNode(this);
	name_expr_ = name_expr; 
}

ExprNode* dumlet::ArrayRefNode::GetNameExpr() 
{ 
	return name_expr_; 
}

void dumlet::ArrayRefNode::SetIndexExpr(ExprNode* index_expr) 
{ 
	if (index_expr)
		index_expr->SetParentNode(this);
	index_expr_ = index_expr; 
}
ExprNode* dumlet::ArrayRefNode::GetIndexExpr() { return index_expr_; }

int dumlet::ArrayRefNode::GetDimension()
{
	int dim = 0;
	ASTNode* node = this;
	for (;node->GetNodeKind() == EAstNodeKind::eArrayRefNode;)
	{
		ArrayRefNode* arn = static_cast<ArrayRefNode*>(node);
		node = arn->GetNameExpr();
		dim++;
	}
	return dim;
}

std::string dumlet::ArrayRefNode::toString()
{
	std::ostringstream o;

	o << name_expr_->toString() << "[" << index_expr_->toString() << "]";

	return o.str();
}

ASTNode* dumlet::ArrayRefNode::Clone()
{
	ArrayRefNode* new_arn = new ArrayRefNode(*this);
	ExprNode* new_name_expr = static_cast<ExprNode*>(name_expr_->Clone());
	ExprNode* new_index_expr = static_cast<ExprNode*>(index_expr_->Clone());

	new_arn->SetNameExpr(new_name_expr);
	new_arn->SetIndexExpr(new_index_expr);

	return new_arn;
}

//== VariableNode =============================================================
dumlet::VariableNode::VariableNode(std::string name)
{
	kind_ = EAstNodeKind::eVariableNode;
	name_ = name;
	var_decl_ = nullptr;
	enum_decl_ = nullptr;

	this_ = false;
	dont_spread_v_ = false;
	spread_this_ = false;
}

ClassDecl* dumlet::VariableNode::GetMotherClass()
{
	if (!var_decl_)
		assert(0 && "invalid VariableNode");

	return var_decl_->GetMotherClass();
}

void dumlet::VariableNode::SetThis(bool ths)
{
	this_ = ths;
}

bool dumlet::VariableNode::GetThis()
{
	return this_;
}

void dumlet::VariableNode::SetDontSpreadV(bool v)
{
	dont_spread_v_ = v;
}

bool dumlet::VariableNode::GetDontSpreadV()
{
	return dont_spread_v_;
}

void dumlet::VariableNode::SetIsCapturedClass(bool v)
{
	spread_this_ = v;
}

bool dumlet::VariableNode::IsCapturedClass()
{
	return spread_this_;
}


std::string dumlet::VariableNode::toString()
{
	std::ostringstream o;

	if (this_)
	{
		if (name_ == "this")
			o << name_;
		else
			o << "this." << name_;
	}
	else
		o << name_;

	return o.str();
}

ASTNode* dumlet::VariableNode::Clone()
{
	VariableNode* new_vn = new VariableNode(*this);
	if (auto* args = GetExplicitTypeArgs())
		new_vn->SetExplicitTypeArgs(static_cast<ExprListNode*>(args->Clone()));

	return new_vn;
}

//== MemberRefNode ===============================================================
dumlet::MemberRefNode::MemberRefNode(ExprNode* parent_expr, std::string name)
{
	kind_ = EAstNodeKind::eMemberRefNode;
	name_ = name;
	if (parent_expr)
		parent_expr->SetParentNode(this);
	parent_expr_ = parent_expr;
	child_expr_ = nullptr;
}

void dumlet::MemberRefNode::SetParentExpr(ExprNode* parent_expr) 
{ 
	if (parent_expr)
		parent_expr->SetParentNode(this);
	parent_expr_ = parent_expr; 
}

ExprNode* dumlet::MemberRefNode::GetParentExpr() 
{ 
	return parent_expr_; 
}

void dumlet::MemberRefNode::SetChildExpr(ExprNode* child_expr)
{
	child_expr_ = child_expr;
}

ExprNode* dumlet::MemberRefNode::GetChildExpr()
{
	return child_expr_;
}

std::string dumlet::MemberRefNode::toString()
{
	std::ostringstream o;

	o << parent_expr_->toString() << "." << name_;

	return o.str();
}

ASTNode* dumlet::MemberRefNode::Clone()
{
	MemberRefNode* new_mrn = new MemberRefNode(*this);
	if (auto* args = GetExplicitTypeArgs())
		new_mrn->SetExplicitTypeArgs(static_cast<ExprListNode*>(args->Clone()));
	// child_expr_ points back to the owning selector or call. Cloning it
	// recursively would follow a cycle through that owner's parent_expr_.
	new_mrn->SetChildExpr(nullptr);
	if (parent_expr_)
	{
		auto* parent = static_cast<ExprNode*>(parent_expr_->Clone());
		new_mrn->SetParentExpr(parent);
		if (parent->GetNodeKind() == EAstNodeKind::eMemberRefNode)
			static_cast<MemberRefNode*>(parent)->SetChildExpr(new_mrn);
	}

	return new_mrn;
}

//== LiteralNodes =============================================================
dumlet::LiteralNode::LiteralNode()
{
	kind_ = EAstNodeKind::eLiteralNode;
	//constant_ = nullptr;
	const_tbl_idx_ = -1;
	SetConst(true);
}

void dumlet::LiteralNode::SetConstantIndex(int idx) 
{ 
	const_tbl_idx_ = idx;
	SetConst(true);
}

int dumlet::LiteralNode::GetConstantIndex() 
{ 
	return const_tbl_idx_; 
}

dumlet::IntegerLiteralNode::IntegerLiteralNode()
{
	kind_ = EAstNodeKind::eIntegerLiteralNode;
	value_ = 0;
}

dumlet::IntegerLiteralNode::IntegerLiteralNode(int v)
{
	kind_ = EAstNodeKind::eIntegerLiteralNode;
	value_ = v;
}

std::string dumlet::IntegerLiteralNode::toString()
{
	std::ostringstream o;
	o << value_;
	return o.str();
}

ASTNode* dumlet::IntegerLiteralNode::Clone()
{
	IntegerLiteralNode* new_iln = new IntegerLiteralNode(*this);

	return new_iln;
}

dumlet::FloatLiteralNode::FloatLiteralNode()
{
	kind_ = EAstNodeKind::eFloatLiteralNode;
	value_ = 0.0f;
}

dumlet::FloatLiteralNode::FloatLiteralNode(float v)
{
	kind_ = EAstNodeKind::eFloatLiteralNode;
	value_ = v;
}

std::string dumlet::FloatLiteralNode::toString()
{
	std::ostringstream o;
	o << value_;
	return o.str();
}

ASTNode* dumlet::FloatLiteralNode::Clone()
{
	FloatLiteralNode* new_fln = new FloatLiteralNode(*this);

	return new_fln;
}

dumlet::StringLiteralNode::StringLiteralNode()
{
	kind_ = EAstNodeKind::eStringLiteralNode;
	value_ = "";
}

dumlet::StringLiteralNode::StringLiteralNode(std::string v)
{
	kind_ = EAstNodeKind::eStringLiteralNode;
	value_ = v;
}

std::string dumlet::StringLiteralNode::toString()
{
	std::ostringstream o;
	o << value_;
	return o.str();
}

ASTNode* dumlet::StringLiteralNode::Clone()
{
	StringLiteralNode* new_sln = new StringLiteralNode(*this);

	return new_sln;
}

dumlet::BoolLiteralNode::BoolLiteralNode()
{
	kind_ = EAstNodeKind::eBoolLiteralNode;
	value_ = false;
}

dumlet::BoolLiteralNode::BoolLiteralNode(bool v)
{
	kind_ = EAstNodeKind::eBoolLiteralNode;
	value_ = v;
}

std::string dumlet::BoolLiteralNode::toString()
{
	std::ostringstream o;
	o << value_;
	return o.str();
}

ASTNode* dumlet::BoolLiteralNode::Clone()
{
	BoolLiteralNode* new_bln = new BoolLiteralNode(*this);
	return new_bln;
}

dumlet::NullLiteralNode::NullLiteralNode()
{
	kind_ = EAstNodeKind::eNullLiteralNode;
}

std::string dumlet::NullLiteralNode::toString()
{
	return "null";
}

ASTNode* dumlet::NullLiteralNode::Clone()
{
	NullLiteralNode* new_nln = new NullLiteralNode(*this);
	return new_nln;
}

//== EnumConstantNode =========================================================

dumlet::EnumConstantNode::EnumConstantNode(std::string key, ExprNode* value)
{
	kind_ = EAstNodeKind::eEnumConstantNode;
	key_ = key;
	if (value)
		value->SetParentNode(this);
	value_ = value;
}

EnumDecl* dumlet::EnumConstantNode::GetEnumClass() 
{ 
	if (GetParentNode()->GetNodeKind() != EAstNodeKind::eEnumDecl)
		assert(0 && "invalid parent node");
	return static_cast<EnumDecl*>(GetParentNode());
}

void dumlet::EnumConstantNode::SetKey(std::string key) 
{	
	key_ = key; 
}

std::string dumlet::EnumConstantNode::GetKey() 
{	
	return key_; 
}

void dumlet::EnumConstantNode::SetValue(ExprNode* value) 
{
	if (value)
		value->SetParentNode(this);
	value_ = value;
}

ExprNode* dumlet::EnumConstantNode::GetValue() 
{	
	return value_;
}

std::string dumlet::EnumConstantNode::toString()
{
	if (value_)
		return key_ + " = " + value_->toString();
	return key_;
}

ASTNode* dumlet::EnumConstantNode::Clone()
{
	EnumConstantNode* new_ecn = new EnumConstantNode(*this);
	ExprNode* new_value = static_cast<ExprNode*>(value_->Clone());
	new_ecn->SetValue(new_value);
	return new_ecn;
}

//== UnaryOpNode ==============================================================
UnaryOpNode::UnaryOpNode()
{
	kind_ = EAstNodeKind::eUnaryOpNode;
	op_ = EBinOpKind::eNone;
	expr_ = nullptr;
}

UnaryOpNode::UnaryOpNode(EBinOpKind op, ExprNode* expr)
{
	kind_ = EAstNodeKind::eUnaryOpNode;
	op_ = op;
	if (expr)
		expr->SetParentNode(this);
	expr_ = expr;
}

void dumlet::UnaryOpNode::SetOp(EBinOpKind op) { op_ = op; }
EBinOpKind dumlet::UnaryOpNode::GetOp() { return op_; }

void dumlet::UnaryOpNode::SetExpr(ExprNode* expr) 
{
	if (expr)
		expr->SetParentNode(this);
	expr_ = expr; 
}
ExprNode* dumlet::UnaryOpNode::GetExpr() { return expr_; }

std::string dumlet::UnaryOpNode::toString()
{
	std::ostringstream o;

	o << BinOpToStr(op_) << expr_->toString();

	return o.str();
}

ASTNode* dumlet::UnaryOpNode::Clone()
{
	UnaryOpNode* new_uon = new UnaryOpNode(*this);
	ExprNode* new_expr = static_cast<ExprNode*>(expr_->Clone());
	new_uon->SetExpr(new_expr);
	return new_uon;
}

SuffixOpNode::SuffixOpNode(EBinOpKind op, ExprNode* expr)
{
	kind_ = EAstNodeKind::eSuffixOpNode;
	op_ = op;
	if (expr)
		expr->SetParentNode(this);
	expr_ = expr;
}

std::string dumlet::SuffixOpNode::toString()
{
	std::ostringstream o;

	o << expr_->toString() << BinOpToStr(op_);

	return o.str();
}

ASTNode* dumlet::SuffixOpNode::Clone()
{
	SuffixOpNode* new_son = new SuffixOpNode(*this);
	new_son->SetExpr(static_cast<ExprNode*>(expr_->Clone()));

	return new_son;
}

//== NewOpNode ==============================================================

dumlet::NewOpNode::NewOpNode(ExprNode* type_expr, ExprNode* init_expr)
{
	kind_ = EAstNodeKind::eNewOpNode;

	if (type_expr)
		type_expr->SetParentNode(this);
	type_expr_ = type_expr;

	if (init_expr)
		init_expr->SetParentNode(this);
	init_expr_ = init_expr;

	ctor_decl_ = nullptr;
}

void dumlet::NewOpNode::SetTypeExpr(ExprNode* type_expr)
{ 
	if (type_expr)
		type_expr->SetParentNode(this);
	type_expr_ = type_expr;
}

ExprNode* dumlet::NewOpNode::GetTypeExpr() 
{ 
	return type_expr_;
}

void dumlet::NewOpNode::SetInitExpr(ExprNode* init_expr)
{ 
	if (init_expr)
		init_expr->SetParentNode(this);
	init_expr_ = init_expr;
}

ExprNode* dumlet::NewOpNode::GetInitExpr() 
{ 
	return init_expr_;
}

void dumlet::NewOpNode::SetCtorDecl(FunctionDecl* ctor_decl)
{
	ctor_decl_ = ctor_decl;
}

FunctionDecl* dumlet::NewOpNode::GetCtorDecl()
{
	return ctor_decl_;
}

std::string dumlet::NewOpNode::toString()
{
	std::ostringstream o;

	o << INDENT_PRINT();

	if (type_expr_)
		o << "new " << type_expr_->toString();
	else
		o << "new " << "nulltype";

	if (init_expr_)
		o << init_expr_->toString();

	return o.str();
}

ASTNode* dumlet::NewOpNode::Clone()
{
	NewOpNode* new_non = new NewOpNode(*this);
	ExprNode* new_type_expr = type_expr_ ? static_cast<ExprNode*>(type_expr_->Clone()) : type_expr_;
	ExprNode* new_init_expr = init_expr_ ? static_cast<ExprNode*>(init_expr_->Clone()) : init_expr_;

	new_non->SetTypeExpr(new_type_expr);
	new_non->SetInitExpr(new_init_expr);
	return new_non;
}


//== ExprListNode ==============================================================
dumlet::ExprListNode::ExprListNode(EExprListNodeKind list_kind)
{
	kind_ = EAstNodeKind::eExprListNode;
	list_kind_ = list_kind;
}

void dumlet::ExprListNode::SetExprListKind(EExprListNodeKind list_kind) 
{ 
	list_kind_ = list_kind; 
}

dumlet::ExprListNode::EExprListNodeKind dumlet::ExprListNode::GetExprListKind() 
{ 
	return list_kind_; 
}

void dumlet::ExprListNode::AddExpr(ExprNode* item) 
{
	item->SetParentNode(this);
	items_.push_back(item);
}

void dumlet::ExprListNode::SetExprs(std::vector<ExprNode*> items)
{
	for (auto item : items)
	{
		item->SetParentNode(this);
	}
	items_ = items;
}

std::vector<ExprNode*>& dumlet::ExprListNode::GetExprs() 
{ 
	return items_; 
}

void dumlet::ExprListNode::Clear()
{
	for (auto item : items_)
	{
		if (item)
			delete item;
	}
	items_.clear();
}

bool dumlet::ExprListNode::IsEmpty()
{
	return items_.empty();
}

int dumlet::ExprListNode::Size()
{
	return items_.size();
}

ExprNode* dumlet::ExprListNode::operator[](int index)
{
	return items_[index];
}

std::string dumlet::ExprListNode::toString()
{
	std::ostringstream o;

	switch (list_kind_)
	{
	case EExprListNodeKind::eArrayInitializer:
		o << "{";
		break;

	case EExprListNodeKind::eArguments:
		o << "(";
		break;
	}

	//o << VecExprsToCommaStr(items_);
	o << VecToCommaStr(items_);

	switch (list_kind_)
	{
	case EExprListNodeKind::eArrayInitializer:
		o << "}";
		break;

	case EExprListNodeKind::eArguments:
		o << ")";
		break;
	}
	
	return o.str();
}

ASTNode* dumlet::ExprListNode::Clone()
{
	ExprListNode* new_eln = new ExprListNode(list_kind_);
	for (ExprNode* e : GetExprs())
	{
		new_eln->AddExpr(static_cast<ExprNode*>(e->Clone()));
	}

	return new_eln;
}


//== StmtExprNode =============================================================
dumlet::StmtExprNode::StmtExprNode(StmtNode* stmt)
{
	kind_ = EAstNodeKind::eStmtExprNode;
	if (stmt)
		stmt->SetParentNode(this);
	stmt_ = stmt;
}

void dumlet::StmtExprNode::SetStmt(StmtNode* stmt) 
{ 
	if (stmt)
		stmt->SetParentNode(this);
	stmt_ = stmt; 
}
StmtNode* dumlet::StmtExprNode::GetStmt() { return stmt_; }

std::string dumlet::StmtExprNode::toString()
{
	std::ostringstream o;

	if (stmt_)
		o << stmt_->toString() << std::endl;

	return o.str();
}

ASTNode* dumlet::StmtExprNode::Clone()
{
	StmtExprNode* new_sen = new StmtExprNode(*this);
	StmtNode* new_stmt = static_cast<StmtNode*>(stmt_->Clone());
	new_sen->SetStmt(new_stmt);
	return new_sen;
}

//== ClosureNode =============================================================

dumlet::ClosureNode::ClosureNode()
{
	kind_ = EAstNodeKind::eClosureNode;
	//gfunc_ = nullptr;
	//func_ = nullptr;

	closure_gcd_ = nullptr;
	closure_cd_ = nullptr;
	new_closure_expr_ = nullptr;
}

dumlet::ClosureNode::~ClosureNode()
{
}

void dumlet::ClosureNode::SetClosureGenericClassDecl(GenericClassDecl* gcd)
{
	closure_gcd_ = gcd;
}

GenericClassDecl* dumlet::ClosureNode::GetClosureGenericClassDecl()
{
	return closure_gcd_;
}

void dumlet::ClosureNode::SetClosureClassDecl(ClassDecl* cd)
{
	closure_cd_ = cd;
}

ClassDecl* dumlet::ClosureNode::GetClosureClassDecl()
{
	return closure_cd_;
}

void dumlet::ClosureNode::SetNewClosureExpr(ExprNode* e)
{
	new_closure_expr_ = e;
}

ExprNode* dumlet::ClosureNode::GetNewClosureExpr()
{
	return new_closure_expr_;
}

NewOpNode* dumlet::ClosureNode::CreateNewClosure(ClassType* closure_ty, bool is_outermost_closure_node)
{
	// new Closure.1() 에 해당하는 AST 생성
	TypeNode* tn = new TypeNode(closure_ty);

	// NewOpNode 의 init expr 에 포획변수 설정 AST 구성하기
	ExprListNode* capture_args = new ExprListNode(ExprListNode::EExprListNodeKind::eArguments);
	ClassDecl* closure_cd = GetClosureClassDecl();
	std::vector<VarDecl*>& captured_vars = closure_cd->GetOwnFields();
	for (auto captured_var : captured_vars)
	{
		VariableNode* arg = new VariableNode(captured_var->GetName());
		// 가장 바깥의 ClosureNode 일 때만 아래 조건 적용 해야 함.
		if (is_outermost_closure_node)
		{
			if (captured_var->GetType()->IsIntTy() ||
				captured_var->GetType()->IsFloatTy() ||
				captured_var->GetType()->IsBoolTy())
				arg->SetDontSpreadV(true);
			if (captured_var->GetName() == "this_")
			{
				arg->SetName("this");
			}
		}
		arg->SetDontSpreadV(true);
		capture_args->AddExpr(arg);
	}

	// new Closure.0(captured_var0, captured_var1);
	NewOpNode* new_closure = new NewOpNode(tn, capture_args);
	return new_closure;
}

std::string dumlet::ClosureNode::toString()
{
	std::ostringstream o;

	if (new_closure_expr_)
		o << new_closure_expr_->toString();

	return o.str();
}

ASTNode* dumlet::ClosureNode::Clone()
{
	ClosureNode* cloned_cn = new ClosureNode(*this);
	//cloned_cn->SetFunc(static_cast<FunctionDecl*>(func_->Clone()));
	if (closure_gcd_)
		cloned_cn->SetClosureGenericClassDecl(static_cast<GenericClassDecl*>(closure_gcd_->Clone()));
	if (closure_cd_)
		cloned_cn->SetClosureClassDecl(static_cast<ClassDecl*>(closure_cd_->Clone()));
	if (new_closure_expr_)
		cloned_cn->SetNewClosureExpr(static_cast<ExprNode*>(new_closure_expr_->Clone()));
	return cloned_cn;
}

//== ClosureNode =============================================================

dumlet::AwaitNode::AwaitNode(ExprNode* operand) : operand_(operand)
{
    kind_ = EAstNodeKind::eAwaitNode;
    operand_->SetParentNode(this);
}

std::string dumlet::AwaitNode::toString() { return "await " + operand_->toString(); }

ASTNode* dumlet::AwaitNode::Clone()
{
    auto* cloned = new AwaitNode(static_cast<ExprNode*>(operand_->Clone()));
    cloned->SetToken(GetToken());
    return cloned;
}

dumlet::TypeOfNode::TypeOfNode(TypeNode* type) : type_node_(type)
{
	kind_ = EAstNodeKind::eTypeOfNode;
	type->SetParentNode(this);
}

std::string dumlet::TypeOfNode::toString()
{
	return "typeof(" + type_node_->toString() + ")";
}

ASTNode* dumlet::TypeOfNode::Clone()
{
	auto* cloned = new TypeOfNode(static_cast<TypeNode*>(type_node_->Clone()));
	cloned->SetToken(GetToken());
	return cloned;
}

dumlet::IsNode::IsNode(ExprNode* expr, TypeNode* type)
	: expr_(expr), type_node_(type)
{
	kind_ = EAstNodeKind::eIsNode;
	expr_->SetParentNode(this);
	type_node_->SetParentNode(this);
}

std::string dumlet::IsNode::toString()
{
	return expr_->toString() + " is " + type_node_->toString();
}

ASTNode* dumlet::IsNode::Clone()
{
	auto* cloned = new IsNode(static_cast<ExprNode*>(expr_->Clone()),
		static_cast<TypeNode*>(type_node_->Clone()));
	cloned->SetToken(GetToken());
	return cloned;
}
