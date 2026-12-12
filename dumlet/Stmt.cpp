#include "stdafx.h"

using namespace dumlet;

//== BlockNode ================================================================
dumlet::BlockNode::BlockNode()
{
	kind_ = EAstNodeKind::eBlockNode;
	local_scope_ = nullptr;
}

dumlet::BlockNode::~BlockNode() 
{
	if (detached_) return;
	for (auto v : variables_)
		delete v;

	for (auto s : stmts_)
		delete s;
}

void dumlet::BlockNode::AddVarDecl(VarDecl* vd) 
{ 
	if (!vd)
		return;

	vd->SetParentNode(this);
	variables_.push_back(vd); 
}

std::vector<VarDecl*>& dumlet::BlockNode::GetVarDecls() 
{ 
	return variables_; 
}

void dumlet::BlockNode::AddStmt(StmtNode* sn) 
{ 
	if (!sn)
		return;

	sn->SetParentNode(this);
	stmts_.push_back(sn); 
}

std::vector<StmtNode*>& dumlet::BlockNode::GetStmts() 
{	
	return stmts_; 
}

void dumlet::BlockNode::PushFrontStmt(StmtNode* sn)
{
	std::reverse(stmts_.begin(), stmts_.end());
	stmts_.push_back(sn);
	std::reverse(stmts_.begin(), stmts_.end());
}

void dumlet::BlockNode::SetScope(Scope* s) { local_scope_ = s; }
Scope* dumlet::BlockNode::GetScope() { return local_scope_; }

void dumlet::BlockNode::AddFinalizeAction(StmtNode* stmt)
{
	finalize_actions_.push_back(stmt);
}

std::vector<StmtNode*>& dumlet::BlockNode::GetFinalizeActions()
{
	return finalize_actions_;
}

bool dumlet::BlockNode::IsLastReturnNode()
{
	if (stmts_.empty())
		return false;

	return stmts_.back()->GetNodeKind() == EAstNodeKind::eReturnNode;
}

void dumlet::BlockNode::Clear()
{
	variables_.clear();
	stmts_.clear();
}

bool dumlet::BlockNode::HasReturnOrBreak()
{
	for (auto& stmt : stmts_)
	{
		if (stmt->GetNodeKind() == EAstNodeKind::eBreakNode ||
			stmt->GetNodeKind() == EAstNodeKind::eReturnNode)
			return true;
	}
	return false;
}

std::string dumlet::BlockNode::toString()
{
	std::ostringstream o;

	o << INDENT_PRINT() << "{" << "\n";
	INDENT_PUSH();

	for (auto var : variables_)
	{
		o << INDENT_PRINT() << var->toString() << ";\n";
	}

	for (auto stmt : stmts_)
	{
		o << stmt->toString() << ";\n";
	}

	// 종료 액션 출력
	for (auto f_action : finalize_actions_)
	{
		o << f_action->toString() << "\n";
	}
	
	INDENT_POP();
	o << INDENT_PRINT() << "}";
	
	return o.str();
}

ASTNode* dumlet::BlockNode::Clone()
{
	BlockNode* new_bn = new BlockNode(*this);
	new_bn->Clear();
	for (auto var : variables_)
	{
		VarDecl* new_var = static_cast<VarDecl*>(var->Clone());
		new_bn->AddVarDecl(new_var);
	}

	for (auto stmt : stmts_)
	{
		StmtNode* new_stmt = static_cast<StmtNode*>(stmt->Clone());
		new_bn->AddStmt(new_stmt);
	}
	
	return new_bn;
}

//== CaseNode =================================================================
dumlet::CaseNode::CaseNode() 
{ 
	kind_ = EAstNodeKind::eCaseNode; 
}

dumlet::CaseNode::CaseNode(std::vector<StmtNode*>& labels, std::vector<StmtNode*>& stmts)
{
	kind_ = EAstNodeKind::eCaseNode;

	for (auto label : labels)
	{
		if (label)
			label->SetParentNode(this);
	}
	labels_ = labels;

	for (auto stmt : stmts)
	{
		if (stmt)
			stmt->SetParentNode(this);
	}
	stmts_ = stmts;
}

void dumlet::CaseNode::AddLabel(StmtNode* label) 
{	
	if (!label)
		return;

	label->SetParentNode(this);
	labels_.push_back(label); 
}
void dumlet::CaseNode::SetLabels(std::vector<StmtNode*>& labels) 
{	
	for (auto label : labels)
	{
		if (label)
			label->SetParentNode(this);
	}
	labels_ = labels;
}

std::vector<StmtNode*>& dumlet::CaseNode::GetLabels() 
{	
	return labels_; 
}

void dumlet::CaseNode::AddVarDecl(VarDecl* vd)
{
	if (!vd)
		return;

	vd->SetParentNode(this);
	variables_.push_back(vd);
}
std::vector<VarDecl*>& dumlet::CaseNode::GetVarDecls() { return variables_; }

void dumlet::CaseNode::AddStmt(StmtNode* stmt) 
{	
	if (!stmt)
		return;

	stmt->SetParentNode(this);
	stmts_.push_back(stmt); 
}
void dumlet::CaseNode::SetStmts(std::vector<StmtNode*>& stmts) 
{	
	for (auto stmt : stmts)
	{
		if (stmt)
			stmt->SetParentNode(this);
	}
	stmts_ = stmts; 
}
std::vector<StmtNode*>& dumlet::CaseNode::GetStmts() {	return stmts_; }

void dumlet::CaseNode::SetScope(Scope* s) 
{ 
	local_scope_ = s; 
}

Scope* dumlet::CaseNode::GetScope() 
{ 
	return local_scope_; 
}

void dumlet::CaseNode::SetBBCount(int bbc)
{
	bb_count_ = bbc;
}

int dumlet::CaseNode::GetBBCount()
{
	return bb_count_;
}

bool dumlet::CaseNode::IsDefault()
{
	for (auto label : labels_)
	{
		LabelNode* lbn = static_cast<LabelNode*>(label);
		if (lbn->GetLabelNodeKind() == LabelNode::ELabelNodeKind::eDefualt)
			return true;
	}
	return false;
}

void dumlet::CaseNode::Clear()
{
	labels_.clear();
	variables_.clear();
	stmts_.clear();
}

std::string dumlet::CaseNode::toString()
{
	std::ostringstream o;

	for (auto label : labels_)
	{ 
		if (label)
			o << label->toString();
	}

	INDENT_PUSH();
	for (auto var : variables_)
	{
		if (var)
			o << INDENT_PRINT() << var->toString() << ";\n";
	}
	
	for (auto stmt : stmts_)
	{
		if (stmt)
			o << INDENT_PRINT() << stmt->toString() << ";\n";
	}
	INDENT_POP();

	return o.str();
}

ASTNode* dumlet::CaseNode::Clone()
{
	CaseNode* new_cn = new CaseNode(*this);
	new_cn->Clear();
	for (auto label : labels_)
	{
		StmtNode* new_sn = static_cast<StmtNode*>(label->Clone());
		new_cn->AddLabel(new_sn);
	}

	for (auto var : variables_)
	{
		VarDecl* new_vd = static_cast<VarDecl*>(var->Clone());
		new_cn->AddVarDecl(new_vd);
	}

	for (auto stmt : stmts_)
	{
		StmtNode* new_sn = static_cast<StmtNode*>(stmt->Clone());
		new_cn->AddStmt(new_sn);
	}

	return new_cn;
}


//== SwitchNode ===============================================================
dumlet::SwitchNode::SwitchNode(ExprNode* cond, std::vector<CaseNode*> cases)
{
	kind_ = EAstNodeKind::eSwitchNode;

	if (cond)
		cond->SetParentNode(this);
	cond_ = cond;

	for (auto cse : cases)
	{
		if (cse)
			cse->SetParentNode(this);
	}
	cases_ = cases;
}

void dumlet::SwitchNode::SetCond(ExprNode* cond) 
{	
	if (cond)
		cond->SetParentNode(this);
	cond_ = cond; 
}

ExprNode* dumlet::SwitchNode::GetCond() 
{ 	
	return cond_; 
}

void dumlet::SwitchNode::AddCase(CaseNode* cn) 
{
	if (!cn)
		return;

	cn->SetParentNode(this);
	cases_.push_back(cn); 
}

void dumlet::SwitchNode::SetCases(std::vector<CaseNode*>& cases) 
{	
	for (auto cse : cases)
	{
		if (cse)
			cse->SetParentNode(this);
	}
	cases_ = cases; 
}
std::vector<CaseNode*>& dumlet::SwitchNode::GetCases() {	return cases_; }

void dumlet::SwitchNode::SetDefaultCase(CaseNode* default_case)
{
	default_case_ = default_case;
}

CaseNode* dumlet::SwitchNode::GetDefaultCase()
{
	return default_case_;
}

std::vector<LabelNode*> dumlet::SwitchNode::GetAllLabels()
{
	std::vector<LabelNode*> lbs;
	for (auto cse : cases_)
	{
		for (auto lb : cse->GetLabels())
		{
			lbs.push_back(static_cast<LabelNode*>(lb));
		}
	}
	if (default_case_)
	{
		for (auto lb : default_case_->GetLabels())
		{
			LabelNode* lbn = static_cast<LabelNode*>(lb);
			if (lbn->GetLabelNodeKind() == LabelNode::ELabelNodeKind::eCase)
				lbs.push_back(lbn);
		}
	}

	return lbs;
}

void dumlet::SwitchNode::Clear()
{
	cond_ = nullptr;
	cases_.clear();
	default_case_ = nullptr;
}

std::string dumlet::SwitchNode::toString()
{
	std::ostringstream o;

	o << "switch (";
	if (cond_)
		o << cond_->toString();
	o << ")" << "\n";

	o << INDENT_PRINT() << "{" << "\n";
	INDENT_PUSH();

	for (auto cs : cases_)
	{
		if (cs)
			o << INDENT_PRINT() << cs->toString();
	}
	if (default_case_)
		o << INDENT_PRINT() << default_case_->toString();

	INDENT_POP();
	o << INDENT_PRINT() << "}" << "\n";

	return o.str();
}

ASTNode* dumlet::SwitchNode::Clone()
{
	SwitchNode* new_sn = new SwitchNode(*this);
	new_sn->Clear();

	if (cond_)
	{
		ExprNode* new_cond = static_cast<ExprNode*>(cond_->Clone());
		new_sn->SetCond(new_cond);
	}

	if (!cases_.empty())
	{
		for (auto cn : cases_)
		{
			if (cn)
			{
				CaseNode* new_cn = static_cast<CaseNode*>(cn->Clone());
				new_sn->AddCase(new_cn);
			}
		}
	}

	if (default_case_)
	{
		CaseNode* new_default_case = static_cast<CaseNode*>(default_case_->Clone());
		new_sn->SetDefaultCase(new_default_case);
	}

	return new_sn;
}



//== BreakNode ================================================================
dumlet::BreakNode::BreakNode()
{
	kind_ = EAstNodeKind::eBreakNode;
	label_ = nullptr;
}

dumlet::BreakNode::BreakNode(std::string label_id, StmtNode* label)
{
	kind_ = EAstNodeKind::eBreakNode;
	label_id_ = label_id;
	if (label)
		label->SetParentNode(this);
	label_ = label;
}

void dumlet::BreakNode::SetLabelID(std::string label_id) { 	label_id_ = label_id; }
std::string dumlet::BreakNode::GetLabelID(){ 	return label_id_; }

void dumlet::BreakNode::SetLabel(StmtNode* label) 
{	
	if (label)
		label->SetParentNode(this);
	label_ = label; 
}
StmtNode* dumlet::BreakNode::GetLabel() { 	return label_; }

void dumlet::BreakNode::AddFinalizeAction(StmtNode* stmt)
{
	finalize_actions_.push_back(stmt);
}

std::vector<StmtNode*>& dumlet::BreakNode::GetFinalizeActions()
{
	return finalize_actions_;
}

std::string dumlet::BreakNode::toString()
{
	std::ostringstream o;

	// 종료 액션 출력
	for (auto f_action : finalize_actions_)
	{
		o << INDENT_PRINT() << f_action->toString() << ";\n";
	}

	o << INDENT_PRINT() << "break";

	if (label_)
		o << " " << label_->toString();
	/*else
		o << label_id_ << "(incomplete)";*/

	return o.str();
}

ASTNode* dumlet::BreakNode::Clone()
{
	BreakNode* new_bn = new BreakNode(*this);

	if (label_)
	{
		StmtNode* new_label = static_cast<StmtNode*>(label_->Clone());
		new_bn->SetLabel(new_label);
	}

	return new_bn;
}

//== ContinueNode =============================================================
dumlet::ContinueNode::ContinueNode()
{
	kind_ = EAstNodeKind::eContinueNode;
	label_ = nullptr;
}

dumlet::ContinueNode::ContinueNode(std::string label_id, StmtNode* label)
{
	kind_ = EAstNodeKind::eContinueNode;
	label_id_ = label_id;

	if (label)
		label->SetParentNode(this);
	label_ = label;
}

void dumlet::ContinueNode::SetLabelID(std::string label_id) {	label_id_ = label_id;}
std::string dumlet::ContinueNode::GetLabelID() {	return label_id_; }

void dumlet::ContinueNode::SetLabel(StmtNode* label) 
{	
	if (label)
		label->SetParentNode(this);
	label_ = label; 
}
StmtNode* dumlet::ContinueNode::GetLabel() {	return label_; }

void dumlet::ContinueNode::AddFinalizeAction(StmtNode* stmt)
{
	finalize_actions_.push_back(stmt);
}

std::vector<StmtNode*>& dumlet::ContinueNode::GetFinalizeActions()
{
	return finalize_actions_;
}

std::string dumlet::ContinueNode::toString()
{
	std::ostringstream o;

	// 종료 액션 출력
	for (auto f_action : finalize_actions_)
	{
		o << INDENT_PRINT() << f_action->toString() << ";\n";
	}

	o << "continue ";

	if (label_)
		o << label_->toString();
	else
		o << label_id_ << "(incomplete)";

	return o.str();
}

ASTNode* dumlet::ContinueNode::Clone()
{
	ContinueNode* new_cn = new ContinueNode(*this);

	if (label_)
	{
		StmtNode* new_label = static_cast<StmtNode*>(label_->Clone());
		new_cn->SetLabel(new_label);
	}
	return new_cn;
}

//== ExprStmtNode =============================================================
dumlet::ExprStmtNode::ExprStmtNode(ExprNode* expr)
{
	kind_ = EAstNodeKind::eExprStmtNode;

	SetExpr(expr);
}

void dumlet::ExprStmtNode::SetExpr(ExprNode* expr) 
{	
	if (expr)
	{
		expr->SetParentNode(this);
		SetToken(expr->GetToken());
	}
	expr_ = expr; 
}
ExprNode* dumlet::ExprStmtNode::GetExpr() {	return expr_; }

std::string dumlet::ExprStmtNode::toString()
{
	std::ostringstream o;

	if (expr_)
		o << expr_->toString();

	return o.str();
}

ASTNode* dumlet::ExprStmtNode::Clone()
{
	ExprStmtNode* cloned_esn = new ExprStmtNode(*this);
	cloned_esn->SetExpr(static_cast<ExprNode*>(expr_->Clone()));
	return cloned_esn;
}

//== ForNode ==================================================================
dumlet::ForNode::ForNode()
{
	kind_ = EAstNodeKind::eForNode;
	cond_ = nullptr;
	inc_ = nullptr;
	body_ = nullptr;
	local_scope_ = nullptr;
}

void dumlet::ForNode::AddInitVarDecl(VarDecl* init_vd)
{
	if (!init_vd)
		return;

	init_vd->SetParentNode(this);

	// 1. VarDecl 에서 initializer 를 분리하여 AssignNode 로 변경
	// 2. 분리된 AssignNode 들을 init_exprs_ 에 저장
	if (init_vd->GetInitializer())
		init_exprs_.push_back(init_vd->TakeInitializer());

	init_vds_.push_back(init_vd);
}

std::vector<VarDecl*>& dumlet::ForNode::GetInitVarDecls()
{
	return init_vds_;
}

void dumlet::ForNode::AddInitExpr(ExprNode* init_expr)
{
	if (!init_expr)
		return;

	init_expr->SetParentNode(this);
	init_exprs_.push_back(init_expr);
}

std::vector<ExprNode*>& dumlet::ForNode::GetInitExprs()
{
	return init_exprs_;
}

void dumlet::ForNode::SetCond(ExprNode* cond) 
{	
	if (cond)
		cond->SetParentNode(this);
	cond_ = cond; 
}
ExprNode* dumlet::ForNode::GetCond() { 	return cond_; }

void dumlet::ForNode::SetInc(StmtNode* inc)
{	
	if (inc)
		inc->SetParentNode(this);
	inc_ = inc;
}
StmtNode* dumlet::ForNode::GetInc() {	return inc_; }

void dumlet::ForNode::SetBody(StmtNode* body) 
{	
	if (body)
		body->SetParentNode(this);
	body_ = body; 
}
StmtNode* dumlet::ForNode::GetBody() { 	return body_; }

void dumlet::ForNode::SetScope(Scope* s)
{
	local_scope_ = s;
}

Scope* dumlet::ForNode::GetScope()
{
	return local_scope_;
}

void dumlet::ForNode::Clear()
{
	init_vds_.clear();
	init_exprs_.clear();
	cond_ = nullptr;
	inc_ = nullptr;
	body_ = nullptr;
}

std::string dumlet::ForNode::toString()
{
	std::ostringstream o;

	o << INDENT_PRINT();

	// 일반 형식
	o << "for( ";
	// 초기화 목록
	if (!init_vds_.empty())
	{
		o << VecToCommaStr(init_vds_);
		o << ", ";
		INDENT_TMPRESET();
		if (!init_exprs_.empty())
		{
			o << VecToCommaStr(init_exprs_);
		}
		INDENT_RESTORE();
	}
	
	o << " ; ";
	if (cond_)
		o << cond_->toString();
	o << " ; ";
	if (inc_)
		o << inc_->toString();
	o << " )\n";
	if (body_)
		o << body_->toString();
	return o.str();
}

ASTNode* dumlet::ForNode::Clone()
{
	ForNode* new_fn = new ForNode(*this);
	new_fn->Clear();

	if (!init_vds_.empty())
	{
		for (auto init_vd : init_vds_)
		{
			VarDecl* new_init_vd =  static_cast<VarDecl*>(init_vd->Clone());
			new_fn->AddInitVarDecl(new_init_vd);
		}
	}
	
	if (!init_exprs_.empty())
	{
		for (auto init_expr : init_exprs_)
		{
			ExprNode* new_init_expr =  static_cast<ExprNode*>(init_expr->Clone());
			new_fn->AddInitExpr(new_init_expr);
		}
	}

	ExprNode* new_cond = static_cast<ExprNode*>(cond_->Clone());
	new_fn->SetCond(new_cond);

	StmtNode* new_inc = static_cast<StmtNode*>(inc_->Clone());
	new_fn->SetInc(new_inc);

	StmtNode* new_body = static_cast<StmtNode*>(body_->Clone());
	new_fn->SetBody(new_body);

	return new_fn;
}

//== IfNode ===================================================================
dumlet::IfNode::IfNode(ExprNode* cond, StmtNode* then_body, StmtNode* else_body)
{
	kind_ = EAstNodeKind::eIfNode;
	if (cond)
		cond->SetParentNode(this);
	cond_ = cond;

	if (then_body)
		then_body->SetParentNode(this);
	then_body_ = then_body;

	if (else_body)
		else_body->SetParentNode(this);
	else_body_ = else_body;
}

void dumlet::IfNode::SetCond(ExprNode* cond) 
{	
	if (cond)
		cond->SetParentNode(this);
	cond_ = cond;
}
ExprNode* dumlet::IfNode::GetCond() {	return cond_;}

void dumlet::IfNode::SetThenBody(StmtNode* then_body)
{	
	if (then_body)
		then_body->SetParentNode(this);
	then_body_ = then_body;
}
StmtNode* dumlet::IfNode::GetThenBody(){	return then_body_;}

void dumlet::IfNode::SetElseBody(StmtNode* else_body)
{	
	if (else_body)
		else_body->SetParentNode(this);
	else_body_ = else_body;
}
StmtNode* dumlet::IfNode::GetElseBody(){	return else_body_;}

std::string dumlet::IfNode::toString()
{
	std::ostringstream o;

	o << INDENT_PRINT();

	if (cond_)
		o << "if (" << cond_->toString() <<")" << "\n";

	if (then_body_)
	{
		if (then_body_->GetNodeKind() == EAstNodeKind::eBlockNode)
			o << then_body_->toString();
		else
		{
			INDENT_PUSH();
			o << INDENT_PRINT() << then_body_->toString();
			INDENT_POP();
		}
	}
	
	if (else_body_)
	{
		o << "\n";
		o << INDENT_PRINT() << "else\n";
		if (else_body_->GetNodeKind() == EAstNodeKind::eBlockNode)
			o << else_body_->toString();
		else
		{
			INDENT_PUSH();
			o << INDENT_PRINT() << else_body_->toString();
			INDENT_POP();
		}
	}

	return o.str();
}

ASTNode* dumlet::IfNode::Clone()
{
	IfNode* new_in = new IfNode(*this);
	if (cond_)
	{
		ExprNode* new_cond = static_cast<ExprNode*>(cond_->Clone());
		new_in->SetCond(new_cond);
	}

	if (then_body_)
	{
		StmtNode* new_then_body = static_cast<StmtNode*>(then_body_->Clone());
		new_in->SetThenBody(new_then_body);
	}

	if (else_body_)
	{
		StmtNode* new_else_body = static_cast<StmtNode*>(else_body_->Clone());
		new_in->SetElseBody(new_else_body);
	}

	return new_in;
}

//== ReturnNode ===============================================================
dumlet::ReturnNode::ReturnNode()
{
	kind_ = EAstNodeKind::eReturnNode;
	expr_ = nullptr;
}

dumlet::ReturnNode::ReturnNode(ExprNode* expr)
{
	kind_ = EAstNodeKind::eReturnNode;

	if (expr)
		expr->SetParentNode(this);
	expr_ = expr;
}

void dumlet::ReturnNode::SetExpr(ExprNode* expr)
{	
	if (expr)
		expr->SetParentNode(this);
	expr_ = expr;
}
ExprNode* dumlet::ReturnNode::GetExpr(){	return expr_;}

void dumlet::ReturnNode::AddFinalizeAction(StmtNode* stmt)
{
	finalize_actions_.push_back(stmt);
}

std::vector<StmtNode*>& dumlet::ReturnNode::GetFinalizeActions()
{
	return finalize_actions_;
}

std::string dumlet::ReturnNode::toString()
{
	std::ostringstream o;

	// 종료 액션 출력
	for (auto f_action : finalize_actions_)
	{
		if (f_action)
			o << f_action->toString() << ";\n";
	}

	o << INDENT_PRINT() << "return ";
	if (expr_)
		o << expr_->toString();

	return o.str();
}

ASTNode* dumlet::ReturnNode::Clone()
{
	ReturnNode* new_rn = new ReturnNode(*this);
	if (expr_)
	{
		ExprNode* new_expr = static_cast<ExprNode*>(expr_->Clone());
		new_rn->SetExpr(new_expr);
	}
	return new_rn;
}

//== WhileNode ================================================================
dumlet::LabelNode::LabelNode(ELabelNodeKind label_kind, std::string name, ExprNode* expr_name, StmtNode* stmt)
{
	kind_ = EAstNodeKind::eLabelNode;
	label_kind_ = label_kind;
	name_ = name;

	if (expr_name)
		expr_name->SetParentNode(this);
	expr_name_ = expr_name;

	if (stmt)
		stmt->SetParentNode(this);
	stmt_ = stmt;
}

void dumlet::LabelNode::SetLabelNodeKind(ELabelNodeKind label_kind)
{	
	label_kind_ = label_kind;
}

dumlet::LabelNode::ELabelNodeKind dumlet::LabelNode::GetLabelNodeKind()
{	
	return label_kind_;
}

void dumlet::LabelNode::SetName(std::string name)
{	
	name_ = name;
}

std::string dumlet::LabelNode::GetName()
{	
	return name_;
}

void dumlet::LabelNode::SetExprName(ExprNode* expr_name)
{	
	if (expr_name)
		expr_name->SetParentNode(this);
	expr_name_ = expr_name;
}

ExprNode* dumlet::LabelNode::GetExprName()
{	
	return expr_name_;
}

void dumlet::LabelNode::SetStmt(StmtNode* stmt)
{	
	if (stmt)
		stmt->SetParentNode(this);
	stmt_ = stmt;
}
StmtNode* dumlet::LabelNode::GetStmt(){	return stmt_;}

void dumlet::LabelNode::SetBBCount(int bbc)
{
	bb_count_ = bbc;
}

int dumlet::LabelNode::GetBBCount()
{
	return bb_count_;
}

std::string dumlet::LabelNode::toString()
{
	std::ostringstream o;

	if (label_kind_ == LabelNode::ELabelNodeKind::eCase)
	{
		if (expr_name_)
			o << "case " << expr_name_->toString() << " :\n";
		else
			o << "case " << name_ << " :\n";
	}
	else if (label_kind_ == LabelNode::ELabelNodeKind::eDefualt)
	{
		o << "default :\n";
	}
	else if (label_kind_ == LabelNode::ELabelNodeKind::eLabel)
	{
		if (expr_name_)
			o << expr_name_->toString() << " :\n";
		else
			o << name_ << " :\n";
	}

	INDENT_PUSH();
	if (stmt_)
		o << INDENT_PRINT() << stmt_->toString();
	INDENT_POP();

	return o.str();
}

ASTNode* dumlet::LabelNode::Clone()
{
	LabelNode* new_ln = new LabelNode(*this);

	if (expr_name_)
	{
		ExprNode* new_expr_name = static_cast<ExprNode*>(expr_name_->Clone());
		new_ln->SetExprName(new_expr_name);
	}

	if (stmt_)
	{
		StmtNode* new_stmt = static_cast<StmtNode*>(stmt_->Clone());
		new_ln->SetStmt(new_stmt);
	}

	return new_ln;
}

//== WhileNode ================================================================
dumlet::WhileNode::WhileNode(ExprNode* cond, StmtNode* body)
{
	kind_ = EAstNodeKind::eWhileNode;

	if (cond)
		cond->SetParentNode(this);
	cond_ = cond;

	if (body)
		body->SetParentNode(this);
	body_ = body;

	local_scope_ = nullptr;
}

void dumlet::WhileNode::SetCond(ExprNode* cond)
{	
	if (cond)
		cond->SetParentNode(this);
	cond_ = cond;
}
ExprNode* dumlet::WhileNode::GetCond(){	return cond_;}

void dumlet::WhileNode::SetBody(StmtNode* body)
{	
	if (body)
		body->SetParentNode(this);
	body_ = body;
}
StmtNode* dumlet::WhileNode::GetBody(){	return body_;}

void dumlet::WhileNode::SetScope(Scope* s)
{
	local_scope_ = s;
}

Scope* dumlet::WhileNode::GetScope()
{
	return local_scope_;
}

std::string dumlet::WhileNode::toString()
{
	std::ostringstream o;

	o << "while( ";
	if (cond_)
		o << cond_->toString();
	o << " )";
	if (body_)
		o << body_->toString();

	return o.str();
}

ASTNode* dumlet::WhileNode::Clone()
{
	WhileNode* new_wn = new WhileNode(*this);
	if (cond_)
	{
		ExprNode* new_cond = static_cast<ExprNode*>(cond_->Clone());
		new_wn->SetCond(new_cond);
	}

	if (body_)
	{
		StmtNode* new_body = static_cast<StmtNode*>(body_->Clone());
		new_wn->SetBody(new_body);
	}
	return new_wn;
}

//== WhileNode ================================================================
dumlet::DoWhileNode::DoWhileNode(ExprNode* cond, StmtNode* body)
{
	kind_ = EAstNodeKind::eDoWhileNode;

	if (cond)
		cond->SetParentNode(this);
	cond_ = cond;

	if (body)
		body->SetParentNode(this);
	body_ = body;

	local_scope_ = nullptr;
}

void dumlet::DoWhileNode::SetCond(ExprNode* cond)
{	
	if (cond)
		cond->SetParentNode(this);
	cond_ = cond;
}
ExprNode* dumlet::DoWhileNode::GetCond(){	return cond_;}

void dumlet::DoWhileNode::SetBody(StmtNode* body)
{	
	if (body)
		body->SetParentNode(this);
	body_ = body;
}

StmtNode* dumlet::DoWhileNode::GetBody()
{
	return body_;
}

void dumlet::DoWhileNode::SetScope(Scope* s)
{
	local_scope_ = s;
}

Scope* dumlet::DoWhileNode::GetScope()
{
	return local_scope_;
}

std::string dumlet::DoWhileNode::toString()
{
	std::ostringstream o;

	o <<  "do\n";
	if (body_)
		o << body_->toString();
	o << INDENT_PRINT() << "while (";
	if (cond_)
		o << cond_->toString();
	o << " )";

	return o.str();
}
ASTNode* dumlet::DoWhileNode::Clone()
{
	DoWhileNode* new_dwn = new DoWhileNode(*this);
	if (cond_)
	{
		ExprNode* new_cond = static_cast<ExprNode*>(cond_->Clone());
		new_dwn->SetCond(new_cond);
	}

	if (body_)
	{
		StmtNode* new_body = static_cast<StmtNode*>(body_->Clone());
		new_dwn->SetBody(new_body);
	}

	return new_dwn;
}
//== StmtListNode =============================================================

dumlet::StmtListNode::StmtListNode()
{
	kind_ = EAstNodeKind::eStmtListNode;

	list_kind_ = EStmtListNodeKind::eNone;
}

dumlet::StmtListNode::StmtListNode(EStmtListNodeKind list_kind)
{
	kind_ = EAstNodeKind::eStmtListNode;
	list_kind_ = list_kind;
}

dumlet::StmtListNode::~StmtListNode()
{
}

void dumlet::StmtListNode::AddStmt(StmtNode* item)
{	
	if (!item)
		return;

	item->SetParentNode(this);
	items_.push_back(item);
}

void dumlet::StmtListNode::SetStmts(std::vector<StmtNode*>& items)
{	
	for (auto item : items)
	{
		if (item)
			item->SetParentNode(this);
	}
	items_ = items;
}

bool dumlet::StmtListNode::IsEmpty()
{	
	return items_.empty();
}

int dumlet::StmtListNode::Size()
{	
	return items_.size();
}

void dumlet::StmtListNode::Clear()
{
	items_.clear();
}

StmtNode* dumlet::StmtListNode::operator[](int index)
{	
	return items_[index];
}

std::string dumlet::StmtListNode::toString()
{
	std::ostringstream o;

	switch (list_kind_)
	{
	case EStmtListNodeKind::eCase:
	case EStmtListNodeKind::eField:
		for (auto item : items_)
		{
			o << item->toString();
		}
		break;
	}

	return o.str();
}

ASTNode* dumlet::StmtListNode::Clone()
{
	StmtListNode* new_sln = new StmtListNode(*this);
	new_sln->Clear();

	if (!items_.empty())
	{
		for (auto item : items_)
		{
			StmtNode* new_item = static_cast<StmtNode*>(item->Clone());
			new_sln->AddStmt(new_item);
		}
	}

	return nullptr;
}

//== DeleteOpNode ==============================================================
dumlet::DeleteOpNode::DeleteOpNode(ExprNode* expr)
{
	kind_ = EAstNodeKind::eDeleteOpNode;
	if (expr)
		expr->SetParentNode(this);
	expr_ = expr;
	dtor_decl_ = nullptr;
}

void dumlet::DeleteOpNode::SetExpr(ExprNode* expr)
{
	if (expr)
		expr->SetParentNode(this);
	expr_ = expr;
}

ExprNode* dumlet::DeleteOpNode::GetExpr()
{
	return expr_;
}

void dumlet::DeleteOpNode::SetDtorDecl(FunctionDecl* dtor_decl)
{
	dtor_decl_ = dtor_decl;
}

FunctionDecl* dumlet::DeleteOpNode::GetDtorDecl()
{
	return dtor_decl_;
}

void dumlet::DeleteOpNode::AddFinalizeAction(StmtNode* stmt)
{
	finalize_actions_.push_back(stmt);
}

std::vector<StmtNode*>& dumlet::DeleteOpNode::GetFinalizeActions()
{
	return finalize_actions_;
}

std::string dumlet::DeleteOpNode::toString()
{
	std::ostringstream o;

	o << INDENT_PRINT() << "delete " << expr_->toString();
	if (!GetFinalizeActions().empty())
	{
		auto& f_actions = GetFinalizeActions();
		for (auto f_action : f_actions)
		{
			o << ";" << f_action->toString();
		}
	}

	return o.str();
}

ASTNode* dumlet::DeleteOpNode::Clone()
{
	DeleteOpNode* new_don = new DeleteOpNode(*this);
	ExprNode* new_expr = static_cast<ExprNode*>(expr_->Clone());
	new_don->SetExpr(new_expr);
	return new_don;
}
