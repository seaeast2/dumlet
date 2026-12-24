#pragma once

namespace dumlet
{
	class Decl;
	class VarDecl;
	class FunctionDecl;
	class GenericFunctionDecl;
	class EnumDecl;
	class ClassDecl;
	class GenericClassDecl;
	class DeclListNode;
		
	// ExprNode
	class ExprNode;
	class AwaitNode;
	class TypeNode;
	class AbstractAssignNode;
	class AssignNode;
	class OpAssignNode;
	//class AddressNode;
	class CastNode;
	class BinaryOpNode;
	//class LogicalOpNode;
	class CondExprNode;
	class FuncCallNode;
	class LHSNode;
	class ArrayRefNode;
	//class DereferenceNode;
	class VariableNode;
	class MemberRefNode;
	class LiteralNode;
	class IntegerLiteralNode;
	class FloatLiteralNode;
	class StringLiteralNode;
	class BoolLiteralNode;
	class NullLiteralNode;
	class EnumConstantNode;
	class UnaryOpNode;
	class UnaryArithmeticOpNode;
	//class PrefixOpNode;
	class SuffixOpNode;
	class NewOpNode;
	class DeleteOpNode;
	class ExprListNode;
	class StmtExprNode;
		
	// StmtNode
	class StmtNode;
	class BlockNode;
	class SwitchNode;
	class CaseNode;
	class BreakNode;
	class ContinueNode;
	class ExprStmtNode;
	class ForNode;
	class GotoNode;
	class IfNode;
	class LabelNode;
	class ReturnNode;
	class WhileNode;
	class DoWhileNode;
	class StmtListNode;

	class ASTVisitor {

	public:
		ASTVisitor() {};
		virtual ~ASTVisitor() {};

		//virtual std::any Visit(ASTNode* node) = 0;

		// Decls
		virtual std::any Visit(Decl* node) = 0;
		virtual std::any Visit(VarDecl* node) = 0;
		virtual std::any Visit(FunctionDecl* node) = 0;
		virtual std::any Visit(GenericFunctionDecl* node) = 0;
		virtual std::any Visit(EnumDecl* node) = 0;
		virtual std::any Visit(ClassDecl* node) = 0;
		virtual std::any Visit(GenericClassDecl* node) = 0;
		virtual std::any Visit(DeclListNode* node) = 0;

		// Exprs
		virtual std::any Visit(ExprNode* node) = 0;
		virtual std::any Visit(TypeNode* node) = 0;
		virtual std::any Visit(AbstractAssignNode* node) = 0;
		virtual std::any Visit(AssignNode* node) = 0;
		virtual std::any Visit(OpAssignNode* node) = 0;
		//virtual std::any Visit(AddressNode* node) = 0;
		virtual std::any Visit(CastNode* node) = 0;
		virtual std::any Visit(BinaryOpNode* node) = 0;
		//virtual std::any Visit(LogicalOpNode* node) = 0;
		virtual std::any Visit(CondExprNode* node) = 0;
		virtual std::any Visit(FuncCallNode* node) = 0;
		virtual std::any Visit(LHSNode* node) = 0;
		virtual std::any Visit(ArrayRefNode* node) = 0;
		//virtual std::any Visit(DereferenceNode* node) = 0;
		virtual std::any Visit(VariableNode* node) = 0;
		virtual std::any Visit(MemberRefNode* node) = 0;
		virtual std::any Visit(LiteralNode* node) = 0;
		virtual std::any Visit(IntegerLiteralNode* node) = 0;
		virtual std::any Visit(FloatLiteralNode* node) = 0;
		virtual std::any Visit(StringLiteralNode* node) = 0;
		virtual std::any Visit(BoolLiteralNode* node) = 0;
		virtual std::any Visit(NullLiteralNode* node) = 0;
		virtual std::any Visit(EnumConstantNode* node) = 0;
		virtual std::any Visit(UnaryOpNode* node) = 0;
		virtual std::any Visit(UnaryArithmeticOpNode* node) = 0;
		//virtual std::any Visit(PrefixOpNode* node) = 0;
		virtual std::any Visit(SuffixOpNode* node) = 0;
		virtual std::any Visit(NewOpNode* node) = 0;
		virtual std::any Visit(DeleteOpNode* node) = 0;
		virtual std::any Visit(ExprListNode* node) = 0;
		virtual std::any Visit(StmtExprNode* node) = 0;
		virtual std::any Visit(ClosureNode* node) = 0;
		virtual std::any Visit(IsNode* node) = 0;
		virtual std::any Visit(TypeOfNode* node) = 0;
		virtual std::any Visit(AwaitNode* node) = 0;
		

		// StmtNode
		virtual std::any Visit(StmtNode* node) = 0;
		virtual std::any Visit(BlockNode* node) = 0;
		virtual std::any Visit(SwitchNode* node) = 0;
		virtual std::any Visit(CaseNode* node) = 0;
		virtual std::any Visit(BreakNode* node) = 0;
		virtual std::any Visit(ContinueNode* node) = 0;
		virtual std::any Visit(ExprStmtNode* node) = 0;
		virtual std::any Visit(ForNode* node) = 0;
		virtual std::any Visit(GotoNode* node) = 0;
		virtual std::any Visit(IfNode* node) = 0;
		virtual std::any Visit(LabelNode* node) = 0;
		virtual std::any Visit(ReturnNode* node) = 0;
		virtual std::any Visit(WhileNode* node) = 0;
		virtual std::any Visit(DoWhileNode* node) = 0;
		virtual std::any Visit(StmtListNode* node) = 0;
	};
}
