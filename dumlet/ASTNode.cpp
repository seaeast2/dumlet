#include "stdafx.h"
#include "frontend/AstLifetime.h"
#include "ASTVisitor.h"

using namespace dumlet;


ASTNode::ASTNode()
{
	kind_ = EAstNodeKind::eNodeBase;
	parent_node_ = nullptr;
	token_ = nullptr;
	AstLifetime::add(this);
}

ASTNode::ASTNode(const ASTNode& other) : ASTNode() { *this = other; }
ASTNode::~ASTNode() { AstLifetime::remove(this); }

void dumlet::ASTNode::SetNodeKind(EAstNodeKind kind) 
{ 
	kind_ = kind; 
}

EAstNodeKind dumlet::ASTNode::GetNodeKind() 
{ 
	return kind_; 
}

void dumlet::ASTNode::SetParentNode(ASTNode* parent) 
{
	parent_node_ = parent; 
}

ASTNode* dumlet::ASTNode::GetParentNode() 
{	
	return parent_node_; 
}

void dumlet::ASTNode::SetToken(SourceSpan tk)
{
	token_ = tk;
}

SourceSpan dumlet::ASTNode::GetToken()
{
	return token_;
}


bool dumlet::ASTNode::IsStmt()
{
	switch (kind_)
	{
	case EAstNodeKind::eStmtNode:
	case EAstNodeKind::eBlockNode:
	case EAstNodeKind::eSwitchNode:
	case EAstNodeKind::eCaseNode:
	case EAstNodeKind::eBreakNode:
	case EAstNodeKind::eContinueNode:
	case EAstNodeKind::eExprStmtNode:
	case EAstNodeKind::eForNode:
	case EAstNodeKind::eGotoNode:
	case EAstNodeKind::eIfNode:
	case EAstNodeKind::eLabelNode:
	case EAstNodeKind::eReturnNode:
	case EAstNodeKind::eWhileNode:
	case EAstNodeKind::eDoWhileNode:
	case EAstNodeKind::eStmtListNode:
	case EAstNodeKind::eDeleteOpNode:
		return true;
	default:
		return false;
	}
}

bool dumlet::ASTNode::IsExpr()
{
	switch (kind_)
	{
	case EAstNodeKind::eExprNode:
	case EAstNodeKind::eTypeNode:
	case EAstNodeKind::eAbstractAssignNode:
	case EAstNodeKind::eAssignNode:
	case EAstNodeKind::eOpAssignNode:
	//case EAstNodeKind::eAddressNode:
	case EAstNodeKind::eCastNode:
	case EAstNodeKind::eBinaryOpNode:
	//case EAstNodeKind::eLogicalOpNode:
	case EAstNodeKind::eCondExprNode:
	case EAstNodeKind::eFuncCallNode:
	case EAstNodeKind::eLHSNode:
	case EAstNodeKind::eArrayRefNode:
	//case EAstNodeKind::eDereferenceNode:
	case EAstNodeKind::eVariableNode:
	case EAstNodeKind::eMemberRefNode:
	case EAstNodeKind::eLiteralNode:
	case EAstNodeKind::eIntegerLiteralNode:
	case EAstNodeKind::eFloatLiteralNode:
	case EAstNodeKind::eStringLiteralNode:
	case EAstNodeKind::eBoolLiteralNode:
	case EAstNodeKind::eNullLiteralNode:
	case EAstNodeKind::eEnumConstantNode:
	case EAstNodeKind::eUnaryOpNode:
	case EAstNodeKind::eUnaryArithmeticOpNode:
	//case EAstNodeKind::ePrefixOpNode:
	case EAstNodeKind::eSuffixOpNode:
	case EAstNodeKind::eNewOpNode:
	case EAstNodeKind::eExprListNode:
	case EAstNodeKind::eStmtExprNode:
	case EAstNodeKind::eClosureNode:
	case EAstNodeKind::eIsNode:
	case EAstNodeKind::eAwaitNode:
		return true;
	case EAstNodeKind::eTypeOfNode:
		return true;
	default:
		return false;
	}
}

bool dumlet::ASTNode::IsDecl()
{
	switch (kind_)
	{
	case EAstNodeKind::eVarDecl:
	case EAstNodeKind::eFunctionDecl:
	case EAstNodeKind::eGenericFunctionDecl:
	case EAstNodeKind::eEnumDecl:
	case EAstNodeKind::eClassDecl:
	case EAstNodeKind::eGenericClassDecl:
	case EAstNodeKind::eDeclListNode:
		return true;
	default:
		return false;
	}
}

bool dumlet::ASTNode::IsLHS()
{
	switch (kind_)
	{
	case EAstNodeKind::eVariableNode:
	case EAstNodeKind::eArrayRefNode:
	case EAstNodeKind::eMemberRefNode:
		return true;
	default:
		return false;
	}
}

std::string dumlet::ASTNode::toString()
{
	std::ostringstream o;

	switch (kind_)
	{
	case EAstNodeKind::eVarDecl:
		return ((VarDecl*)this)->toString();
	case EAstNodeKind::eFunctionDecl:
		return ((FunctionDecl*)this)->toString();
	case EAstNodeKind::eGenericFunctionDecl:
		return ((GenericFunctionDecl*)this)->toString();
	case EAstNodeKind::eEnumDecl:
		return ((EnumDecl*)this)->toString();
	case EAstNodeKind::eClassDecl:
		return ((ClassDecl*)this)->toString();
	case EAstNodeKind::eGenericClassDecl:
		return ((GenericClassDecl*)this)->toString();
	case EAstNodeKind::eDeclListNode:
		return ((DeclListNode*)this)->toString();
			
		// ExprNode
	case EAstNodeKind::eExprNode:
		return ((ExprNode*)this)->toString();
	case EAstNodeKind::eTypeNode:
		return ((TypeNode*)this)->toString();
	case EAstNodeKind::eAbstractAssignNode:
		return ((AbstractAssignNode*)this)->toString();
	case EAstNodeKind::eAssignNode:
		return ((AssignNode*)this)->toString();
	case EAstNodeKind::eOpAssignNode:
		return ((OpAssignNode*)this)->toString();
	/*case EAstNodeKind::eAddressNode:
		return ((AddressNode*)this)->toString();*/
	case EAstNodeKind::eCastNode:
		return ((CastNode*)this)->toString();
	case EAstNodeKind::eBinaryOpNode:
		return ((BinaryOpNode*)this)->toString();
	/*case EAstNodeKind::eLogicalOpNode:
		return ((LogicalOpNode*)this)->toString();*/
	case EAstNodeKind::eCondExprNode:
		return ((CondExprNode*)this)->toString();
	case EAstNodeKind::eFuncCallNode:
		return ((FuncCallNode*)this)->toString();
	case EAstNodeKind::eLHSNode:
		return ((LHSNode*)this)->toString();
	case EAstNodeKind::eArrayRefNode:
		return ((ArrayRefNode*)this)->toString();
	/*case EAstNodeKind::eDereferenceNode:
		return ((DereferenceNode*)this)->toString();*/
	case EAstNodeKind::eVariableNode:
		return ((VariableNode*)this)->toString();
	case EAstNodeKind::eMemberRefNode:
		return ((MemberRefNode*)this)->toString();
	case EAstNodeKind::eLiteralNode:
		return ((LiteralNode*)this)->toString();
	case EAstNodeKind::eIntegerLiteralNode:
		return ((IntegerLiteralNode*)this)->toString();
	case EAstNodeKind::eFloatLiteralNode:
		return ((FloatLiteralNode*)this)->toString();
	case EAstNodeKind::eStringLiteralNode:
		return ((StringLiteralNode*)this)->toString();
	case EAstNodeKind::eBoolLiteralNode:
		return ((BoolLiteralNode*)this)->toString();
	case EAstNodeKind::eNullLiteralNode:
		return ((NullLiteralNode*)this)->toString();
	case EAstNodeKind::eEnumConstantNode:
		return ((EnumConstantNode*)this)->toString();
	case EAstNodeKind::eUnaryOpNode:
		return ((UnaryOpNode*)this)->toString();
	case EAstNodeKind::eUnaryArithmeticOpNode:
		return ((UnaryArithmeticOpNode*)this)->toString();
	/*case EAstNodeKind::ePrefixOpNode:
		return ((PrefixOpNode*)this)->toString();*/
	case EAstNodeKind::eSuffixOpNode:
		return ((SuffixOpNode*)this)->toString();
	case EAstNodeKind::eNewOpNode:
		return ((NewOpNode*)this)->toString();
	
	case EAstNodeKind::eExprListNode:
		return ((ExprListNode*)this)->toString();
	case EAstNodeKind::eStmtExprNode:
		return ((StmtExprNode*)this)->toString();
	case EAstNodeKind::eClosureNode:
		return ((ClosureNode*)this)->toString();
	case EAstNodeKind::eIsNode:
		return ((IsNode*)this)->toString();
	case EAstNodeKind::eAwaitNode:
		return ((AwaitNode*)this)->toString();
	case EAstNodeKind::eTypeOfNode:
		return ((TypeOfNode*)this)->toString();
	
			// StmtNode
	case EAstNodeKind::eStmtNode:
		return ((StmtNode*)this)->toString();
	case EAstNodeKind::eBlockNode:
		return ((BlockNode*)this)->toString();
	case EAstNodeKind::eSwitchNode:
		return ((SwitchNode*)this)->toString();
	case EAstNodeKind::eCaseNode:
		return ((CaseNode*)this)->toString();
	case EAstNodeKind::eBreakNode:
		return ((BreakNode*)this)->toString();
	case EAstNodeKind::eContinueNode:
		return ((ContinueNode*)this)->toString();
	case EAstNodeKind::eExprStmtNode:
		return ((ExprStmtNode*)this)->toString();
	case EAstNodeKind::eForNode:
		return ((ForNode*)this)->toString();
	case EAstNodeKind::eGotoNode:
		return ((GotoNode*)this)->toString();
	case EAstNodeKind::eIfNode:
		return ((IfNode*)this)->toString();
	case EAstNodeKind::eLabelNode:
		return ((LabelNode*)this)->toString();
	case EAstNodeKind::eReturnNode:
		return ((ReturnNode*)this)->toString();
	case EAstNodeKind::eWhileNode:
		return ((WhileNode*)this)->toString();
	case EAstNodeKind::eDoWhileNode:
		return ((DoWhileNode*)this)->toString();
	case EAstNodeKind::eStmtListNode:
		return ((StmtListNode*)this)->toString();
	case EAstNodeKind::eDeleteOpNode:
		return ((DeleteOpNode*)this)->toString();
	default:
		o << "invalid ast node" << std::endl;
	}

	return o.str();
}



std::any ASTNode::Accept(ASTVisitor* visitor)
{
	switch (kind_)
	{
	case EAstNodeKind::eVarDecl:
		return visitor->Visit(reinterpret_cast<VarDecl*>(this));
	case EAstNodeKind::eFunctionDecl:
		return visitor->Visit(reinterpret_cast<FunctionDecl*>(this));
	case EAstNodeKind::eGenericFunctionDecl:
		return visitor->Visit(reinterpret_cast<GenericFunctionDecl*>(this));
	case EAstNodeKind::eEnumDecl:
		return visitor->Visit(reinterpret_cast<EnumDecl*>(this));
	case EAstNodeKind::eClassDecl:
		return visitor->Visit(reinterpret_cast<ClassDecl*>(this));
	case EAstNodeKind::eGenericClassDecl:
		return visitor->Visit(reinterpret_cast<GenericClassDecl*>(this));
	case EAstNodeKind::eDeclListNode:
		return visitor->Visit(reinterpret_cast<DeclListNode*>(this));


		// ExprNode
	case EAstNodeKind::eExprNode:
		return visitor->Visit(reinterpret_cast<ExprNode*>(this));
	case EAstNodeKind::eTypeNode:
		return visitor->Visit(reinterpret_cast<TypeNode*>(this));
	case EAstNodeKind::eAbstractAssignNode:
		return visitor->Visit(reinterpret_cast<AbstractAssignNode*>(this));
	case EAstNodeKind::eAssignNode:
		return visitor->Visit(reinterpret_cast<AssignNode*>(this));
	case EAstNodeKind::eOpAssignNode:
		return visitor->Visit(reinterpret_cast<OpAssignNode*>(this));
	/*case EAstNodeKind::eAddressNode:
		return visitor->Visit(reinterpret_cast<AddressNode*>(this));*/
	case EAstNodeKind::eCastNode:
		return visitor->Visit(reinterpret_cast<CastNode*>(this));
	case EAstNodeKind::eBinaryOpNode:
		return visitor->Visit(reinterpret_cast<BinaryOpNode*>(this));
	/*case EAstNodeKind::eLogicalOpNode:
		return visitor->Visit(reinterpret_cast<LogicalOpNode*>(this));*/
	case EAstNodeKind::eCondExprNode:
		return visitor->Visit(reinterpret_cast<CondExprNode*>(this));
	case EAstNodeKind::eFuncCallNode:
		return visitor->Visit(reinterpret_cast<FuncCallNode*>(this));
	case EAstNodeKind::eLHSNode:
		return visitor->Visit(reinterpret_cast<LHSNode*>(this));
	case EAstNodeKind::eArrayRefNode:
		return visitor->Visit(reinterpret_cast<ArrayRefNode*>(this));
	/*case EAstNodeKind::eDereferenceNode:
		return visitor->Visit(reinterpret_cast<DereferenceNode*>(this));*/
	case EAstNodeKind::eVariableNode:
		return visitor->Visit(reinterpret_cast<VariableNode*>(this));
	case EAstNodeKind::eMemberRefNode:
		return visitor->Visit(reinterpret_cast<MemberRefNode*>(this));
	case EAstNodeKind::eLiteralNode:
		return visitor->Visit(reinterpret_cast<LiteralNode*>(this));
	case EAstNodeKind::eIntegerLiteralNode:
		return visitor->Visit(reinterpret_cast<IntegerLiteralNode*>(this));
	case EAstNodeKind::eFloatLiteralNode:
		return visitor->Visit(reinterpret_cast<FloatLiteralNode*>(this));
	case EAstNodeKind::eStringLiteralNode:
		return visitor->Visit(reinterpret_cast<StringLiteralNode*>(this));
	case EAstNodeKind::eBoolLiteralNode:
		return visitor->Visit(reinterpret_cast<BoolLiteralNode*>(this));
	case EAstNodeKind::eNullLiteralNode:
		return visitor->Visit(reinterpret_cast<NullLiteralNode*>(this));
	case EAstNodeKind::eEnumConstantNode:
		return visitor->Visit(reinterpret_cast<EnumConstantNode*>(this));
	case EAstNodeKind::eUnaryOpNode:
		return visitor->Visit(reinterpret_cast<UnaryOpNode*>(this));
	case EAstNodeKind::eUnaryArithmeticOpNode:
		return visitor->Visit(reinterpret_cast<UnaryArithmeticOpNode*>(this));
	/*case EAstNodeKind::ePrefixOpNode:
		return visitor->Visit(reinterpret_cast<PrefixOpNode*>(this));*/
	case EAstNodeKind::eSuffixOpNode:
		return visitor->Visit(reinterpret_cast<SuffixOpNode*>(this));
	case EAstNodeKind::eNewOpNode:
		return visitor->Visit(reinterpret_cast<NewOpNode*>(this));
	case EAstNodeKind::eExprListNode:
		return visitor->Visit(reinterpret_cast<ExprListNode*>(this));
	case EAstNodeKind::eStmtExprNode:
		return visitor->Visit(reinterpret_cast<StmtExprNode*>(this));
	case EAstNodeKind::eClosureNode:
		return visitor->Visit(reinterpret_cast<ClosureNode*>(this));
	case EAstNodeKind::eIsNode:
		return visitor->Visit(reinterpret_cast<IsNode*>(this));
	case EAstNodeKind::eAwaitNode:
		return visitor->Visit(reinterpret_cast<AwaitNode*>(this));
	case EAstNodeKind::eTypeOfNode:
		return visitor->Visit(reinterpret_cast<TypeOfNode*>(this));


		// StmtNode
	case EAstNodeKind::eStmtNode:
		return visitor->Visit(reinterpret_cast<StmtNode*>(this));
	case EAstNodeKind::eBlockNode:
		return visitor->Visit(reinterpret_cast<BlockNode*>(this));
	case EAstNodeKind::eSwitchNode:
		return visitor->Visit(reinterpret_cast<SwitchNode*>(this));
	case EAstNodeKind::eCaseNode:
		return visitor->Visit(reinterpret_cast<CaseNode*>(this));
	case EAstNodeKind::eBreakNode:
		return visitor->Visit(reinterpret_cast<BreakNode*>(this));
	case EAstNodeKind::eContinueNode:
		return visitor->Visit(reinterpret_cast<ContinueNode*>(this));
	case EAstNodeKind::eExprStmtNode:
		return visitor->Visit(reinterpret_cast<ExprStmtNode*>(this));
	case EAstNodeKind::eForNode:
		return visitor->Visit(reinterpret_cast<ForNode*>(this));
	case EAstNodeKind::eGotoNode:
		return visitor->Visit(reinterpret_cast<GotoNode*>(this));
	case EAstNodeKind::eIfNode:
		return visitor->Visit(reinterpret_cast<IfNode*>(this));
	case EAstNodeKind::eLabelNode:
		return visitor->Visit(reinterpret_cast<LabelNode*>(this));
	case EAstNodeKind::eReturnNode:
		return visitor->Visit(reinterpret_cast<ReturnNode*>(this));
	case EAstNodeKind::eWhileNode:
		return visitor->Visit(reinterpret_cast<WhileNode*>(this));
	case EAstNodeKind::eDoWhileNode:
		return visitor->Visit(reinterpret_cast<DoWhileNode*>(this));
	case EAstNodeKind::eStmtListNode:
		return visitor->Visit(reinterpret_cast<StmtListNode*>(this));
	case EAstNodeKind::eDeleteOpNode:
		return visitor->Visit(reinterpret_cast<DeleteOpNode*>(this));

	default:
		assert(0 && "Àß¸øµÈ AST Node!");
		return std::any();
	}
}

std::any dumlet::ExprNode::Accept(ASTVisitor* visitor)
{
	if (operator_call_)
		return operator_call_->Accept(visitor);
	return ASTNode::Accept(visitor);
}

std::any dumlet::StmtNode::Accept(ASTVisitor* visitor)
{
	return ASTNode::Accept(visitor);
}
