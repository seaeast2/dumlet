#include "Common.h"
#include "enums.h"
#include "utils.h"

using namespace dumlet;

std::string dumlet::format_string(const std::string fmt, ...) {
    int size = ((int)fmt.size()) * 2;
    std::string buffer;
    va_list ap;
    while (1) {
        buffer.resize(size);
        va_start(ap, fmt);
        int n = vsnprintf((char*)buffer.data(), size, fmt.c_str(), ap);
        va_end(ap);
        if (n > -1 && n < size) {
            buffer.resize(n);
            return buffer;
        }
        if (n > -1)
            size = n + 1;
        else
            size *= 2;
    }
    return buffer;
}

std::string dumlet::PrintEAstNodeKind(EAstNodeKind kind)
{
    std::ostringstream o;

#define CASE(k) case EAstNodeKind::k: o << "[" << #k <<"]"; break;
    switch (kind)
    {
		CASE(eNodeBase)
		// Decls
		CASE(eVarDecl)
		CASE(eFunctionDecl)
		CASE(eGenericFunctionDecl)
		CASE(eClassDecl)
		CASE(eGenericClassDecl)
		CASE(eDeclListNode)

			// ExprNode
		CASE(eExprNode)
		CASE(eTypeNode)
		CASE(eAbstractAssignNode)
		CASE(eAssignNode)
		CASE(eOpAssignNode)
		//CASE(eAddressNode)
		CASE(eCastNode)
		CASE(eBinaryOpNode)
		//CASE(eLogicalOpNode)
		CASE(eCondExprNode)
		CASE(eFuncCallNode)
		CASE(eLHSNode)
		CASE(eArrayRefNode)
		//CASE(eDereferenceNode)
		CASE(eVariableNode)
		CASE(eMemberRefNode)
		CASE(eLiteralNode)
		CASE(eIntegerLiteralNode)
		CASE(eFloatLiteralNode)
		CASE(eStringLiteralNode)
		CASE(eBoolLiteralNode)
		CASE(eNullLiteralNode)
		CASE(eEnumConstantNode)
		CASE(eUnaryOpNode)
		CASE(eUnaryArithmeticOpNode)
		//CASE(ePrefixOpNode)
		CASE(eSuffixOpNode)
		CASE(eNewOpNode)
		CASE(eExprListNode)
		CASE(eStmtExprNode)
		CASE(eClosureNode)
		CASE(eIsNode)
		CASE(eAwaitNode)
		CASE(eTypeOfNode)

			// StmtNode
		CASE(eStmtNode)
		CASE(eBlockNode)
		CASE(eSwitchNode)
		CASE(eCaseNode)
		CASE(eBreakNode)
		CASE(eContinueNode)
		CASE(eExprStmtNode)
		CASE(eForNode)
		CASE(eGotoNode)
		CASE(eIfNode)
		CASE(eLabelNode)
		CASE(eReturnNode)
		CASE(eWhileNode)
		CASE(eDoWhileNode)
		CASE(eStmtListNode)
		CASE(eDeleteOpNode)
	default:
		break;
    }
#undef CASE
    
    return o.str();
}

//=== DebugMessagePrinter ===========================
dumlet::DebugMessagePrinter::DebugMessagePrinter()
{

}

dumlet::DebugMessagePrinter::~DebugMessagePrinter()
{
}

void dumlet::DebugMessagePrinter::SetPrefix(std::string s)
{
	prefix_ = s;
}

void dumlet::DebugMessagePrinter::SetSuffix(std::string s)
{
	suffix_ = s;
}

void dumlet::DebugMessagePrinter::Print(std::string s)
{
	std::cout << indent_.Print() << prefix_ << s << suffix_ << std::endl;
}

void dumlet::DebugMessagePrinter::SetIndent(int i)
{
	indent_.SetIndent(i);
}

void dumlet::DebugMessagePrinter::PushIndent()
{
	indent_.Push();
}

void dumlet::DebugMessagePrinter::PopIndent()
{
	indent_.Pop();
}

void dumlet::DebugMessagePrinter::ResetIndent()
{
	indent_.Reset();
}

//=== hex 판별기 ===========================

bool dumlet::isHex(const std::string& str)
{
	// 문자열의 길이가 2 이상이고, 첫 두 문자가 "0x" 또는 "0X"인지 확인
	if (str.size() >= 2 && (str[0] == '0' && (str[1] == 'x' || str[1] == 'X'))) {
		// "0x" 또는 "0X" 이후의 문자가 모두 16진수 문자인지 확인
		for (size_t i = 2; i < str.size(); ++i) {
			if (!std::isxdigit(str[i])) {
				return false; // 16진수 문자가 아닌 경우
			}
		}
		return true; // 모든 문자가 16진수인 경우
	}
	return false; // "0x" 또는 "0X"로 시작하지 않는 경우
}

bool dumlet::isDecimal(const std::string& str)
{
	for (size_t i = 0; i < str.size(); ++i) {
		if (!std::isdigit(str[i])) {
			return false; // 16진수 문자가 아닌 경우
		}
	}
	return true;
}

//=== path 에서 파일명 추출 ===========================
std::string GetFilename(const std::string& path) {
	size_t lastSeparator = path.find_last_of("/\\");
	if (lastSeparator != std::string::npos) {
		return path.substr(lastSeparator + 1);
	}
	return path;
}

std::string ExtractFilename(const std::string& filename)
{
	size_t lastindex = filename.find_last_of(".");
	if (lastindex != std::string::npos) {
		return filename.substr(0, lastindex);
	}
	return filename; // 확장자가 없는 경우, 원본 파일명을 반환
}
