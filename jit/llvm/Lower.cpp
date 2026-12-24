#include "Lower.h"
#include <llvm/IR/IRBuilder.h>
#include <llvm/IR/Module.h>

namespace dumlet::jit {
namespace {
using namespace backend;
using V = llvm::Value;
using BB = llvm::BasicBlock;
using T = ValueType;

class Lowering {
    llvm::Module& m;
    const Function& f;
    const Analysis& plan;
    const Options& opts;
    Code& code;
    llvm::IRBuilder<> b;
    llvm::IntegerType* word = b.getInt32Ty();
    llvm::PointerType* ptr = b.getPtrTy();
    llvm::StructType* pair = llvm::StructType::get(word, word);
    llvm::Function* body = nullptr;
    V *call = nullptr, *depth = nullptr, *address = nullptr, *hostSlot = nullptr, *host = nullptr;
    std::vector<V*> values;
    std::vector<BB*> blocks;
    std::map<std::pair<BlockId, BlockId>, BB*> predecessors;

    BB* block(llvm::Function* fn, const llvm::Twine& name) {
        return BB::Create(m.getContext(), name, fn);
    }

    V* field(size_t offset) { return b.CreateConstGEP1_64(b.getInt8Ty(), call, offset); }
    V* load(llvm::Type* t, size_t offset) { return b.CreateLoad(t, field(offset)); }

    // Internal calls return {status, value}. A child error is propagated as
    // a pair, without changing the first failing location or the C result.
    void finish(int status, V* result) {
        V* r = b.CreateInsertValue(llvm::PoisonValue::get(pair), b.getInt32(status), 0);
        b.CreateRet(b.CreateInsertValue(r, result, 1));
    }

    void release(V* offset) {
        auto* type = llvm::FunctionType::get(b.getVoidTy(), {ptr, word}, false);
        b.CreateCall(type, load(ptr, offsetof(JitCall, release)),
                     {load(ptr, offsetof(JitCall, user)), offset});
        b.CreateStore(b.getInt32(0), address);
    }

    void require(V* ok, int status, SourceSpan span) {
        BB* good = block(body, "continue");
        BB* failed = block(body, "fail");
        b.CreateCondBr(ok, good, failed);
        b.SetInsertPoint(failed);
        b.CreateStore(b.getInt32(code.locations.size()), field(offsetof(JitCall, location)));
        code.locations.push_back(span);
        if (address) {
            V* offset = b.CreateLoad(word, address);
            BB* cleanup = block(body, "cleanup");
            BB* done = block(body, "done");
            b.CreateCondBr(b.CreateIsNotNull(offset), cleanup, done);
            b.SetInsertPoint(cleanup);
            release(offset);
            b.CreateBr(done);
            b.SetInsertPoint(done);
        }
        finish(status, b.getInt32(0));
        b.SetInsertPoint(good);
    }

    void charge(SourceSpan span) {
        V* budget = field(offsetof(JitCall, remaining));
        V* left = b.CreateLoad(b.getInt64Ty(), budget);
        require(b.CreateIsNotNull(left), JIT_LIMIT, span);
        V* next = b.CreateSub(left, b.getInt64(1));
        b.CreateStore(b.CreateSelect(b.CreateICmpEQ(left, b.getInt64(UINT64_MAX)), left, next), budget);
    }

    V* allocate(SourceSpan span) {
        auto bytes = uint32_t(plan.arrayCount) * 4;
        V* acquire = load(ptr, offsetof(JitCall, allocate));
        V* drop = load(ptr, offsetof(JitCall, release));
        require(b.CreateAnd(b.CreateIsNotNull(acquire), b.CreateIsNotNull(drop)), JIT_ABI, span);
        b.CreateStore(llvm::ConstantPointerNull::get(ptr), hostSlot);
        auto* type = llvm::FunctionType::get(word, {ptr, word, ptr}, false);
        V* offset = b.CreateCall(type, acquire, {load(ptr, offsetof(JitCall, user)), b.getInt32(bytes), hostSlot});
        b.CreateStore(offset, address);
        host = b.CreateLoad(ptr, hostSlot);
        V* inRange = b.CreateICmpULE(offset, b.getInt32(UINT32_MAX - (bytes - 1)));
        require(b.CreateAnd(inRange, b.CreateAnd(b.CreateIsNotNull(offset), b.CreateIsNotNull(host))),
                JIT_MEMORY, span);
        return offset;
    }

    V* compare(const Instruction& i, V* x, V* y) {
        using Cmp = llvm::CmpInst;
        static const Cmp::Predicate ints[] = {
            Cmp::ICMP_EQ, Cmp::ICMP_NE, Cmp::ICMP_SLT, Cmp::ICMP_SLE, Cmp::ICMP_SGT, Cmp::ICMP_SGE
        };
        // DVM cmpf sets only EQ and GT. Neither holds for unordered values.
        static const Cmp::Predicate floats[] = {
            Cmp::FCMP_OEQ, Cmp::FCMP_UNE, Cmp::FCMP_ULT, Cmp::FCMP_ULE, Cmp::FCMP_OGT, Cmp::FCMP_OGE
        };
        auto pred = size_t(i.pred);
        V* result = x->getType()->isFloatTy() ? b.CreateFCmp(floats[pred], x, y)
                                              : b.CreateICmp(ints[pred], x, y);
        return b.CreateZExt(result, word);
    }

    V* instruction(const Instruction& i) {
        V* x = i.args.empty() ? nullptr : values[i.args[0].index];
        V* y = i.args.size() < 2 ? nullptr : values[i.args[1].index];
        const bool fp = i.type == T::F32;
        switch (i.op) {
        case Op::ConstI32: return b.getInt32(i.bits);
        case Op::ConstF32: return b.CreateBitCast(b.getInt32(i.bits), b.getFloatTy());
        case Op::Copy: return x;
        case Op::Add: return fp ? b.CreateFAdd(x, y) : b.CreateAdd(x, y);
        case Op::Sub: return fp ? b.CreateFSub(x, y) : b.CreateSub(x, y);
        case Op::Mul: return fp ? b.CreateFMul(x, y) : b.CreateMul(x, y);
        case Op::Neg: return fp ? b.CreateFNeg(x) : b.CreateNeg(x);
        case Op::Div: case Op::Rem: {
            if (fp) return b.CreateFDiv(x, y);
            V* invalid = b.CreateAnd(b.CreateICmpEQ(x, b.getInt32(INT32_MIN)),
                                     b.CreateICmpEQ(y, b.getInt32(-1)));
            require(b.CreateAnd(b.CreateIsNotNull(y), b.CreateNot(invalid)), JIT_NUMERIC, i.span);
            return i.op == Op::Rem ? b.CreateSRem(x, y) : b.CreateSDiv(x, y);
        }
        case Op::Shl: case Op::Shr:
            require(b.CreateICmpULT(y, b.getInt32(32)), JIT_NUMERIC, i.span);
            return i.op == Op::Shl ? b.CreateShl(x, y) : b.CreateAShr(x, y);
        case Op::And: return b.CreateAnd(x, y);
        case Op::Or: return b.CreateOr(x, y);
        case Op::Xor: return b.CreateXor(x, y);
        case Op::Not: return b.CreateNot(x);
        case Op::Compare: return compare(i, x, y);
        case Op::IntToFloat: return b.CreateSIToFP(x, b.getFloatTy());
        case Op::FloatToInt: {
            V* low = b.CreateFCmpOGE(x, llvm::ConstantFP::get(b.getFloatTy(), -2147483648.0));
            V* high = b.CreateFCmpOLT(x, llvm::ConstantFP::get(b.getFloatTy(), 2147483648.0));
            require(b.CreateAnd(low, high), JIT_NUMERIC, i.span);
            return b.CreateFPToSI(x, word);
        }
        case Op::BitCast: return b.CreateBitCast(x, fp ? b.getFloatTy() : static_cast<llvm::Type*>(word));
        case Op::Call: {
            if (i.ownership == Ownership::Allocate) return allocate(i.span);
            if (i.ownership == Ownership::Free) {
                release(x);
                return nullptr;
            }
            require(b.CreateICmpUGT(depth, b.getInt32(1)), JIT_LIMIT, i.span);
            V* answer = b.CreateCall(body, {call, x, b.CreateSub(depth, b.getInt32(1))});
            BB* success = block(body, "child_ok");
            BB* propagate = block(body, "propagate");
            b.CreateCondBr(b.CreateICmpEQ(b.CreateExtractValue(answer, 0), b.getInt32(JIT_OK)),
                           success, propagate);
            b.SetInsertPoint(propagate);
            b.CreateRet(answer);
            b.SetInsertPoint(success);
            return b.CreateExtractValue(answer, 1);
        }
        // The array proof guarantees one slot, initialized once and used up
        // to its release. No host pointer is ever exposed as a script value.
        case Op::Null: return b.getInt32(0);
        case Op::StoreSlot: return nullptr;
        case Op::LoadSlot: return b.CreateLoad(word, address);
        case Op::PtrAdd: {
            const auto& source = plan.indices.at(i.result);
            V* index = source.value ? values[source.value.index] : b.getInt32(source.constant);
            require(b.CreateICmpULT(index, b.getInt32(plan.arrayCount)), JIT_MEMORY, i.span);
            return b.CreateGEP(word, host, b.CreateZExt(index, b.getInt64Ty()));
        }
        case Op::Load: return b.CreateAlignedLoad(word, x, llvm::Align(1));
        case Op::Store: b.CreateAlignedStore(y, x, llvm::Align(1)); return nullptr;
        default: llvm_unreachable("operation excluded by eligibility check");
        }
    }

    BB* target(BlockId from, BlockId to, SourceSpan span) {
        BB* other = blocks[to.index];
        auto& pred = predecessors[{from, to}];
        pred = b.GetInsertBlock();
        if (!opts.limited || !plan.cfg->dominates(to, from)) return other;
        llvm::IRBuilderBase::InsertPointGuard guard(b);
        BB* edge = block(body, "backedge");
        b.SetInsertPoint(edge);
        charge(span);
        pred = b.GetInsertBlock();
        b.CreateBr(other);
        return edge;
    }

    void emitBody() {
        auto* type = llvm::FunctionType::get(pair, {ptr, word, word}, false);
        body = llvm::Function::Create(type, llvm::Function::InternalLinkage, "body", &m);
        // The C callbacks return errors as data. Neither a host exception
        // nor a script error can unwind through these frames. In particular
        // the isolated Win64 target has no process SEH runtime registered.
        body->setDoesNotThrow();
        call = body->getArg(0);
        values[f.params[0].index] = body->getArg(1);
        depth = body->getArg(2);
        BB* start = block(body, "start");
        b.SetInsertPoint(start);
        if (plan.arrayCount) {
            // Allocating these in the entry block keeps the frame static.
            // Win64 would otherwise require an external __chkstk helper.
            address = b.CreateAlloca(word);
            hostSlot = b.CreateAlloca(ptr);
            b.CreateStore(b.getInt32(0), address);
        }
        const auto& first = f.get(f.entry);
        auto span = first.instructions.empty() ? first.term.span : first.instructions.front().span;
        if (plan.recursive) require(b.CreateIsNotNull(depth), JIT_LIMIT, span);
        if (opts.limited) charge(span);
        for (auto id : plan.cfg->rpo) {
            auto* bb = blocks[id.index] = block(body, "B" + std::to_string(id.index));
            for (const auto& p : f.get(id).phis) {
                llvm::Type* t = word;
                if (f.type(p.result) == T::F32) t = b.getFloatTy();
                values[p.result.index] = llvm::PHINode::Create(t, p.inputs.size(), "", bb);
            }
        }
        b.CreateBr(blocks[f.entry.index]);
        for (auto id : plan.cfg->rpo) {
            b.SetInsertPoint(blocks[id.index]);
            const auto& source = f.get(id);
            for (const auto& i : source.instructions) {
                V* v = instruction(i);
                if (i.result) values[i.result.index] = v;
            }
            const auto& term = source.term;
            if (term.op == Op::Return) {
                finish(JIT_OK, values[term.args[0].index]);
            } else {
                BB* yes = target(id, term.yes, term.span);
                if (term.op == Op::Jump || term.yes == term.no) b.CreateBr(yes);
                else {
                    BB* no = target(id, term.no, term.span);
                    b.CreateCondBr(b.CreateIsNotNull(values[term.args[0].index]), yes, no);
                }
            }
        }
        // Numeric guards and limited backedges may both have split a block.
        // Only now do we know which LLVM predecessor really reaches each phi.
        for (auto id : plan.cfg->rpo) for (const auto& p : f.get(id).phis) {
            auto* node = llvm::cast<llvm::PHINode>(values[p.result.index]);
            for (auto [from, v] : p.inputs)
                node->addIncoming(values[v.index], predecessors.at({from, id}));
        }
    }

public:
    Lowering(llvm::Module& m, const Function& f, const Analysis& plan, const Options& opts, Code& code)
        : m(m), f(f), plan(plan), opts(opts), code(code), b(m.getContext()),
          values(f.values.size()), blocks(f.blocks.size()) {}

    void emit() {
        emitBody();
        auto* type = llvm::FunctionType::get(word, {ptr}, false);
        auto* entry = llvm::Function::Create(type, llvm::Function::ExternalLinkage, code.symbol, &m);
        entry->setDoesNotThrow();
        call = entry->getArg(0);
        b.SetInsertPoint(block(entry, "entry"));
        BB* run = block(entry, "run");
        BB* bad = block(entry, "bad_abi");
        b.CreateCondBr(b.CreateICmpEQ(load(word, offsetof(JitCall, abi)), b.getInt32(JIT_CALL_ABI)), run, bad);
        b.SetInsertPoint(bad);
        b.CreateRet(b.getInt32(JIT_ABI));
        b.SetInsertPoint(run);
        V* n = load(word, offsetof(JitCall, arg));
        V* available = load(word, offsetof(JitCall, depth));
        V* answer = b.CreateCall(body, {call, n, available});
        V* status = b.CreateExtractValue(answer, 0);
        BB* save = block(entry, "save");
        BB* end = block(entry, "end");
        b.CreateCondBr(b.CreateICmpEQ(status, b.getInt32(JIT_OK)), save, end);
        b.SetInsertPoint(save);
        b.CreateStore(b.CreateExtractValue(answer, 1), field(offsetof(JitCall, result)));
        b.CreateBr(end);
        b.SetInsertPoint(end);
        b.CreateRet(status);
    }
};
} // namespace

void lower(llvm::Module& m, const Function& f, const Analysis& a, const Options& opts, Code& code) {
    Lowering(m, f, a, opts, code).emit();
}
} // namespace dumlet::jit
