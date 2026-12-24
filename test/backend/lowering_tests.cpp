#include "../../dumlet/stdafx.h"
#include "../../dumlet/ASTContext.h"
#include "../../dumlet/Sema.h"
#include "../../dumlet/frontend/FrontendSession.h"
#include "../../dumlet/backend/lowering/AstLowerer.h"

#include <stdexcept>

namespace {
using namespace dumlet;
using namespace dumlet::backend;

void require(bool condition, const std::string& detail) {
    if (!condition) throw std::runtime_error(detail);
}

void check(const std::string& filename, bool arc = false, bool once = false) {
    ASTContext context;
    context.set_debug_enabled(true);
    context.set_arc_enabled(arc);
    context.AddImportPath("test/lib");
    context.AddImportPath("test/test_import");
    FrontendSession frontend(context, false);
    require(frontend.Parse({"test/" + filename}), "parse " + filename);
    context.PrepareAsync();
    GenericsInstantiator generics(&context);
    require(generics.Instantiate() && !context.has_error(), "instantiate " + filename);
    context.CreateGlobalVarInitFunc(once);
    Sema sema(&context);
    require(sema.Analyze() != EResult::eError && !context.has_error(), "analyze " + filename);

    if (filename == "backend/ancestor_calls/inherited.dum") {
        auto* a = context.FindClassDecl("A");
        auto* b = context.FindClassDecl("B");
        auto* c = context.FindClassDecl("C");
        require(a && b && c && c->IsBaseClassOf(b) && c->IsBaseClassOf(a) &&
                !c->IsBaseClassOf(c) && !a->IsBaseClassOf(c), "ancestor direction");
        // B.hello() inherits A.hello(). The qualifier is not the implementation owner.
        auto* stmt = dynamic_cast<ExprStmtNode*>(c->FindMethod("hello")->GetBody()->GetStmts().at(1));
        auto* call = stmt ? dynamic_cast<FuncCallNode*>(stmt->GetExpr()) : nullptr;
        require(call && call->qualifiedAncestor == b && call->GetFuncDecl() == a->FindMethod("hello"),
                "inherited implementation");
        auto* copy = static_cast<FuncCallNode*>(call->Clone());
        auto* member = dynamic_cast<MemberRefNode*>(copy->GetFuncExpr());
        require(copy->qualifiedAncestor == b && copy->GetFuncDecl() == call->GetFuncDecl() &&
                member && member->GetChildExpr() == copy && member->GetParentExpr()->GetParentNode() == member,
                "cloned ancestor call");
    }

    // Use one session and one resolved AST. Reparsing would hide mutations of
    // the import order, vtables and declaration numbering on the first run.
    const auto files = context.imported_files();
    auto first = lower(sema, true);
    auto second = lower(sema, true);
    verify(first);
    verify(second);
    if (first.asyncRoot) {
        const auto layout = lowerAsync(first);
        require(!layout.empty() && layout == lowerAsync(second), "async layout differs: "+filename);
        for (const auto& f : first.functions) for (auto& block : f.blocks) if (!block.removed) {
            require(block.term.op != Op::TaskComplete,"unlowered completion");
            for (auto& i : block.instructions)
                require(i.op != Op::Await && i.op != Op::TaskCreate,"unlowered task");
        }
    }
    require(context.imported_files() == files, "import order changed: " + filename);
    for (auto* cd : context.GetClassDecls()) {
        require(cd->GetVtableFuncNames().empty() && cd->GetInterfaceVtableOffsets().empty(),
                "lowering modified class " + cd->GetName());
    }

    std::ostringstream before, after;
    dump(first, before);
    dump(second, after);
    require(!before.str().empty() && before.str() == after.str(), "IR differs: " + filename);
    require(!first.debugJson.empty() && first.debugJson == second.debugJson,
            "debug information differs: " + filename);
    require(first.files == second.files && first.data.size() == second.data.size() &&
            first.symbols.size() == second.symbols.size(), "module layout differs: " + filename);
    for (size_t i = 0; i < first.symbols.size(); ++i) {
        const auto& a = first.symbols[i];
        const auto& b = second.symbols[i];
        require(a.name == b.name && a.signature == b.signature && a.external == b.external,
                "symbol differs: " + a.name);
    }
    for (size_t i = 0; i < first.data.size(); ++i) {
        require(first.data[i].symbol == second.data[i].symbol &&
                first.data[i].items.size() == second.data[i].items.size(), "data differs: " + filename);
    }
    for (const auto& fn : first.functions) {
        for (const auto& slot : fn.slots)
            require(slot.name.empty() || slot.pinned || slot.name.find("temp") == 0, "unpinned debug slot: " + slot.name);
    }
    std::cout << "OK " << filename << '\n';
}
}

int main() try {
    check("async/ok/attack_pair.dum");
    check("async/ok/conditional.dum");
    check("async/ok/evaluate.dum");
    check("async/ok/args.dum");
    check("async/ok/early.dum");
    check("backend/ancestor_calls/inherited.dum");
    check("backend/ancestor_calls/generic.dum");
    check("backend/ancestor_calls/closure.dum", true);
    check("backend/lowering_control.dum");
    check("enum_03.dum");
    check("enum_05.dum");
    check("generics_04.dum");
    check("generics_07.dum");
    check("arr_06.dum");
    check("arr_10.dum");
    check("class_05.dum");
    check("closure_11.dum");
    check("interface_03.dum");
    check("refcnt_03.dum", true);
    check("global_var_03.dum", false, true);
    check("debug_01.dum");
    check("switch_02.dum");
    return 0;
} catch (const std::exception& ex) {
    std::cerr << "lowering test failure: " << ex.what() << '\n';
    return 1;
}
