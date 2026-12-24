#include "../stdafx.h"
#include "../ASTContext.h"
#include "AstDump.h"
#include <rapidjson/ostreamwrapper.h>
#include <rapidjson/writer.h>

namespace dumlet {
namespace {

// Serialize only syntax edges. Member backlinks and links to resolved definitions
// would turn a tree traversal into a cyclic graph after semantic analysis.
class AstDump {
    rapidjson::Writer<rapidjson::OStreamWrapper> json_;

    void Text(const char* key, const std::string& text) {
        json_.Key(key);
        json_.String(text.data(), static_cast<rapidjson::SizeType>(text.size()));
    }

    void Operator(EBinOpKind op) {
        static constexpr const char* symbols[] = {
            "+", "-", "*", "/", "%", "&&", "||", "!", "&", "|", "^", "~", "<<", ">>",
            "++", "--", "=", "+=", "-=", "*=", "/=", "%=", "&=", "|=", "^=", "<<=", ">>=",
            "==", "!=", ">", "<", ">=", "<=", "?:", ""
        };
        static_assert(std::size(symbols) == static_cast<size_t>(EBinOpKind::eNone) + 1);
        Text("op", symbols[static_cast<size_t>(op)]);
    }

    template<class T> void List(const char* key, const std::vector<T*>& values) {
        json_.Key(key);
        json_.StartArray();
        for (auto* value : values) Write(value);
        json_.EndArray();
    }

    template<class T> void Child(const char* key, T* value) {
        if (!value) return;
        json_.Key(key);
        Write(value);
    }

    void Write(Type* type) {
        if (!type) { json_.Null(); return; }
        json_.StartObject();
        Text("name", type->GetName());
        if (auto* generic = dynamic_cast<GenericType*>(type)) {
            List("arguments", generic->GetTypeVars());
            Child("bound", generic->GetTypeBound());
        } else if (auto* array = dynamic_cast<ArrayType*>(type)) {
            Child("base", array->GetBaseTy());
            Child("length", array->GetLengthExpr());
        } else if (auto* signature = dynamic_cast<FunctionType*>(type)) {
            List("params", signature->GetParamTys());
            Child("return", signature->GetReturnTy());
        }
        json_.EndObject();
    }

    void Write(ASTNode* node) {
        if (!node) { json_.Null(); return; }
        json_.StartObject();
        const auto span = node->GetToken();
        if (span) {
            Text("file", GetFilename(span.Filename()));
            json_.Key("line"); json_.Uint64(span.Line());
            json_.Key("column"); json_.Uint64(span.Column());
        }
        if (auto* decl = dynamic_cast<Decl*>(node)) {
            Text("name", decl->GetName());
            if (decl->IsConst()) { json_.Key("const"); json_.Bool(true); }
            if (decl->IsLocal()) { json_.Key("local"); json_.Bool(true); }
        }
        if (auto* expr = dynamic_cast<ExprNode*>(node))
            Child("typeArguments", expr->GetExplicitTypeArgs());

        if (auto* var = dynamic_cast<VarDecl*>(node)) {
            Text("kind", "VarDecl");
            Child("type", var->GetTypeNode()); Child("init", var->GetInitializer());
        } else if (auto* func = dynamic_cast<GenericFunctionDecl*>(node)) {
            Text("kind", "GenericFunctionDecl");
            if (func->IsAsync()) { json_.Key("async"); json_.Bool(true); }
            List("typeParams", func->GetGenericTypeParams());
            Child("return", func->GetReturnTypeNode());
            List("params", func->GetParams());
            json_.Key("destructor"); json_.Bool(func->IsDtor());
            Child("body", func->GetBody());
        } else if (auto* cls = dynamic_cast<GenericClassDecl*>(node)) {
            Text("kind", "GenericClassDecl");
            json_.Key("interface"); json_.Bool(cls->IsInterface());
            List("typeParams", cls->GetGenericTypeParams());
            Child("base", cls->GetBaseClassTy());
            List("interfaces", cls->GetInterfaceTys());
            List("fields", cls->GetOwnFields());
            List("methods", cls->GetOwnMethods());
        } else if (auto* enumeration = dynamic_cast<EnumDecl*>(node)) {
            Text("kind", "EnumDecl"); List("constants", enumeration->GetEnums());
        } else if (auto* constant = dynamic_cast<EnumConstantNode*>(node)) {
            Text("kind", "EnumConstantNode"); Text("key", constant->GetKey());
            Child("value", constant->GetValue());
        } else if (auto* type = dynamic_cast<TypeNode*>(node)) {
            Text("kind", "TypeNode"); Child("type", type->GetType());
        } else if (auto* block = dynamic_cast<BlockNode*>(node)) {
            Text("kind", "BlockNode");
            List("variables", block->GetVarDecls()); List("statements", block->GetStmts());
        } else if (auto* stmt = dynamic_cast<ExprStmtNode*>(node)) {
            Text("kind", "ExprStmtNode"); Child("expr", stmt->GetExpr());
        } else if (auto* ret = dynamic_cast<ReturnNode*>(node)) {
            Text("kind", "ReturnNode"); Child("expr", ret->GetExpr());
        } else if (auto* branch = dynamic_cast<IfNode*>(node)) {
            Text("kind", "IfNode"); Child("cond", branch->GetCond());
            Child("then", branch->GetThenBody()); Child("else", branch->GetElseBody());
        } else if (auto* loop = dynamic_cast<ForNode*>(node)) {
            Text("kind", "ForNode");
            List("variables", loop->GetInitVarDecls()); List("init", loop->GetInitExprs());
            Child("iterable", loop->GetIterable());
            Child("cond", loop->GetCond()); Child("inc", loop->GetInc()); Child("body", loop->GetBody());
        } else if (auto* pre = dynamic_cast<WhileNode*>(node)) {
            Text("kind", "WhileNode"); Child("cond", pre->GetCond()); Child("body", pre->GetBody());
        } else if (auto* post = dynamic_cast<DoWhileNode*>(node)) {
            Text("kind", "DoWhileNode"); Child("body", post->GetBody()); Child("cond", post->GetCond());
        } else if (auto* sw = dynamic_cast<SwitchNode*>(node)) {
            Text("kind", "SwitchNode"); Child("cond", sw->GetCond());
            List("cases", sw->GetCases()); Child("default", sw->GetDefaultCase());
        } else if (auto* group = dynamic_cast<CaseNode*>(node)) {
            Text("kind", "CaseNode"); List("labels", group->GetLabels());
            List("variables", group->GetVarDecls()); List("statements", group->GetStmts());
        } else if (auto* label = dynamic_cast<LabelNode*>(node)) {
            Text("kind", "LabelNode"); Text("name", label->GetName());
            json_.Key("labelKind"); json_.Int(static_cast<int>(label->GetLabelNodeKind()));
            Child("expr", label->GetExprName()); Child("statement", label->GetStmt());
        } else if (auto* stop = dynamic_cast<BreakNode*>(node)) {
            Text("kind", "BreakNode"); Text("label", stop->GetLabelID());
        } else if (auto* next = dynamic_cast<ContinueNode*>(node)) {
            Text("kind", "ContinueNode"); Text("label", next->GetLabelID());
        } else if (auto* del = dynamic_cast<DeleteOpNode*>(node)) {
            Text("kind", "DeleteOpNode"); Child("expr", del->GetExpr());
        } else if (auto* list = dynamic_cast<ExprListNode*>(node)) {
            Text("kind", "ExprListNode");
            json_.Key("listKind"); json_.Int(static_cast<int>(list->GetExprListKind()));
            List("items", list->GetExprs());
        } else if (auto* assign = dynamic_cast<AssignNode*>(node)) {
            Text("kind", "AssignNode"); Text("op", "=");
            Child("left", assign->GetLHS()); Child("right", assign->GetRHS());
        } else if (auto* compound = dynamic_cast<OpAssignNode*>(node)) {
            Text("kind", "OpAssignNode"); Operator(compound->GetOp());
            Child("left", compound->GetLHS()); Child("right", compound->GetRHS());
        } else if (auto* binary = dynamic_cast<BinaryOpNode*>(node)) {
            Text("kind", "BinaryOpNode"); Operator(binary->GetOp());
            Child("left", binary->GetLHS()); Child("right", binary->GetRHS());
        } else if (auto* ternary = dynamic_cast<CondExprNode*>(node)) {
            Text("kind", "CondExprNode"); Child("cond", ternary->GetCond());
            Child("then", ternary->GetThenExpr()); Child("else", ternary->GetElseExpr());
        } else if (auto* unary = dynamic_cast<UnaryOpNode*>(node)) {
            Text("kind", dynamic_cast<SuffixOpNode*>(node) ? "SuffixOpNode" : "UnaryOpNode");
            Operator(unary->GetOp()); Child("expr", unary->GetExpr());
        } else if (auto* cast = dynamic_cast<CastNode*>(node)) {
            Text("kind", "CastNode"); Child("type", cast->GetCastType()); Child("expr", cast->GetExpr());
        } else if (auto* wait = dynamic_cast<AwaitNode*>(node)) {
            Text("kind", "AwaitNode"); Child("operand", wait->GetExpr());
        } else if (auto* query = dynamic_cast<TypeOfNode*>(node)) {
            Text("kind", "TypeOfNode"); Child("type", query->GetTypeNode());
        } else if (auto* check = dynamic_cast<IsNode*>(node)) {
            Text("kind", "IsNode"); Child("expr", check->GetExpr()); Child("type", check->GetTypeNode());
        } else if (auto* call = dynamic_cast<FuncCallNode*>(node)) {
            Text("kind", "FuncCallNode"); Child("callee", call->GetFuncExpr()); Child("args", call->GetArgs());
        } else if (auto* member = dynamic_cast<MemberRefNode*>(node)) {
            Text("kind", "MemberRefNode"); Text("name", member->GetName()); Child("parent", member->GetParentExpr());
        } else if (auto* ref = dynamic_cast<ArrayRefNode*>(node)) {
            Text("kind", "ArrayRefNode"); Child("base", ref->GetNameExpr()); Child("index", ref->GetIndexExpr());
        } else if (auto* variable = dynamic_cast<VariableNode*>(node)) {
            Text("kind", "VariableNode"); Text("name", variable->GetName());
        } else if (auto* alloc = dynamic_cast<NewOpNode*>(node)) {
            Text("kind", "NewOpNode"); Child("type", alloc->GetTypeExpr()); Child("init", alloc->GetInitExpr());
        } else if (auto* closure = dynamic_cast<ClosureNode*>(node)) {
            Text("kind", "ClosureNode"); Text("class", closure->GetClosureGenericClassDecl()->GetName());
        } else if (auto* integer = dynamic_cast<IntegerLiteralNode*>(node)) {
            Text("kind", "IntegerLiteralNode"); json_.Key("value"); json_.Int(integer->GetValue());
        } else if (auto* real = dynamic_cast<FloatLiteralNode*>(node)) {
            Text("kind", "FloatLiteralNode"); json_.Key("value"); json_.Double(real->GetValue());
        } else if (auto* boolean = dynamic_cast<BoolLiteralNode*>(node)) {
            Text("kind", "BoolLiteralNode"); json_.Key("value"); json_.Bool(boolean->GetValue());
        } else if (auto* str = dynamic_cast<StringLiteralNode*>(node)) {
            Text("kind", "StringLiteralNode"); Text("value", str->GetValue());
        } else if (dynamic_cast<NullLiteralNode*>(node)) {
            Text("kind", "NullLiteralNode");
        } else throw std::logic_error("unknown syntax node");
        json_.EndObject();
    }
public:
    explicit AstDump(rapidjson::OStreamWrapper& stream) : json_(stream) {}
    void Write(ASTContext& context) {
        json_.StartObject();
        List("variables", context.GetVarDecls());
        List("functions", context.GetGenericFuncDecls());
        List("classes", context.GetGenericClassDecls());
        List("enums", context.GetEnumDecls());
        json_.EndObject();
    }
};
}

void DumpAst(ASTContext& context, std::ostream& output) {
    rapidjson::OStreamWrapper wrapper(output);
    AstDump(wrapper).Write(context);
    output << '\n';
}
}
