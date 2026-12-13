#include "Passes.h"
#include <algorithm>
#include <cstdint>
#include <stdexcept>

namespace dumlet::backend {
namespace {
// All inputs are sign-extended i32s. Derive the first failed test without
// simulating an unbounded loop, then check the last increment as well.
int64_t trips(int64_t start, int64_t bound, int64_t step, Predicate test) {
    if (!step) return -1;
    const int64_t distance = bound - start;
    switch (test) {
    case Predicate::Lt: return start >= bound ? 0 : step < 0 ? -1 : 1 + (distance - 1) / step;
    case Predicate::Le: return start > bound ? 0 : step < 0 ? -1 : 1 + distance / step;
    case Predicate::Gt: return start <= bound ? 0 : step > 0 ? -1 : 1 + (distance + 1) / step;
    case Predicate::Ge: return start < bound ? 0 : step > 0 ? -1 : 1 + distance / step;
    case Predicate::Eq: return start == bound ? 1 : 0;
    case Predicate::Ne: return distance % step ? -1 : distance / step;
    }
    return -1;
}

struct Plan {
    BlockId before, header, latch, exit;
    int64_t count = 0;
    int group = 0, prefix = 0, growth = 0;
    ValueId induction, sum;
    int32_t stride = 0, bias = 0, finalIV = 0;
};

// For s += i, the k terms starting at i contribute k*i + step*k*(k-1)/2.
// Only regroup same-sign increments, with a 32-bit representable sum at
// both extrema. No intermediate accumulator is observed by another use.
void reduction(const BasicBlock& h, const BasicBlock& body, ValueId iv,
               int64_t start, int64_t step, Plan& p) {
    // At factor two the two original adds are cheaper than a multiply,
    // bias and stride, even with the induction update counted.
    if (p.group==2 || h.phis.size()!=2 || body.instructions.size()!=2 || p.count<2) return;
    auto& acc = h.phis[h.phis.front().result == iv ? 1 : 0];
    auto& add = body.instructions.front();
    if (add.op != Op::Add || add.result != acc.inputs.at(body.id) ||
        add.args[0]!=acc.result || add.args[1]!=iv) return;
    auto fits = [](int64_t x) { return INT32_MIN <= x && x <= INT32_MAX; };
    auto last = start + (p.count-1)*step;
    if ((start<0 && last>0) || (start>0 && last<0)) return;
    const int64_t k = p.group ? p.group : p.count;
    int64_t bias = step*k*(k-1)/2;
    if (p.group) {
        if (!fits(step*k) || !fits(bias)) return;
        for (auto first : {start + p.prefix*step, last - (k-1)*step})
            if (!fits(first*k) || !fits(first*k+bias)) return;
        p.stride = int32_t(step*k);
    } else {
        bias += start*k;
        if (!fits(bias)) return;
    }
    p.induction = iv;
    p.sum = acc.result;
    p.bias = int32_t(bias);
    p.finalIV = int32_t(last+step);
    // Count the folded group and any unchanged prefix, including jumps.
    p.growth = p.group ? p.prefix*3 + 4 + (p.stride != p.group) : -1;
}

const char* analyze(const Function& f, const NaturalLoop& loop,
                    const ControlFlow& cfg, int factor, Plan& p) {
    p.header = loop.header;
    const auto& h = f.get(p.header);
    if (loop.body.size()!=2 || h.forbidUnroll || h.term.op != Op::Branch ||
        h.term.breakpoint || cfg.pred[h.id.index].size()!=2) return "control-flow";
    bool positive = loop.body.count(h.term.yes) != 0;
    p.latch = positive ? h.term.yes : h.term.no;
    p.exit = positive ? h.term.no : h.term.yes;
    if (p.latch == h.id || !loop.body.count(p.latch) || loop.body.count(p.exit) ||
        cfg.pred[p.latch.index].size()!=1) return "control-flow";
    for (auto from : cfg.pred[h.id.index]) if (!loop.body.count(from)) p.before = from;
    if (!p.before || f.get(p.before).term.op != Op::Jump) return "entry";
    const auto& b = f.get(p.latch);
    if (!b.phis.empty() || b.term.op != Op::Jump || b.term.yes != h.id ||
        b.term.breakpoint || b.forbidUnroll) return "latch";
    if (h.instructions.size()!=1 || h.instructions[0].op != Op::Compare ||
        h.instructions[0].result != h.term.args[0] || h.instructions[0].breakpoint)
        return "condition";
    const auto& cmp = h.instructions[0];
    for (auto& phi : h.phis) if (f.type(phi.result)!=ValueType::I32) return "non-integer";
    for (auto& i : b.instructions) {
        auto e = i.effects();
        if (i.type!=ValueType::I32 || i.breakpoint || i.ownership!=Ownership::None ||
            e.mayTrap || e.hasSideEffects || e.readsMemory || e.writesMemory) return "effects";
        for (auto v : i.args) if (f.type(v)!=ValueType::I32 || v==cmp.result) return "operand";
    }
    // Restrict the state carried around the backedge to limit register pressure.
    if (h.phis.size()>3) return "pressure";
    std::vector<const Instruction*> defs(f.values.size());
    for (auto& block : f.blocks) if (!block.removed)
        for (auto& i : block.instructions) if (i.result) defs[i.result.index] = &i;
    auto constant = [&](ValueId v, int64_t& n) {
        auto def = defs[v.index];
        if (!def || def->op!=Op::ConstI32) return false;
        n = def->bits;
        return true;
    };
    const Phi* induction = nullptr;
    int64_t start, bound, step;
    for (auto& phi : h.phis) {
        if (phi.inputs.at(b.id) == cmp.result) return "condition-use";
        if (phi.result==cmp.args[0] || phi.result==cmp.args[1]) induction = &phi;
    }
    if (!induction || !constant(induction->inputs.at(p.before),start)) return "initial";
    auto v = induction->result;
    auto update = defs[induction->inputs.at(b.id).index];
    if (!update || (update->op!=Op::Add && update->op!=Op::Sub)) return "step";
    if (update->args[0] == v && constant(update->args[1],step)) {
        if (update->op==Op::Sub) step = -step;
    } else if (update->op!=Op::Add || update->args[1]!=v || !constant(update->args[0],step))
        return "step";
    const bool reverse = cmp.args[1] == v;
    if (!constant(cmp.args[reverse ? 0 : 1],bound)) return "bound";
    constexpr Predicate swap[] = {Predicate::Eq, Predicate::Ne, Predicate::Gt, Predicate::Ge,
                                  Predicate::Lt, Predicate::Le};
    constexpr Predicate invert[] = {Predicate::Ne, Predicate::Eq, Predicate::Ge, Predicate::Gt,
                                    Predicate::Le, Predicate::Lt};
    auto test = reverse ? swap[int(cmp.pred)] : cmp.pred;
    if (!positive) test = invert[int(test)];
    p.count = trips(start,bound,step,test);
    if (p.count<0) return "non-terminating";
    int64_t finalValue = start + p.count * step;
    if (finalValue < INT32_MIN || finalValue > INT32_MAX) return "overflow";

    if (factor==1 && p.count>8) return "trip-limit";
    // Experimental factors peel the remainder first, leaving an exact multiple
    // at the original loop test. A shorter loop is completely expanded.
    if (factor>1 && p.count>=factor) {
        p.group = factor;
        p.prefix = int(p.count % factor);
    } else p.prefix = int(p.count);
    int copies = p.group + p.prefix;
    if (copies * b.instructions.size() > 64) return "body-limit";
    p.growth = (copies-1) * (int(b.instructions.size())+1);
    if (!p.group) p.growth -= int(h.phis.size());
    reduction(h,b,v,start,step,p);
    if (f.codeGrowth+p.growth > MaxCodeGrowth) return "growth";
    return nullptr;
}

void expand(Function& f, const Plan& plan) {
    const auto state = f.get(plan.header).phis;
    const auto body = f.get(plan.latch);
    Replacements values(f.values.size());
    auto get = [&](ValueId v) { return values[v.index] ? values[v.index] : v; };
    auto chain = [&](BlockId from, int count) {
        for (int n=0; n<count; ++n) {
            auto id = f.addBlock();
            redirect(f.get(from).term,from == plan.header ? plan.latch : plan.header,id);
            auto& next = f.get(id);
            if (plan.sum && (!plan.group || from == plan.header)) {
                // Grouped arithmetic needs just one block. For a partial
                // expansion the peeled prefix still uses the original body.
                auto emit = [&](Op op, std::vector<ValueId> args, int32_t bits, SourceSpan span) {
                    auto& i = next.instructions.emplace_back();
                    i.op = op;
                    i.type = ValueType::I32;
                    i.result = f.value(i.type);
                    i.args = std::move(args);
                    i.bits = bits;
                    i.span = span;
                    return i.result;
                };
                auto sumSpan = body.instructions.front().span;
                auto stepSpan = body.instructions.back().span;
                auto delta = emit(Op::ConstI32,{},plan.bias,sumSpan);
                if (plan.group) {
                    auto factor = emit(Op::ConstI32,{},plan.group,sumSpan);
                    auto product = emit(Op::Mul,{plan.induction,factor},0,sumSpan);
                    delta = emit(Op::Add,{product,delta},0,sumSpan);
                    auto stride = plan.stride == plan.group ? factor : emit(Op::ConstI32,{},plan.stride,stepSpan);
                    values[plan.induction.index] = emit(Op::Add,{plan.induction,stride},0,stepSpan);
                } else values[plan.induction.index] = emit(Op::ConstI32,{},plan.finalIV,stepSpan);
                values[plan.sum.index] = emit(Op::Add,{get(plan.sum),delta},0,sumSpan);
                next.term = body.term;
                return id;
            }
            for (auto i : body.instructions) {
                for (auto& arg : i.args) arg = get(arg);
                auto result = f.value(i.type);
                values[i.result.index] = result;
                i.result = result;
                next.instructions.push_back(std::move(i));
            }
            next.term = body.term;
            // Compute every incoming operand before changing any Phi mapping.
            // This is a parallel copy even when two accumulators exchange places.
            std::vector<ValueId> incoming;
            for (auto& p : state) incoming.push_back(get(p.inputs.at(plan.latch)));
            for (size_t k=0; k<state.size(); ++k) values[state[k].result.index] = incoming[k];
            from = id;
        }
        return from;
    };
    for (auto& p : state) values[p.result.index] = p.inputs.at(plan.before);
    auto before = chain(plan.before,plan.prefix);
    if (plan.group) {
        for (auto& p : f.get(plan.header).phis) {
            p.inputs.clear();
            p.inputs[before] = get(p.result);
        }
        std::fill(values.begin(),values.end(),ValueId{});
        auto latch = chain(plan.header,plan.group);
        for (auto& p : f.get(plan.header).phis) p.inputs[latch] = get(p.result);
    } else {
        // Retain the original test block as the final failed test, including
        // all uses of its values and its predecessor identity at the exit.
        auto& h = f.get(plan.header);
        h.phis.clear();
        h.term.op = Op::Jump;
        h.term.args.clear();
        h.term.yes = plan.exit;
        h.term.no = {};
        values.resize(f.values.size());
        rewrite(f,values);
    }
    f.get(plan.latch).removed = true;
    f.codeGrowth += plan.growth;
}
}

int unrollLoops(Function& f, PassStats& stats, int factor) {
    if (factor!=1 && factor!=2 && factor!=4) throw std::invalid_argument("unroll factor");
    if (f.get(f.entry).term.op == Op::Return) return 0;
    const auto loops = naturalLoops(ControlFlow(f));
    int changed = 0;
    for (auto& loop : loops) {
        ++stats.candidates;
        bool nested = false;
        for (auto& other : loops) if (loop.header != other.header &&
            (loop.body.count(other.header) || other.body.count(loop.header))) nested = true;
        if (nested) { stats.reject("nested"); continue; }
        // Disjoint loops may share a preheader/exit. Read the current CFG.
        ControlFlow cfg(f);
        Plan plan;
        if (auto reason = analyze(f,loop,cfg,factor,plan)) {
            stats.reject(reason);
            continue;
        }
        expand(f,plan);
        ++changed;
    }
    stats.applied += changed;
    return changed;
}
} // namespace dumlet::backend
