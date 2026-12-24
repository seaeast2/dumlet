#include "../../stdafx.h"
#include "../../ASTContext.h"
#include "../../Sema.h"
#include "../../TypeEvaluator.h"
#include "../../ValueEvaluator.h"

#include "AstLowerer.h"
#include "../../../dvm/dvm_task.h"
#include "DebugInfo.h"
#include <algorithm>
#include "../../../dvm/include/dvm_utf8.h"
#include <cstring>
#include <stdexcept>
#include <variant>

namespace dumlet::backend {
namespace {

using namespace lowering;
using T = ValueType;
using Bin = EBinOpKind;
using Kind = EAstNodeKind;

[[noreturn]] void error(SourceSpan where, const std::string& message) {
    throw DumletSemaException(where, "lowering: " + message);
}

T typeOf(Type* type, SourceSpan span) {
    if (!type) error(span, "missing type");
    if (type->IsVoidTy()) return T::Void;
    if (type->IsTaskTy() || type->IsIntTy() || type->IsBoolTy() || type->IsEnumTy() || type->IsReflectionTy()) return T::I32;
    if (type->IsFloatTy()) return T::F32;
    if (type->IsStringTy() || type->IsArrayTy() || type->IsClassTy() ||
        type->IsFunctionTy() || type->IsObjectTy()) return T::Ptr;
    error(span, "unresolved type " + type->GetName());
}

Signature signature(FunctionDecl* fd) {
    Signature result{typeOf(fd->GetReturnType(), fd->GetToken()), {}};
    for (auto* param : fd->GetParams())
        result.params.push_back(typeOf(param->GetType(), param->GetToken()));
    return result;
}

std::string symbolName(FunctionDecl* fd) {
    return fd->GetMotherClass() ? fd->GetMethodName() : fd->GetMangledName();
}

bool isOperator(FunctionDecl* fd) {
    return fd->GetMangledName().compare(0, 9, "operator.") == 0;
}

std::string decode(StringLiteralNode* literal) {
    const auto raw = literal->GetValue();
    std::string bytes;
    for (size_t i = 1; i + 1 < raw.size(); ++i) {
        if (raw[i] != '\\') {
            bytes += raw[i];
            continue;
        }
        switch (raw[++i]) {
        case 'n': bytes += '\n'; break;
        case 't': bytes += '\t'; break;
        case 'r': bytes += '\r'; break;
        case 'b': bytes += '\b'; break;
        case 'f': bytes += '\f'; break;
        case 'a': bytes += '\a'; break;
        case 'v': bytes += '\v'; break;
        case '0': case '1': case '2': case '3':
        case '4': case '5': case '6': case '7': {
            int octal = raw[i] - '0';
            int remaining = octal <= 3 ? 2 : 1;
            while (remaining-- && i + 2 < raw.size() && raw[i + 1] >= '0' && raw[i + 1] <= '7')
                octal = 8 * octal + raw[++i] - '0';
            bytes += static_cast<char>(octal);
            break;
        }
        case '"': case '\'': case '\\': bytes += raw[i]; break;
        default: bytes += '\\'; bytes += raw[i]; break;
        }
    }
    if (dvm_utf8_count(bytes.data(), bytes.size()) < 0)
        error(literal->GetToken(), "invalid UTF-8 or embedded NUL in string");
    return bytes;
}

struct Table {
    SymbolId symbol;
    std::vector<int> offsets; // primary table followed by interfaces in declaration order
};

struct Thunk {
    SymbolId symbol, target;
    int adjustment;
    bool destructor;
    SourceSpan origin;
};

struct Program {
    ASTContext& context;
    Module module;
    bool debug, native;
    std::map<VarDecl*, SymbolId> globals;
    std::map<FunctionDecl*, SymbolId> functions;
    std::map<int, SymbolId> strings;
    std::map<ClassDecl*, Table> tables;
    std::vector<FunctionDecl*> bodies;
    std::vector<Thunk> thunks;
    std::vector<DebugFunction> debugFunctions;
    SymbolId allocate, release, vtnum, incref, decref, pin, unpin, registerArray, beginDelete, refcnt;

    std::map<std::string, int> typeIds;
    int runtimeId(Type* type);
    Program(Sema& sema, bool debug, bool native);
    void declare(FunctionDecl* fd);
    void buildTable(ClassDecl* cd);
    void define(const Thunk& thunk);
    SymbolId function(FunctionDecl* fd) {
        auto found = functions.find(fd);
        if (found == functions.end()) error(fd->GetToken(), "missing function " + symbolName(fd));
        return found->second;
    }
};

// A place records storage, not the value stored there. The owner is the
// allocation containing a field or element, even for interior row addresses.
struct Place {
    T type;
    std::variant<SlotId, ValueId> location;
    ArrayType* array = nullptr; // fixed shape of a field or global, if known
    ValueId owner{};
    bool text = false;
};
using Operand = std::variant<ValueId, Place>;

struct Body {
    Program& program;
    FunctionDecl* source;
    Function& function;
    IRBuilder b;
    DebugFunction* debug = nullptr;
    std::map<VarDecl*, SlotId> slots;
    // Only locals passed to the low-level setref/decref API need to
    // distinguish the readable pointer from the reference still owned.
    std::map<SlotId, SlotId> manualOwners;
    // Keep byte strides in hidden local slots, never in the heap object.
    // Each array reference value carries the snapshot taken on its load.
    std::map<SlotId, std::vector<SlotId>> strideSlots;
    std::map<ValueId, std::vector<ValueId>> strides;
    std::map<ValueId, ArrayType*> allocations;
    std::map<ValueId, ValueId> rows;
    std::set<ValueId> nulls;
    std::vector<BlockId> breaks, continues, loopHeaders;

    Body(Program& program, FunctionDecl* fd);
    std::vector<SlotId> textSlots, boxedStrings;
    ValueId textMark;
    ValueId builtinCall(const char* name, T result, std::vector<ValueId> args);
    ValueId stringify(ValueId input, Type* type);
    ValueId builtinOperation(ExprNode* node);
    ValueId reflect(ExprNode* operand, Type* target, SourceSpan site);
    void drainText();
    void finishText();
    void local(VarDecl* var, ValueId initial = {});
    void locals(StmtNode* node);
    void statements(const std::vector<StmtNode*>& list);
    void statement(StmtNode* node);
    void loop(ExprNode* cond, StmtNode* body, StmtNode* update, bool post);
    void selection(SwitchNode* node);
    void finalize(const std::vector<StmtNode*>& list);
    void destroy(DeleteOpNode* node);
    SlotId manualSlot(FuncCallNode* call);

    ValueId read(const Place& place);
    void write(const Place& place, ValueId value);
    void pin(ValueId object);
    void unpin(ValueId object);
    void reserveStrides(SlotId slot, size_t count);
    ValueId offset(ValueId base, int displacement);
    ValueId receiver();
    ValueId methodSlot(ValueId object, int index);
    Place field(ValueId object, VarDecl* var);
    Operand reference(LHSNode* node);

    ValueId materialize(const Operand& result);
    Place place(ExprNode* expr);
    ValueId value(ExprNode* expr);
    Operand expression(ExprNode* expr);
    ValueId convert(ValueId value, T type);
    ValueId cast(CastNode* node);
    ValueId binary(Bin op, ValueId lhs, ValueId rhs);
    void condition(ExprNode* node, BlockId yes, BlockId no);
    ValueId choice(ExprNode* test, ExprNode* yes = nullptr, ExprNode* no = nullptr);
    ValueId call(FuncCallNode* node);
    ValueId ownedCall(SymbolId symbol, std::vector<ValueId> args, Ownership kind) {
        auto result = b.call(symbol, std::move(args));
        b.last().ownership = kind;
        return result;
    }
    std::vector<ValueId> arguments(ExprListNode* list, ValueId self, FunctionDecl* target);
    ValueId create(NewOpNode* node);
    void initialize(ArrayType* type, ExprListNode* items, ValueId base,
                    const std::vector<ValueId>& steps, int depth);

    void jumpIfOpen(BlockId target) { if (!b.terminated()) b.jump(target); }

    // Restore the parent span before emitting the instruction consuming a
    // nested expression. Synthetic actions inherit their cause, never a new stop.
    struct Location {
        IRBuilder& builder;
        SourceSpan saved;
        Location(IRBuilder& builder, ASTNode* node) : builder(builder), saved(builder.span) {
            // The first instruction can belong to a nested lvalue. Its stop
            // is still at the statement token (e.g. '=' in a[i] = value).
            if (node->GetToken() && !builder.breakpoint) builder.span = node->GetToken();
        }
        ~Location() { builder.span = saved; }
    };
};

Program::Program(Sema& sema, bool debug, bool native)
    : context(*sema.context_), debug(debug), native(native) {
    if (native) for (auto* fd : context.GetGenericFuncDecls())
        if (fd->GetName() == "main")
            error(fd->GetToken(), "native-c NC_ENTRY: main cannot be generic");
    allocate = context.reflection
        ? module.declareFunction("dr_alloc", {T::Ptr, {T::I32, T::I32, T::I32}})
        : module.declareFunction("vmalloc", {T::Ptr, {T::I32, T::I32}});
    release = module.declareFunction("vmfree", {T::Void, {T::Ptr}});
    vtnum = module.declareFunction("vtnum", {T::I32, {T::Ptr}});
    incref = module.declareFunction("incref", {T::Void, {T::Ptr}});
    decref = module.declareFunction("decref", {T::Void, {T::Ptr}});
    if (context.arc_enabled()) {
        pin = module.declareFunction("arc_pin", {T::Void, {T::Ptr}});
        unpin = module.declareFunction("arc_unpin", {T::Void, {T::Ptr}});
        registerArray = module.declareFunction("arc_array", {T::Void, {T::Ptr, T::I32}});
        beginDelete = module.declareFunction("arc_delete", {T::I32, {T::Ptr}});
        refcnt = module.declareFunction("refcnt", {T::I32, {T::Ptr}});
    }

    for (auto* var : context.GetVarDecls())
        globals[var] = module.declareData("glo_" + var->GetName());
    for (auto* literal : sema.GetConstTable()) {
        if (auto* str = dynamic_cast<StringLiteralNode*>(literal)) {
            int id = str->GetConstantIndex();
            strings[id] = module.declareData("ds1lit_" + std::to_string(id));
        }
    }

    // Visit imports before their importers without mutating the context.
    const auto& files = context.imported_files();
    for (auto it = files.rbegin(); it != files.rend(); ++it) {
        const auto& file = *it;
        module.files.push_back(file);
        for (auto* cd : context.GetClassDeclsInSourceFile(file))
            for (auto* method : cd->GetOwnMethods()) declare(method);
        for (auto* fd : context.GetFuncDeclsInSourceFile(file)) declare(fd);
    }
    // Some generated functions/classes have no source file of their own.
    for (auto* cd : context.GetClassDecls())
        for (auto* method : cd->GetOwnMethods()) declare(method);
    for (auto* fd : context.GetFuncDecls()) declare(fd);

    for (auto* var : context.GetVarDecls()) {
        ValueEvaluator evaluator;
        int bits = 0;
        Initializer initial = int32_t(0);
        auto* init = var->GetInitializer();
        if (auto* assign = dynamic_cast<AssignNode*>(init)) init = assign->GetRHS();
        if (init) {
            const auto type = typeOf(var->GetType(), var->GetToken());
            if (type == T::F32) {
                float x = 0;
                evaluator.EvaluateFloat(init, x);
                std::memcpy(&bits, &x, sizeof(bits));
                initial = bits;
            } else if (type == T::I32) {
                evaluator.EvaluateInt(init, bits);
                initial = bits;
            } else if (var->GetType()->IsStringTy()) {
                error(var->GetToken(), "string global requires a runtime initializer");
            }
        }
        module.data.push_back({globals.at(var), {initial}});
    }
    for (auto* literal : sema.GetConstTable()) {
        if (auto* str = dynamic_cast<StringLiteralNode*>(literal))
            module.data.push_back({strings.at(str->GetConstantIndex()), {decode(str)}, 1, false});
    }
    for (auto* cd : context.GetClassDecls())
        if (!cd->IsInterface() && !cd->GetOwnMethods().empty()) buildTable(cd);
}

int Program::runtimeId(Type* type) {
    auto name = type->ReflectionName();
    auto [it, fresh] = typeIds.emplace(name, 0);
    if (!fresh) {
        if (!it->second) error({}, "cyclic runtime type " + name);
        return it->second;
    }
    RuntimeType row{name, 'p'};
    if (auto* cls = dynamic_cast<ClassType*>(type)) {
        auto* cd = cls->GetClassDecl();
        row.kind = cd->IsInterface() ? 'i' : 'c';
        auto* base = cd->GetBaseClass();
        row.parent = runtimeId(base ? base->GetType() : context.GetObjectTy());
        for (auto* iface : cd->GetInterfaces())
            row.interfaces.push_back(runtimeId(iface->GetType()));
    } else if (type->IsArrayTy()) {
        row.kind = 'a';
        row.parent = runtimeId(context.GetObjectTy());
    } else if (type->IsObjectTy()) {
        row.kind = 'o';
    }
    module.runtimeTypes.push_back(std::move(row));
    return it->second = int(module.runtimeTypes.size());
}

void Program::declare(FunctionDecl* fd) {
    if (functions.count(fd)) return;
    auto name = symbolName(fd);
    // DVM symbols cannot exceed 70 bytes or contain brackets from a generic
    // array specialization. Keep full signatures for virtual dispatch and
    // use the unique module declaration ordinal for these internal symbols.
    if (isOperator(fd) && (name.size() > 70 || name.find('[') != std::string::npos))
        name = "operator.local." + std::to_string(functions.size());
    if (fd->IsAsync() && fd->GetName() == "main") name = "__async_root.v";
    auto id = functions[fd] = module.declareFunction(name, signature(fd));
    if (native) {
        module.symbols[id.index].source = fd->GetToken();
        if (!fd->GetMotherClass() && fd->GetName() == "main" && !fd->IsAsync() && !fd->kernel) {
            auto* type = fd->GetReturnType();
            if (!fd->GetBody() || !fd->GetParams().empty() || module.syncRoot || context.asyncRoot ||
                !(type->IsIntTy() || type->IsVoidTy()) || type->IsBoolTy())
                error(fd->GetToken(), "native-c NC_ENTRY: expected one global int main() or void main()");
            module.syncRoot = id;
        }
        if (!fd->GetBody() || fd->IsIntrinsic()) {
            auto kind = [](Type* t) {
                if (t->IsVoidTy()) return 'v';
                if (t->IsIntTy() || t->IsBoolTy() || t->IsEnumTy()) return 'i';
                if (t->IsFloatTy()) return 'f';
                if (t->IsStringTy()) return 's';
                if (t->IsArrayTy() && static_cast<ArrayType*>(t)->GetBaseTy()->IsIntTy()) return 'b';
                return 'o';
            };
            auto& external = module.nativeExternals[id];
            external.name = fd->GetName();
            external.signature = kind(fd->GetReturnType());
            for (auto* param : fd->GetParams()) external.signature += kind(param->GetType());
        }
    }
    if (fd->kernel) {
        auto& args = fd->GetParams();
        auto buffer = [](Type* t) { return t->IsArrayTy() && static_cast<ArrayType*>(t)->GetBaseTy()->IsIntTy(); };
        if (module.kernel || !fd->GetBody() || !fd->BodyResult()->IsVoidTy() ||
            fd->IsAsync() != (fd->kernel == 2) || args.size() != 4 ||
            !buffer(args[0]->GetType()) || !buffer(args[1]->GetType()) ||
            !args[2]->GetType()->IsIntTy() || !args[3]->GetType()->IsIntTy())
            error(fd->GetToken(), "COMPUTE_LAYOUT: expected one kernel (int[], int[], int, int)");
        module.kernel = id;
        module.frameKernel = fd->kernel == 2;
        module.symbols[id.index].source = fd->GetToken();
    }
    if (context.asyncRoot && context.arc_enabled() && fd->GetName() == "clearmem" &&
        !fd->GetMotherClass() && fd->GetParams().empty() && fd->GetReturnType()->IsVoidTy())
        module.asyncCleanup = id;
    if (fd->GetReturnType()->IsTaskTy()) {
        auto result = typeOf(fd->GetReturnType()->taskResult, fd->GetToken());
        auto sig = signature(fd);
        sig.result = result;
        SymbolId body;
        if (fd->IsAsync())
            body = module.declareFunction("__async_body." + std::to_string(id.index), sig);
        auto& s = module.symbols[id.index];
        s.source = fd->GetToken();
        s.taskResult = result;
        if (!body) {
            if (fd->GetName() == "submitIncrement") s.role = AsyncRole::Submit;
            else if (fd->GetName() == "waitKey") s.role = AsyncRole::WaitKey;
            else if (fd->GetName() == "waitAnimation") s.role = AsyncRole::WaitAnimation;
            else if (fd->GetName() != "delay" && fd->GetName() != "nextFrame")
                error(fd->GetToken(), "ASYNC_DECL: invalid external task provider");
            else s.role = fd->GetName() == "delay" ? AsyncRole::Delay : AsyncRole::NextFrame;
        } else {
            if (fd->GetName() == "main") module.asyncRoot = id;
            s.role = AsyncRole::Factory;
            s.body = body;
            if (fd->kernel) module.kernel = body;
            auto& impl = module.symbols[body.index];
            impl.source = s.source;
            impl.role = AsyncRole::Body;
            impl.taskResult = result;
            auto managed = [&](Type* type) {
                if (type->IsStringTy()) return int(DA_STRING);
                if (type->IsObjectTy() && !fd->kernel) {
                    if (!context.arc_enabled())
                        error(fd->GetToken(), "ASYNC_LIFETIME: object parameters and results require ARC");
                    return int(DA_OBJECT);
                }
                return 0;
            };
            impl.managedResult = s.managedResult = managed(fd->BodyResult());
            auto& factory = module.define(id);
            IRBuilder create(module, factory);
            create.span = s.source;
            for (size_t n = 0; n < fd->GetParams().size(); ++n) {
                auto* t = fd->GetParams()[n]->GetType();
                if (int kind = managed(t)) s.managedParams[int(n)] = kind;
                if (t->IsTaskTy())
                    factory.tasks[factory.params[n]] = s.taskParams[int(n)] = impl.taskParams[int(n)] =
                        typeOf(t->taskResult, s.source);
            }
            auto handle = create.emit(Op::TaskCreate, T::I32, factory.params);
            create.last().symbol = body;
            factory.tasks[handle] = result;
            create.ret(handle);
        }
    }
    if (fd->GetBody() && !fd->IsIntrinsic()) bodies.push_back(fd);
}

void Program::buildTable(ClassDecl* cd) {
    auto& table = tables[cd];
    table.symbol = module.declareData(cd->GetName() + ".vtable");
    table.offsets.push_back(0);
    DataObject object{table.symbol};
    for (auto* method : cd->GetVtableMethods())
        object.items.emplace_back(Relocation{function(method)});

    // Each interface pointer points inside the object header. Its method
    // thunks compensate for precisely the displacement used in the upcast.
    std::set<std::string> thunkNames;
    for (auto* iface : cd->GetInterfaces()) {
        int adjustment = int(table.offsets.size()) * 4;
        table.offsets.push_back(int(object.items.size()) * 4);
        auto append = [&](FunctionDecl* method, std::string name, bool destructor) {
            if (!method) error(cd->GetToken(), "missing interface implementation " + name);
            auto sig = signature(method);
            if (destructor) sig.result = T::Ptr; // return the pointer to be freed
            // Two interfaces may require the same implementation, but each
            // view has its own receiver adjustment and therefore its own thunk.
            if (!thunkNames.insert(name).second) name = iface->GetName() + "." + name;
            auto symbol = module.declareFunction(cd->GetName() + "." + name + ".thunk", sig);
            thunks.push_back({symbol, function(method), adjustment, destructor, method->GetToken()});
            object.items.emplace_back(Relocation{symbol});
        };
        if (!iface->GetOwnMethods().empty()) {
            for (auto* method : iface->GetVtableMethods()) {
                auto* implementation = cd->FindMethodWithMangledName(method->GetMangledName());
                append(implementation, method->GetMangledName(), false);
            }
        }
        append(cd->GetDtor(), iface->GetName() + ".dtor.v", true);
    }
    module.data.push_back(std::move(object));
}

void Program::define(const Thunk& thunk) {
    auto& function = module.define(thunk.symbol);
    IRBuilder b(module, function);
    b.span = thunk.origin;
    auto args = function.params;
    if (args.empty()) error(b.span, "missing thunk receiver");
    args.front() = b.emit(Op::PtrAdd, T::Ptr, {args.front(), b.integer(thunk.adjustment)});
    auto result = b.call(thunk.target, args);
    b.ret(thunk.destructor ? args.front() : result);
}

Body::Body(Program& program, FunctionDecl* fd)
    : program(program), source(fd), function(program.module.define(fd->IsAsync() ? program.module.get(program.function(fd)).body : program.function(fd))),
      b(program.module, function) {
    b.span = fd->GetToken();
    if (program.debug) {
        debug = &program.debugFunctions.emplace_back();
        debug->file = fd->source_file();
        debug->name = fd->GetName();
        debug->symbol = program.module.get(function.symbol).name;
        debug->returnType = fd->GetReturnType()->GetName();
    }
    size_t i = 0;
    for (auto* param : fd->GetParams()) local(param, function.params.at(i++));
    locals(fd->GetBody());
    if (fd->GetName() == "__global_var_init") {
        for (auto* var : program.context.GetVarDecls())
            if (var->GetType()->IsStringTy())
                builtinCall("ds_store", T::Void, {b.address(program.globals.at(var)), b.null()});
    }
    statement(fd->GetBody());
    if (!b.terminated()) {
        // An exhaustive return can leave a whole chain of unreachable
        // blocks, e.g. the check and exit of a do-while that always returns.
        ControlFlow cfg(function);
        if (!cfg.reachable(b.current())) {
            for (auto& block : function.blocks)
                if (!cfg.reachable(block.id)) block.removed = true;
        } else if (fd->BodyResult()->IsVoidTy()) {
            b.ret();
        } else {
            error(fd->GetToken(), (fd->IsAsync() ? "ASYNC_RETURN: missing return value in " : "missing return value in ") + symbolName(fd));
        }
    }
    finishText();
    if (fd->IsAsync()) {
        for (auto& block : function.blocks)
            if (block.term.op == Op::Return) block.term.op = Op::TaskComplete;
    }
}

// String temporaries belong to a full expression. A lazily inserted entry
// mark dominates both arms of a conditional and isolates nested activations.
ValueId Body::builtinCall(const char* name, T result, std::vector<ValueId> args) {
    if (result == T::Ptr && !textMark) {
        Instruction mark;
        mark.op = Op::Call;
        mark.symbol = program.module.declareFunction("ds_mark", {T::I32, {}});
        mark.span = source->GetToken();
        mark.type = T::I32;
        mark.result = textMark = function.value(T::I32);
        auto& entry = function.get(function.entry).instructions;
        entry.insert(entry.begin(), mark);
    }
    Signature sig{result, {}};
    for (auto id : args) sig.params.push_back(function.type(id));
    auto symbol = program.module.declareFunction(name, sig);
    return b.call(symbol, std::move(args));
}

void Body::drainText() {
    if (textMark) builtinCall("ds_drain", T::Void, {textMark});
}

void Body::finishText() {
    // A compiler-generated manual String box is shared by the declaring
    // activation and each closure. Its last owner releases the synthetic box.
    std::vector<VarDecl*> boxes;
    if (!program.context.arc_enabled() && source->IsDtor() && source->GetMotherClass())
        for (auto* field : source->GetMotherClass()->GetOwnFields())
            if (field->capturedStringBox) boxes.push_back(field);
    if (!textMark && textSlots.empty() && boxes.empty() && boxedStrings.empty()) return;
    for (auto& block : function.blocks) {
        if (block.removed || block.term.op != Op::Return) continue;
        auto end = std::move(block.term);
        block.term = {};
        b.at(block.id);
        b.span = end.span;
        for (auto* box : boxes) builtinCall("ds_box_drop", T::Void, {read(field(receiver(), box))});
        for (auto slot : boxedStrings) builtinCall("ds_box_drop", T::Void, {b.load(slot)});
        for (auto slot : textSlots) builtinCall("ds_release", T::Void, {b.load(slot)});
        drainText();
        block.term = std::move(end);
    }
}

ValueId Body::stringify(ValueId input, Type* type) {
    if (type->IsStringTy()) return input;
    if (type->IsIntTy()) return builtinCall("ds_int", T::Ptr, {input});
    if (type->IsFloatTy()) return builtinCall("ds_float", T::Ptr, {input});
    if (type->IsBoolTy()) return builtinCall("ds_bool", T::Ptr, {input});
    error(b.span, "unsupported conversion to string");
}

ValueId Body::reflect(ExprNode* operand, Type* target, SourceSpan site) {
    auto input = value(operand);
    // A row of a flat multidimensional allocation is an interior address.
    // Its rank is static, but evaluating the base and index is observable.
    if (rows.count(input)) {
        auto* row = TypeEvaluator(&program.context).Evaluate(operand);
        if (!row || !row->IsArrayTy()) error(site, "missing array row type");
        int id = program.runtimeId(row);
        return b.integer(!target ? id : (target == program.context.GetObjectTy() || id == program.runtimeId(target)));
    }
    ValueId result;
    if (target) {
        auto expected = b.integer(program.runtimeId(target));
        result = builtinCall("dr_is", T::I32, {input, expected});
    } else {
        // Carry the call site even when debug files and .loc are disabled.
        auto& module = program.module;
        auto label = module.declareData("ds1lit_site" + std::to_string(module.data.size()));
        auto text = site.Filename() + ":" + std::to_string(site.Line()) + ":" + std::to_string(site.Column());
        module.data.push_back({label, {text}, 1, false});
        result = builtinCall("dr_type", T::I32, {input, b.address(label)});
    }
    // A direct new-expression has no variable to delete in manual mode.
    // Never consume a borrowed variable, field, index or function result.
    if (!program.context.arc_enabled() && dynamic_cast<NewOpNode*>(operand)) {
        if (TypeEvaluator(&program.context).Evaluate(operand)->IsClassTy())
            b.indirect(methodSlot(input, 0), {T::Void, {T::Ptr}}, {input});
        ownedCall(program.release, {input}, Ownership::Free);
    }
    return result;
}

ValueId Body::builtinOperation(ExprNode* node) {
    if (std::strcmp(node->builtinSymbol, "dr_type") == 0) {
        auto* method = static_cast<MemberRefNode*>(static_cast<FuncCallNode*>(node)->GetFuncExpr());
        return reflect(method->GetParentExpr(), nullptr, method->GetToken());
    }
    std::vector<ValueId> args;
    if (auto* call = dynamic_cast<FuncCallNode*>(node)) {
        if (auto* method = dynamic_cast<MemberRefNode*>(call->GetFuncExpr()))
            args.push_back(value(method->GetParentExpr()));
        for (auto* arg : call->GetArgs()->GetExprs()) args.push_back(value(arg));
    } else if (auto* index = dynamic_cast<ArrayRefNode*>(node)) {
        args.push_back(value(index->GetNameExpr()));
        args.push_back(value(index->GetIndexExpr()));
    } else {
        args.push_back(value(static_cast<MemberRefNode*>(node)->GetParentExpr()));
    }
    if (std::strcmp(node->builtinSymbol,"da_cancel") == 0)
        return builtinCall("da_v1", T::I32, {b.integer(DA_CANCEL),args.front(),b.integer(0),b.integer(0)});
    auto result = builtinCall(node->builtinSymbol, typeOf(node->builtinResult, b.span), std::move(args));
    if (std::strcmp(node->builtinSymbol, "dr_name") == 0)
        return builtinCall("ds_take", T::Ptr, {result});
    return result;
}

void Body::local(VarDecl* var, ValueId initial) {
    if (!var || slots.count(var)) return;
    Location location(b, var);
    const T type = typeOf(var->GetType(), b.span);
    const auto slot = b.slot(type, var->GetName(), program.debug);
    if (type == T::Ptr && program.context.arc_enabled() && var->GetType()->IsObjectTy())
        function.slots[slot.index].ownership = var->GetName() == "this" ?
            SlotOwnership::Borrowed : SlotOwnership::Owned;
    if (source->IsAsync() && !program.context.arc_enabled() && var->GetType()->IsObjectTy())
        function.slots[slot.index].manualObject = true;
    slots[var] = slot;
    if (var->GetType()->IsTaskTy()) {
        function.taskSlots[slot] = typeOf(var->GetType()->taskResult, b.span);
        if (initial) function.tasks[initial] = function.taskSlots[slot];
    }
    if (var->capturedStringBox && !program.context.arc_enabled()) boxedStrings.push_back(slot);
    if (var->GetType()->IsStringTy()) {
        textSlots.push_back(slot);
        if (source->IsAsync()) function.slots[slot.index].text = true;
        if (initial) builtinCall("ds_retain", T::Void, {initial});
    }
    if (debug) {
        auto& list = initial ? debug->params : debug->locals;
        list.push_back({var->GetName(), var->GetType()->GetName(), 4 * (slot.index + 1),
                        unsigned(var->GetToken().Line())});
    }
    if (!initial) {
        if (auto* array = dynamic_cast<ArrayType*>(var->GetType()); array && array->GetDimension() > 1) {
            reserveStrides(slot, array->GetDimension() - 1);
            for (auto stride : strideSlots.at(slot)) b.store(stride, b.integer(0));
        }
        if (type == T::Ptr) initial = b.null();
        else if (type == T::F32) initial = b.floating(0);
        else initial = b.integer(0);
    }
    b.store(slot, initial);
}

SlotId Body::manualSlot(FuncCallNode* call) {
    if (!program.context.arc_enabled() || !call || !call->GetArgs()) return {};
    auto* target = call->GetFuncDecl();
    if (!target || !target->IsIntrinsic() || call->GetArgs()->GetExprs().size() != 1) return {};
    auto name = target->GetName();
    if (name != "setref" && name != "decref" && name != "incref") return {};
    auto* arg = call->GetArgs()->GetExprs().front();
    while (auto* cast = dynamic_cast<CastNode*>(arg)) arg = cast->GetExpr();
    auto* local = dynamic_cast<VariableNode*>(arg);
    if (!local) return {};
    auto it = slots.find(local->GetVarDecl());
    return it == slots.end() ? SlotId{} : it->second;
}

// Slot declarations are collected once at entry. Initializer statements
// remain in their lexical blocks, including loop bodies.
void Body::locals(StmtNode* node) {
    if (!node) return;
    if (auto* block = dynamic_cast<BlockNode*>(node)) {
        for (auto* var : block->GetVarDecls()) local(var);
        for (auto* stmt : block->GetStmts()) locals(stmt);
    } else if (auto* branch = dynamic_cast<IfNode*>(node)) {
        locals(branch->GetThenBody());
        locals(branch->GetElseBody());
    } else if (auto* loop = dynamic_cast<ForNode*>(node)) {
        for (auto* var : loop->GetInitVarDecls()) local(var);
        locals(loop->GetBody());
    } else if (auto* loop = dynamic_cast<WhileNode*>(node)) {
        locals(loop->GetBody());
    } else if (auto* loop = dynamic_cast<DoWhileNode*>(node)) {
        locals(loop->GetBody());
    } else if (auto* sw = dynamic_cast<SwitchNode*>(node)) {
        for (auto* group : sw->GetCases()) locals(group);
        locals(sw->GetDefaultCase());
    } else if (auto* group = dynamic_cast<CaseNode*>(node)) {
        for (auto* var : group->GetVarDecls()) local(var);
        for (auto* stmt : group->GetStmts()) locals(stmt);
    } else if (auto* label = dynamic_cast<LabelNode*>(node)) {
        locals(label->GetStmt());
    } else if (auto* list = dynamic_cast<StmtListNode*>(node)) {
        for (auto* stmt : list->GetStmts()) locals(stmt);
    } else if (auto* expr = dynamic_cast<ExprStmtNode*>(node)) {
        auto* call = dynamic_cast<FuncCallNode*>(expr->GetExpr());
        auto slot = manualSlot(call);
        if (slot && !call->implicitArcCall) function.slots[slot.index].ownership = SlotOwnership::Manual;
        if (slot && call->GetFuncDecl()->GetName() != "incref" && !manualOwners.count(slot)) {
            auto owner = b.slot(T::Ptr);
            function.slots[owner.index].ownership = SlotOwnership::Manual;
            b.store(owner, b.load(slot));
            manualOwners[slot] = owner;
        }
    }
}

void Body::statements(const std::vector<StmtNode*>& list) {
    for (auto* stmt : list) {
        if (b.terminated()) break;
        statement(stmt);
    }
}

void Body::finalize(const std::vector<StmtNode*>& list) {
    auto* saved = debug;
    debug = nullptr;
    statements(list);
    debug = saved;
}

void Body::statement(StmtNode* node) {
    if (!node || b.terminated()) return;
    Location location(b, node);
    if (auto* block = dynamic_cast<BlockNode*>(node)) {
        statements(block->GetStmts());
        if (!b.terminated()) finalize(block->GetFinalizeActions());
        return;
    }
    if (debug && node->GetToken()) {
        b.breakpoint = true;
        debug->lines.insert(unsigned(b.span.Line()));
    }
    if (auto* expr = dynamic_cast<ExprStmtNode*>(node)) {
        if (expr->GetExpr()) expression(expr->GetExpr());
        if (!b.terminated()) drainText();
    } else if (auto* ret = dynamic_cast<ReturnNode*>(node)) {
        for (auto header : loopHeaders) function.get(header).forbidUnroll = true;
        auto result = ret->GetExpr() ? materialize(expression(ret->GetExpr())) : ValueId{};
        auto expected = typeOf(source->BodyResult(), b.span);
        if ((expected != T::Void) != bool(result)) {
            error(b.span, "invalid return type in " + symbolName(source) + ": expected " +
                  name(expected) + ", got " + name(result ? function.type(result) : T::Void));
        }
        if (result && (expected == T::Ptr || function.type(result) == T::Ptr)) {
            auto* actual = TypeEvaluator(&program.context).Evaluate(ret->GetExpr());
            bool text = source->BodyResult()->IsStringTy();
            if (actual && actual->IsStringTy() != text) error(b.span, "invalid string return");
            if (text) builtinCall("ds_retain", T::Void, {result});
        }
        if (result) result = convert(result, expected);
        if (strides.count(result)) error(b.span, "cannot return a multidimensional array without its strides");
        // Finalizers may call user code, including clearmem(). After the
        // unpin there is no collection point until the caller resumes.
        bool protect = result && source->BodyResult()->IsObjectTy();
        if (protect) pin(result);
        finalize(ret->GetFinalizeActions());
        if (protect) unpin(result);
        b.ret(result);
    } else if (auto* jump = dynamic_cast<BreakNode*>(node)) {
        for (auto header : loopHeaders) function.get(header).forbidUnroll = true;
        if (breaks.empty()) error(b.span, "A break requires an enclosing loop or switch.");
        finalize(jump->GetFinalizeActions());
        b.jump(breaks.back());
    } else if (auto* next = dynamic_cast<ContinueNode*>(node)) {
        for (auto header : loopHeaders) function.get(header).forbidUnroll = true;
        if (continues.empty()) error(b.span, "A continue requires an enclosing loop.");
        finalize(next->GetFinalizeActions());
        b.jump(continues.back());
    } else if (auto* branch = dynamic_cast<IfNode*>(node)) {
        if (branch->IsArcDeleteGuard()) {
            // ParseDelete keeps the historical guard in the syntax tree.
            // The VM checks ownership after evaluating the target once.
            statement(branch->GetThenBody());
            return;
        }
        auto yes = b.block(), no = b.block();
        condition(branch->GetCond(), yes, no);
        b.at(yes);
        statement(branch->GetThenBody());
        auto endYes = b.current();
        bool fallsThrough = !b.terminated();
        b.at(no);
        statement(branch->GetElseBody());
        if (fallsThrough || !b.terminated()) {
            auto join = b.block();
            jumpIfOpen(join);
            b.at(endYes);
            jumpIfOpen(join);
            b.at(join);
        }
    } else if (auto* stmt = dynamic_cast<ForNode*>(node)) {
        for (auto* init : stmt->GetInitExprs()) expression(init);
        loop(stmt->GetCond(), stmt->GetBody(), stmt->GetInc(), false);
        finalize(stmt->GetFinalizeActions());
    } else if (auto* stmt = dynamic_cast<WhileNode*>(node)) {
        loop(stmt->GetCond(), stmt->GetBody(), nullptr, false);
    } else if (auto* stmt = dynamic_cast<DoWhileNode*>(node)) {
        loop(stmt->GetCond(), stmt->GetBody(), nullptr, true);
    } else if (auto* sw = dynamic_cast<SwitchNode*>(node)) {
        selection(sw);
    } else if (auto* group = dynamic_cast<CaseNode*>(node)) {
        statements(group->GetStmts());
        if (!b.terminated()) finalize(group->GetFinalizeActions());
    } else if (auto* label = dynamic_cast<LabelNode*>(node)) {
        statement(label->GetStmt());
    } else if (auto* del = dynamic_cast<DeleteOpNode*>(node)) {
        destroy(del);
    } else if (auto* list = dynamic_cast<StmtListNode*>(node)) {
        statements(list->GetStmts());
    } else {
        error(b.span, "unsupported statement kind " + std::to_string(int(node->GetNodeKind())));
    }
}

void Body::loop(ExprNode* cond, StmtNode* body, StmtNode* update, bool post) {
    auto check = b.block(), run = b.block(), done = b.block();
    for (auto header : loopHeaders) function.get(header).forbidUnroll = true;
    function.get(check).forbidUnroll = post || !loopHeaders.empty();
    loopHeaders.push_back(check);
    auto step = update ? b.block() : check;
    b.jump(post ? run : check);
    b.at(check);
    if (cond) condition(cond, run, done);
    else b.jump(run);
    breaks.push_back(done);
    continues.push_back(step);
    b.at(run);
    drainText();
    statement(body);
    jumpIfOpen(step);
    if (update) {
        b.at(step);
        statement(update);
        jumpIfOpen(check);
    }
    continues.pop_back();
    loopHeaders.pop_back();
    breaks.pop_back();
    b.at(done);
    drainText();
}

void Body::selection(SwitchNode* node) {
    auto selected = value(node->GetCond());
    auto groups = node->GetCases();
    if (auto* otherwise = node->GetDefaultCase()) {
        auto it = std::find_if(groups.begin(), groups.end(), [otherwise](CaseNode* group) {
            return group->GetToken().begin > otherwise->GetToken().begin;
        });
        groups.insert(it, otherwise);
    }
    auto done = b.block(), miss = done;
    std::vector<BlockId> blocks;
    for (auto* group : groups) {
        auto target = b.block();
        blocks.push_back(target);
        if (group == node->GetDefaultCase()) miss = target;
        for (auto* stmt : group->GetLabels()) {
            auto* label = static_cast<LabelNode*>(stmt);
            if (!label->GetExprName()) continue;
            auto next = b.block();
            auto key = value(label->GetExprName());
            auto* type = TypeEvaluator(&program.context).Evaluate(node->GetCond());
            auto equal = type && type->IsStringTy() ? builtinCall("ds_equal", T::I32, {selected, key})
                                                    : binary(Bin::eEqual, selected, key);
            b.branch(equal, target, next);
            b.at(next);
        }
    }
    b.jump(miss);
    breaks.push_back(done);
    for (size_t i = 0; i < groups.size(); ++i) {
        b.at(blocks[i]);
        statement(groups[i]);
        jumpIfOpen(i + 1 < groups.size() ? blocks[i + 1] : done);
    }
    breaks.pop_back();
    b.at(done);
}

void Body::reserveStrides(SlotId slot, size_t count) {
    auto& shape = strideSlots[slot];
    for (size_t i = 0; i < count; ++i) shape.push_back(b.slot(T::I32));
}

void Body::pin(ValueId object) {
    if (object && program.context.arc_enabled()) ownedCall(program.pin, {object}, Ownership::Pin);
}

void Body::unpin(ValueId object) {
    if (object && program.context.arc_enabled()) ownedCall(program.unpin, {object}, Ownership::Unpin);
}

ValueId Body::read(const Place& place) {
    if (auto slot = std::get_if<SlotId>(&place.location)) {
        auto pointer = b.load(*slot);
        if (auto shape = strideSlots.find(*slot); shape != strideSlots.end())
            for (auto stride : shape->second) strides[pointer].push_back(b.load(stride));
        return pointer;
    }
    return b.emit(Op::Load, place.type, {std::get<ValueId>(place.location)});
}

void Body::write(const Place& place, ValueId val) {
    auto slot = std::get_if<SlotId>(&place.location);
    if (place.text) {
        if (!slot) {
            builtinCall("ds_store", T::Void, {std::get<ValueId>(place.location), val});
            return;
        }
        builtinCall("ds_retain", T::Void, {val});
        builtinCall("ds_release", T::Void, {b.load(*slot)});
    }
    auto shape = strides.find(val);
    if (slot && strideSlots.count(*slot)) {
        const auto& dest = strideSlots.at(*slot);
        if (!nulls.count(val) && (shape == strides.end() || shape->second.size() != dest.size()))
            error(b.span, "missing multidimensional array strides in assignment");
        for (size_t i = 0; i < dest.size(); ++i)
            b.store(dest[i], shape == strides.end() ? b.integer(0) : shape->second[i]);
    } else if (shape != strides.end()) {
        // The object/FFI ABI transports only the pointer. A field or global
        // can represent a direct allocation with a statically known shape.
        if (!place.array || !allocations.count(val) || allocations.at(val) != place.array ||
            place.array->GetStep(1) <= 0)
            error(b.span, "cannot store a multidimensional array without its strides");
    }
    if (slot) {
        b.store(*slot, val);
        if (auto it = manualOwners.find(*slot); it != manualOwners.end())
            b.store(it->second, val);
    }
    else b.emit(Op::Store, T::Void, {std::get<ValueId>(place.location), val});
}

ValueId Body::offset(ValueId base, int displacement) {
    return b.emit(Op::PtrAdd, T::Ptr, {base, b.integer(displacement)});
}

ValueId Body::receiver() {
    if (!source->GetMotherClass() || source->GetParams().empty())
        error(b.span, "missing implicit receiver");
    return b.load(slots.at(source->GetParams().front()));
}

ValueId Body::methodSlot(ValueId object, int index) {
    if (index < 0) error(b.span, "method has no vtable index");
    // The DVM indirect call itself reads the instruction index from this slot.
    auto table = b.emit(Op::Load, T::Ptr, {offset(object, -12)});
    return offset(table, index * 4);
}

Place Body::field(ValueId object, VarDecl* var) {
    auto* owner = var->GetMotherClass();
    if (!owner) error(b.span, "unresolved field " + var->GetName());
    int displacement = owner->GetFieldOffset(var->GetName());
    if (displacement < 0) error(b.span, "invalid field offset for " + var->GetName());
    return {typeOf(var->GetType(), b.span), offset(object, displacement),
            dynamic_cast<ArrayType*>(var->GetType()), object, var->GetType()->IsStringTy()};
}

Operand Body::reference(LHSNode* node) {
    auto* var = node->GetVarDecl();
    // A variable of enum type carries both declarations. Only an enum
    // constant has no variable storage.
    if (auto* enumeration = node->GetEnumDecl(); enumeration && !var) {
        auto* item = enumeration->GetEnum(node->GetName());
        if (!item) error(b.span, "invalid enum member " + node->GetName());
        return value(item->GetValue());
    }
    if (!var) error(b.span, "unresolved reference " + node->GetName());
    if (auto* array = dynamic_cast<ArrayRefNode*>(node)) {
        auto* type = dynamic_cast<ArrayType*>(var->GetType());
        if (!type) error(b.span, "expected array reference");
        auto base = value(array->GetNameExpr());
        auto owner = rows.count(base) ? rows.at(base) : base;
        pin(owner);
        auto index = value(array->GetIndexExpr());
        unpin(owner);
        int dim = array->GetDimension();
        auto shape = strides.find(base);
        ValueId stride;
        if (shape != strides.end()) {
            stride = shape->second.front();
        } else {
            int step = type->GetStep(dim);
            if (step <= 0) error(b.span, "missing multidimensional array stride for " + var->GetName());
            stride = b.integer(step * 4);
        }
        auto offset = program.native
            ? b.call(program.module.declareFunction("$native.index", {T::I32,{T::Ptr,T::I32,T::I32,T::I32}}),
                     {base,index,stride,b.integer(dim-1)})
            : b.emit(Op::Mul, T::I32, {index,stride});
        auto address = b.emit(Op::PtrAdd, T::Ptr, {base,offset});
        if (!program.native && type->GetDimension() == 1 && type->GetOriginTy()->IsIntTy()) {
            b.last().jitArrayElement = true;
            if (auto *literal = dynamic_cast<IntegerLiteralNode*>(array->GetIndexExpr())) {
                b.last().jitLiteralIndex = true;
                b.last().jitIndex = literal->GetValue();
            }
        }
        if (shape != strides.end() && shape->second.size() > 1)
            strides[address].assign(shape->second.begin() + 1, shape->second.end());
        if (dim < type->GetDimension()) {
            rows[address] = owner;
            return address;
        }
        return Place{typeOf(type->GetOriginTy(), b.span), address, nullptr, owner, type->GetOriginTy()->IsStringTy()};
    }
    if (auto* member = dynamic_cast<MemberRefNode*>(node))
        return field(value(member->GetParentExpr()), var);
    auto* variable = static_cast<VariableNode*>(node);
    if (variable->GetThis() && node->GetName() != "this") return field(receiver(), var);
    auto type = typeOf(var->GetType(), b.span);
    if (auto it = slots.find(var); it != slots.end()) return Place{type, it->second, nullptr, {}, var->GetType()->IsStringTy()};
    if (auto it = program.globals.find(var); it != program.globals.end())
        return Place{type, b.address(it->second), dynamic_cast<ArrayType*>(var->GetType()), {}, var->GetType()->IsStringTy()};
    if (node->GetName() == "this") return receiver();
    error(b.span, "no storage for " + node->GetName() + " in " + symbolName(source));
}

ValueId Body::materialize(const Operand& result) {
    if (auto* id = std::get_if<ValueId>(&result)) return *id;
    const auto& place = std::get<Place>(result);
    auto loaded = read(place);
    return place.text ? builtinCall("ds_hold", T::Ptr, {loaded}) : loaded;
}

Place Body::place(ExprNode* expr) {
    auto result = expression(expr);
    if (auto* storage = std::get_if<Place>(&result)) return *storage;
    error(b.span, "expected assignable expression");
}

ValueId Body::value(ExprNode* expr) {
    if (!expr) error(b.span, "missing expression");
    Location location(b, expr);
    auto result = materialize(expression(expr));
    if (!result) error(b.span, "void expression used as a value");
    if (source->IsAsync() && function.type(result) == T::Ptr) {
        auto* type = TypeEvaluator(&program.context).Evaluate(expr);
        if (type && type->IsStringTy()) function.managedValues[result] = DA_STRING;
        if (type && type->IsObjectTy()) {
            if (program.context.arc_enabled()) function.managedValues[result] = DA_OBJECT;
            else function.manualObjects.insert(result);
        }
    }
    return result;
}

Operand Body::expression(ExprNode* expr) {
    if (!expr) error(b.span, "missing expression");
    Location location(b, expr);
    if (expr->builtinSymbol) return builtinOperation(expr);
    if (auto* overloaded = expr->GetOperatorCall()) return call(overloaded);
    switch (expr->GetNodeKind()) {
    case Kind::eAwaitNode: {
        auto* wait = static_cast<AwaitNode*>(expr);
        auto* result = TypeEvaluator(&program.context).Evaluate(wait);
        auto handle = value(wait->GetExpr());
        function.tasks[handle] = typeOf(result, b.span);
        return b.emit(Op::Await, typeOf(result, b.span), {handle});
    }
    case Kind::eTypeOfNode:
        return b.integer(program.runtimeId(static_cast<TypeOfNode*>(expr)->GetTypeNode()->GetType()));
    case Kind::eIsNode: {
        auto* test = static_cast<IsNode*>(expr);
        return reflect(test->GetExpr(), test->GetTypeNode()->GetType(), expr->GetToken());
    }
    case Kind::eIntegerLiteralNode: return b.integer(static_cast<IntegerLiteralNode*>(expr)->GetValue());
    case Kind::eBoolLiteralNode: return b.integer(static_cast<BoolLiteralNode*>(expr)->GetValue());
    case Kind::eFloatLiteralNode: return b.floating(static_cast<FloatLiteralNode*>(expr)->GetValue());
    case Kind::eNullLiteralNode: {
        auto nil = b.null();
        nulls.insert(nil);
        return nil;
    }
    case Kind::eStringLiteralNode: {
        auto it = program.strings.find(static_cast<StringLiteralNode*>(expr)->GetConstantIndex());
        if (it == program.strings.end()) error(b.span, "unresolved string literal");
        return b.address(it->second);
    }
    case Kind::eEnumConstantNode: return value(static_cast<EnumConstantNode*>(expr)->GetValue());
    case Kind::eVariableNode: case Kind::eMemberRefNode: case Kind::eArrayRefNode:
        return reference(static_cast<LHSNode*>(expr));
    case Kind::eAssignNode: {
        auto* assign = static_cast<AssignNode*>(expr);
        auto target = place(assign->GetLHS());
        bool arc = program.context.arc_enabled() && assign->DoArc();
        pin(target.owner);
        auto rhs = convert(value(assign->GetRHS()), target.type);
        if (arc) ownedCall(program.incref, {rhs}, Ownership::Retain);
        // The RHS may have replaced the contents of this exact slot.
        ValueId old;
        if (arc) {
            auto* slot = std::get_if<SlotId>(&target.location);
            old = slot && manualOwners.count(*slot) ? b.load(manualOwners.at(*slot)) : read(target);
        }
        if (!program.context.arc_enabled()) {
            auto* left = dynamic_cast<LHSNode*>(assign->GetLHS());
            if (left && left->GetVarDecl() && left->GetVarDecl()->capturedStringBox)
                builtinCall("ds_box_keep", T::Void, {rhs});
        }
        write(target, rhs);
        if (arc) ownedCall(program.decref, {old}, Ownership::Release);
        unpin(target.owner);
        return rhs;
    }
    case Kind::eOpAssignNode: {
        auto* assign = static_cast<OpAssignNode*>(expr);
        auto target = place(assign->GetLHS());
        pin(target.owner);
        auto lhs = materialize(target);
        auto rhs = value(assign->GetRHS());
        ValueId result;
        if (target.text) {
            rhs = stringify(rhs, TypeEvaluator(&program.context).Evaluate(assign->GetRHS()));
            result = builtinCall("ds_concat", T::Ptr, {lhs, rhs});
        } else result = convert(binary(assign->GetOp(), lhs, rhs), target.type);
        write(target, result);
        unpin(target.owner);
        return result;
    }
    case Kind::eBinaryOpNode: {
        auto* op = static_cast<BinaryOpNode*>(expr);
        if (op->GetOp() == Bin::eLogicalAnd || op->GetOp() == Bin::eLogicalOr)
            return choice(expr);
        if (op->GetOp() == Bin::ePlus) {
            auto* left = dynamic_cast<StringLiteralNode*>(op->GetLHS());
            auto* right = dynamic_cast<StringLiteralNode*>(op->GetRHS());
            if (left && right) {
                auto& module = program.module;
                auto symbol = module.declareData("ds1lit_fold" + std::to_string(module.data.size()));
                module.data.push_back({symbol, {decode(left) + decode(right)}, 1, false});
                return b.address(symbol);
            }
        }
        auto lhs = value(op->GetLHS());
        auto rhs = value(op->GetRHS());
        if (function.type(lhs) == T::Ptr || function.type(rhs) == T::Ptr) {
            TypeEvaluator te(&program.context);
            auto* left = te.Evaluate(op->GetLHS());
            auto* right = te.Evaluate(op->GetRHS());
            if ((left && left->IsStringTy()) || (right && right->IsStringTy())) {
                if (op->GetOp() == Bin::ePlus) {
                    lhs = stringify(lhs, left);
                    rhs = stringify(rhs, right);
                    return builtinCall("ds_concat", T::Ptr, {lhs, rhs});
                }
                auto same = builtinCall("ds_equal", T::I32, {lhs, rhs});
                return op->GetOp() == Bin::eEqual ? same : b.compare(Predicate::Eq, same, b.integer(0));
            }
        }
        return binary(op->GetOp(), lhs, rhs);
    }
    case Kind::eUnaryOpNode: {
        auto* op = static_cast<UnaryOpNode*>(expr);
        if (op->GetOp() == Bin::eLogicalNot) return choice(expr);
        auto input = value(op->GetExpr());
        if (op->GetOp() == Bin::ePlus) return input;
        if (op->GetOp() == Bin::eMinus) return b.emit(Op::Neg, function.type(input), {input});
        if (op->GetOp() == Bin::eBitNot) return b.emit(Op::Not, T::I32, {input});
        error(b.span, "unsupported unary operator");
    }
    case Kind::eSuffixOpNode: {
        auto* op = static_cast<SuffixOpNode*>(expr);
        auto target = place(op->GetExpr());
        auto old = read(target);
        auto step = target.type == T::F32 ? b.floating(1) : b.integer(1);
        write(target, binary(op->GetOp(), old, step));
        return old;
    }
    case Kind::eCastNode: return cast(static_cast<CastNode*>(expr));
    case Kind::eCondExprNode: {
        auto* cond = static_cast<CondExprNode*>(expr);
        return choice(cond->GetCond(), cond->GetThenExpr(), cond->GetElseExpr());
    }
    case Kind::eFuncCallNode: return call(static_cast<FuncCallNode*>(expr));
    case Kind::eNewOpNode: return create(static_cast<NewOpNode*>(expr));
    case Kind::eClosureNode: return value(static_cast<ClosureNode*>(expr)->GetNewClosureExpr());
    case Kind::eExprListNode: {
        Operand result = ValueId{};
        for (auto* item : static_cast<ExprListNode*>(expr)->GetExprs()) result = expression(item);
        return result;
    }
    case Kind::eStmtExprNode:
        statement(static_cast<StmtExprNode*>(expr)->GetStmt());
        return ValueId{};
    default: error(b.span, "unsupported expression kind " + std::to_string(int(expr->GetNodeKind())));
    }
}

ValueId Body::convert(ValueId v, T type) {
    if (!v) error(b.span, "void value used in conversion");
    T from = function.type(v);
    if (from == type) return v;
    if (from == T::F32 && type == T::I32) return b.emit(Op::FloatToInt, type, {v});
    if (from == T::I32 && type == T::F32) return b.emit(Op::IntToFloat, type, {v});
    if ((from == T::I32 && type == T::Ptr) || (from == T::Ptr && type == T::I32))
        return b.emit(Op::BitCast, type, {v});
    error(b.span, "invalid conversion from " + std::string(name(from)) + " to " + name(type));
}

ValueId Body::cast(CastNode* node) {
    auto* target = node->GetCastType()->GetType();
    auto input = value(node->GetExpr());
    if (auto* destination = dynamic_cast<ClassType*>(target)) {
        auto* sourceType = TypeEvaluator(&program.context).Evaluate(node->GetExpr());
        auto* from = dynamic_cast<ClassType*>(sourceType);
        if (from && destination->IsInterface() && from != destination) {
            int index = from->GetClassDecl()->GetInterfaceIndex(destination->GetClassDecl());
            if (index < 0) error(b.span, "unresolved interface " + destination->GetName());
            // Null has no interface header and must stay at address zero.
            auto present = b.compare(Predicate::Ne, input, b.null());
            auto adjustment = b.emit(Op::Mul, T::I32, {present, b.integer(-4 * (index + 1))});
            return b.emit(Op::PtrAdd, T::Ptr, {input, adjustment});
        }
    }
    if (target->IsStringTy())
        return stringify(input, TypeEvaluator(&program.context).Evaluate(node->GetExpr()));
    return convert(input, typeOf(target, b.span));
}

ValueId Body::binary(Bin op, ValueId lhs, ValueId rhs) {
    T left = function.type(lhs), right = function.type(rhs);
    if (left != right) {
        auto common = left == T::F32 || right == T::F32 ? T::F32 : T::Ptr;
        lhs = convert(lhs, common);
        rhs = convert(rhs, common);
    }
    Op opcode;
    switch (op) {
    case Bin::ePlus: case Bin::ePlusAssign: case Bin::eUnaryAdd: opcode = Op::Add; break;
    case Bin::eMinus: case Bin::eMinusAssign: case Bin::eUnarySub: opcode = Op::Sub; break;
    case Bin::eMul: case Bin::eMulAssign: opcode = Op::Mul; break;
    case Bin::eDiv: case Bin::eDivAssign: opcode = Op::Div; break;
    case Bin::eMod: case Bin::eModAssign: opcode = Op::Rem; break;
    case Bin::eBitAnd: case Bin::eBitAndAssign: opcode = Op::And; break;
    case Bin::eBitOr: case Bin::eBitOrAssign: opcode = Op::Or; break;
    case Bin::eBitXor: case Bin::eBitXorAssign: opcode = Op::Xor; break;
    case Bin::eBitLShift: case Bin::eBitLShiftAssign: opcode = Op::Shl; break;
    case Bin::eBitRShift: case Bin::eBitRShiftAssign: opcode = Op::Shr; break;
    case Bin::eEqual: return b.compare(Predicate::Eq, lhs, rhs);
    case Bin::eNotEqual: return b.compare(Predicate::Ne, lhs, rhs);
    case Bin::eLT: return b.compare(Predicate::Lt, lhs, rhs);
    case Bin::eLE: return b.compare(Predicate::Le, lhs, rhs);
    case Bin::eGT: return b.compare(Predicate::Gt, lhs, rhs);
    case Bin::eGE: return b.compare(Predicate::Ge, lhs, rhs);
    default: error(b.span, "unsupported binary operator");
    }
    return b.emit(opcode, function.type(lhs), {lhs, rhs});
}

void Body::condition(ExprNode* node, BlockId yes, BlockId no) {
    Location location(b, node);
    // User-defined && and || evaluate both operands, including in a branch.
    if (auto* overloaded = node->GetOperatorCall()) return condition(overloaded, yes, no);
    if (auto* constant = dynamic_cast<BoolLiteralNode*>(node))
        return b.jump(constant->GetValue() ? yes : no);
    if (auto* test = dynamic_cast<BinaryOpNode*>(node)) {
        auto op = test->GetOp();
        if (op == Bin::eLogicalAnd || op == Bin::eLogicalOr) {
            auto next = b.block();
            if (op == Bin::eLogicalAnd) condition(test->GetLHS(), next, no);
            else condition(test->GetLHS(), yes, next);
            b.at(next);
            return condition(test->GetRHS(), yes, no);
        }
    }
    if (auto* unary = dynamic_cast<UnaryOpNode*>(node); unary && unary->GetOp() == Bin::eLogicalNot)
        return condition(unary->GetExpr(), no, yes);
    auto result = value(node);
    if (function.type(result) == T::Ptr) result = b.compare(Predicate::Ne, result, b.null());
    else if (function.type(result) == T::F32) result = b.compare(Predicate::Ne, result, b.floating(0));
    b.branch(result, yes, no);
}

ValueId Body::choice(ExprNode* test, ExprNode* yes, ExprNode* no) {
    auto thenBlock = b.block(), elseBlock = b.block(), join = b.block();
    condition(test, thenBlock, elseBlock);
    b.at(thenBlock);
    auto a = yes ? value(yes) : b.integer(1);
    auto endYes = b.current();
    b.at(elseBlock);
    auto z = no ? value(no) : b.integer(0);
    T type = function.type(a);
    if (function.type(z) == T::F32 || function.type(z) == T::Ptr) type = function.type(z);
    auto slot = b.slot(type);
    if (type == T::Ptr) function.slots[slot.index].ownership = SlotOwnership::Borrowed;
    if (strides.count(a) || strides.count(z))
        reserveStrides(slot, strides.at(strides.count(a) ? a : z).size());
    write({type, slot}, convert(z, type));
    b.jump(join);
    b.at(endYes);
    write({type, slot}, convert(a, type));
    b.jump(join);
    b.at(join);
    return read({type, slot});
}

std::vector<ValueId> Body::arguments(ExprListNode* list, ValueId self, FunctionDecl* target) {
    std::vector<Operand> pending;
    std::vector<ValueId> protectedArgs;
    const auto& params = target->GetParams();
    if (params.size() != (self ? 1 : 0) + (list ? list->GetExprs().size() : 0))
        error(b.span, "incorrect number of arguments in " + symbolName(source));
    if (self) pending.emplace_back(self);
    if (list) {
        for (auto* arg : list->GetExprs()) {
            auto* type = params[pending.size()]->GetType();
            bool owned = program.context.arc_enabled() && type->IsObjectTy();
            if (isOperator(target) || owned || type->IsStringTy()) pending.emplace_back(value(arg));
            else pending.push_back(expression(arg));
            if (pending.size() == params.size()) continue;
            // Preserve an already evaluated reference or the container of
            // a deferred scalar load across calls in the following arguments.
            auto* place = std::get_if<Place>(&pending.back());
            auto owner = owned ? std::get<ValueId>(pending.back()) : place ? place->owner : ValueId{};
            if (owner) {
                pin(owner);
                protectedArgs.push_back(owner);
            }
        }
    }
    std::vector<ValueId> result;
    // Compatibility: pair(i, i++) with i=3 reads the first argument after
    // performing the increment, yielding 4,3. Computed operands stay frozen.
    for (size_t i = 0; i < pending.size(); ++i) {
        auto input = materialize(pending[i]);
        result.push_back(convert(input, typeOf(params[i]->GetType(), b.span)));
    }
    // Parameter retains run at function entry before user code. Nothing
    // can collect between these unpins and those retains. The receiver is
    // borrowed and stays pinned throughout the entire call.
    for (auto object : protectedArgs) unpin(object);
    return result;
}

void checkFormat(ExprListNode* args) {
    if (!args || args->GetExprs().empty()) return;
    auto* literal = dynamic_cast<StringLiteralNode*>(args->GetExprs().front());
    if (!literal) return;
    auto format = decode(literal);
    int integers = 0, floats = 0;
    for (size_t i = 0; i < format.size() && format[i]; ++i) {
        if (format[i] != '%') continue;
        if (++i == format.size() || !format[i]) error(literal->GetToken(), "incomplete printf format");
        if (format[i] == 'f') ++floats;
        else if (format[i] == 'd' || format[i] == 's' || format[i] == 'c') ++integers;
    }
    if (integers > 5 || floats > 5)
        error(literal->GetToken(), "printf supports at most 5 integer/reference and 5 float arguments");
}

ValueId Body::call(FuncCallNode* node) {
    auto* target = node->GetFuncDecl();
    if (auto* closure = node->GetClosureVarDecl()) {
        auto* type = dynamic_cast<ClassType*>(closure->GetType());
        if (!type || !type->GetClassDecl()) error(b.span, "unresolved closure");
        target = type->GetClassDecl()->FindMethod("func");
    }
    if (!target) error(b.span, "unresolved function call");
    if (target->IsIntrinsic() && target->GetName() == "printf") checkFormat(node->GetArgs());
    auto sig = signature(target);
    ValueId self, indirect;
    if (auto* owner = target->GetMotherClass()) {
        if (auto* member = dynamic_cast<MemberRefNode*>(node->GetFuncExpr()))
            self = value(member->GetParentExpr());
        else self = receiver();
        if (!node->qualifiedAncestor && !target->IsCtor() && !target->IsDtor())
            indirect = methodSlot(self, owner->GetMethodIndex(target->GetMangledName()));
    }
    pin(self);
    auto args = arguments(node->GetArgs(), self, target);
    auto result = indirect ? b.indirect(indirect, sig, std::move(args))
                           : b.call(program.function(target), std::move(args));
    if (target->GetReturnType()->IsTaskTy())
        function.tasks[result] = typeOf(target->GetReturnType()->taskResult, b.span);
    if (!indirect) {
        const auto& name = target->GetName();
        if (node->implicitArcCall && target->IsIntrinsic() && name == "incref")
            b.last().ownership = Ownership::Retain;
        else if (!self && name == "clearmem")
            b.last().ownership = Ownership::Collect;
        else if (target->IsIntrinsic()) {
            if (name == "refcnt" || name == "vtnum") b.last().ownership = Ownership::Observe;
            else if (name == "incref" || name == "decref" || name == "setref" ||
                     name == "vmalloc" || name == "vmfree" || name == "deadmem" ||
                     name == "reg_deadmem") b.last().ownership = Ownership::Manual;
        }
    }
    if (target->GetReturnType()->IsStringTy())
        result = builtinCall("ds_take", T::Ptr, {result});
    unpin(self);
    auto slot = manualSlot(node);
    if (auto it = manualOwners.find(slot); it != manualOwners.end()) {
        // setref leaves a borrowed pointer. A matching explicit decref
        // can release the last reference before scope exit or reassignment.
        if (target->GetName() == "setref") b.store(it->second, b.null());
        else if (target->GetName() == "incref") b.store(it->second, b.load(slot));
        else {
            auto released = b.block(), done = b.block();
            auto count = ownedCall(program.refcnt, {b.load(slot)}, Ownership::Observe);
            b.branch(b.compare(Predicate::Eq, count, b.integer(0)), released, done);
            b.at(released);
            b.store(it->second, b.null());
            b.jump(done);
            b.at(done);
        }
    }
    return result;
}

ValueId Body::create(NewOpNode* node) {
    auto* typeNode = dynamic_cast<TypeNode*>(node->GetTypeExpr());
    if (!typeNode || !typeNode->GetType()) error(b.span, "unresolved allocation type");
    auto* type = typeNode->GetType();
    auto allocate = [&](ValueId bytes, int tables) {
        std::vector<ValueId> args{bytes, b.integer(tables)};
        if (program.context.reflection) args.push_back(b.integer(program.runtimeId(type)));
        return ownedCall(program.allocate, std::move(args), Ownership::Allocate);
    };
    auto* init = dynamic_cast<ExprListNode*>(node->GetInitExpr());
    if (auto* array = dynamic_cast<ArrayType*>(type)) {
        // One word per element, including when elements are object references.
        std::vector<ArrayType*> dimensions;
        for (auto* dim = array; dim; dim = dynamic_cast<ArrayType*>(dim->GetBaseTy()))
            dimensions.push_back(dim);
        auto bytes = b.integer(4);
        std::vector<ValueId> sizes;
        for (auto it = dimensions.rbegin(); it != dimensions.rend(); ++it) {
            auto* length = (*it)->GetLengthExpr();
            sizes.push_back(length ? value(length) : b.integer((*it)->GetLength()));
        }
        // Evaluate extents left to right once, then form byte strides from
        // the innermost dimension out. The final stride is always four.
        std::vector<ValueId> steps(sizes.size());
        for (size_t i = sizes.size(); i-- > 0;) {
            steps[i] = bytes;
            bytes = program.native
                ? b.call(program.module.declareFunction("$native.size", {T::I32,{T::I32,T::I32}}), {sizes[i],bytes})
                : b.emit(Op::Mul, T::I32, {bytes, sizes[i]});
        }
        auto object = allocate(bytes, 0);
        if (!program.native && dimensions.size() == 1 && array->GetOriginTy()->IsIntTy()) {
            auto *length = array->GetLengthExpr();
            auto *literal = dynamic_cast<IntegerLiteralNode*>(length);
            int count = literal ? literal->GetValue() : length ? 0 : array->GetLength();
            if (count > 0 && count <= INT32_MAX / 4) b.last().jitArrayCount = count;
        }
        if (program.native && sizes.size() > 1) {
            Signature shape{T::Void,{T::Ptr}};
            shape.params.insert(shape.params.end(),sizes.size(),T::I32);
            std::vector<ValueId> args{object};
            args.insert(args.end(),sizes.begin(),sizes.end());
            b.call(program.module.declareFunction("$native.shape." + std::to_string(sizes.size()),shape),std::move(args));
        }
        if (program.context.arc_enabled() && array->GetOriginTy()->IsObjectTy()) {
            auto count = b.emit(Op::Div, T::I32, {bytes, b.integer(4)});
            ownedCall(program.registerArray, {object, count}, Ownership::RegisterArray);
        }
        if (init) {
            pin(object);
            initialize(array, init, object, steps, 0);
            unpin(object);
        }
        if (steps.size() > 1) {
            strides[object].assign(steps.begin(), steps.end() - 1);
            allocations[object] = array;
        }
        return object;
    }

    auto* cd = program.context.FindClassDecl(type->GetName());
    if (!cd || cd->IsInterface()) error(b.span, "invalid class allocation " + type->GetName());
    int size = std::max(4, std::max(type->GetSize(), int(cd->GetAllFields().size()) * 4));
    auto object = allocate(b.integer(size), 1 + int(cd->GetInterfaces().size()));
    const auto implicit = [](FunctionDecl* fd) {
        return fd && fd->implicitSpecialMember && fd->GetBody() &&
               fd->GetBody()->GetStmts().empty() && fd->GetBody()->GetVarDecls().empty();
    };
    bool plain = program.context.arc_enabled() && !type->IsClosureTy() &&
                 !cd->GetBaseClass() && cd->GetInterfaces().empty() &&
                 implicit(node->GetCtorDecl()) && implicit(cd->GetDtor());
    for (auto* field : cd->GetOwnFields()) {
        auto* t = field->GetType();
        if (!(t->IsIntTy() || t->IsFloatTy() || t->IsBoolTy()) || field->GetInitializer() || field->IsCaptured())
            plain = false;
    }
    // Frame objects have no type header. Keep observable allocations on the heap.
    if (plain && !program.context.reflection) b.last().stackBytes = size;
    if (auto it = program.tables.find(cd); it != program.tables.end()) {
        const auto& table = it->second;
        auto start = b.address(table.symbol);
        int position = -12;
        for (int adjustment : table.offsets) {
            auto pointer = adjustment ? offset(start, adjustment) : start;
            b.emit(Op::Store, T::Void, {offset(object, position), pointer});
            b.last().ownership = Ownership::InitVtable;
            position -= 4;
        }
    }
    if (auto* ctor = node->GetCtorDecl()) {
        pin(object);
        auto args = arguments(init, object, ctor);
        b.call(program.function(ctor), std::move(args));
        if (implicit(ctor)) b.last().ownership = Ownership::DefaultCtor;
        unpin(object);
    }
    return object;
}

void Body::initialize(ArrayType* type, ExprListNode* items, ValueId base,
                      const std::vector<ValueId>& steps, int depth) {
    int index = 0;
    for (auto* item : items->GetExprs()) {
        if (depth + 1 == type->GetDimension()) {
            auto input = convert(value(item), typeOf(type->GetOriginTy(), b.span));
            if (program.context.arc_enabled() && type->GetOriginTy()->IsObjectTy())
                ownedCall(program.incref, {input}, Ownership::Retain);
            if (type->GetOriginTy()->IsStringTy())
                builtinCall("ds_store", T::Void, {offset(base, 4 * index), input});
            else b.emit(Op::Store, T::Void, {offset(base, 4 * index), input});
        } else if (auto* nested = dynamic_cast<ExprListNode*>(item)) {
            auto displacement = b.emit(Op::Mul, T::I32, {b.integer(index), steps.at(depth)});
            auto row = b.emit(Op::PtrAdd, T::Ptr, {base, displacement});
            initialize(type, nested, row, steps, depth + 1);
        } else {
            error(b.span, "invalid nested initializer");
        }
        ++index;
    }
}

void Body::destroy(DeleteOpNode* node) {
    ValueId target;
    BlockId after;
    if (program.context.arc_enabled()) {
        auto storage = place(node->GetExpr());
        target = read(storage);
        auto nil = b.null();
        nulls.insert(nil);
        write(storage, nil);
        auto run = b.block();
        after = b.block();
        b.branch(ownedCall(program.beginDelete, {target}, Ownership::Delete), run, after);
        b.at(run);
    } else target = value(node->GetExpr());
    auto* type = TypeEvaluator(&program.context).Evaluate(node->GetExpr());
    if (!type) error(b.span, "unresolved delete operand");
    if (auto* object = dynamic_cast<ClassType*>(type)) {
        if (object->IsInterface()) {
            int index = int(object->GetClassDecl()->GetOwnMethods().size());
            target = b.indirect(methodSlot(target, index), {T::Ptr, {T::Ptr}}, {target});
        } else b.indirect(methodSlot(target, 0), {T::Void, {T::Ptr}}, {target});
    } else if (type->IsObjectTy() && !type->IsArrayTy()) {
        // An erased object may be an array without a vtable.
        auto count = ownedCall(program.vtnum, {target}, Ownership::Observe);
        auto run = b.block(), done = b.block();
        b.branch(b.compare(Predicate::Gt, count, b.integer(0)), run, done);
        b.at(run);
        b.indirect(methodSlot(target, 0), {T::Void, {T::Ptr}}, {target});
        b.jump(done);
        b.at(done);
    }
    ownedCall(program.release, {target}, Ownership::Free);
    if (after) {
        b.jump(after);
        b.at(after);
    } else finalize(node->GetFinalizeActions());
}

} // namespace

Module lower(Sema& sema, bool debug, bool native) {
    Program program(sema, debug, native);
    if (native && !program.module.syncRoot && !program.module.asyncRoot && !program.module.kernel) {
        if (!program.bodies.empty())
            error(program.bodies.front()->GetToken(), "native-c NC_ENTRY: missing global main()");
        throw std::invalid_argument("native-c NC_ENTRY: missing global main()");
    }
    for (auto* fd : program.bodies) Body{program, fd};
    for (auto& thunk : program.thunks) program.define(thunk);
    if (debug) program.module.debugJson = debugObject(program.context, program.debugFunctions);
    return std::move(program.module);
}

} // namespace dumlet::backend
