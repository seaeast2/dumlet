#pragma once
#include "Passes.h"

namespace dumlet::backend {

// Memory versions are local to one analysis. They never occupy ValueIds,
// machine registers, or stack slots.
class MemorySSA {
public:
    enum class Kind { LiveOnEntry, Use, Def, Phi };
    struct Access {
        Kind kind;
        BlockId block;
        int position = -1;
        size_t defining = 0;
        std::map<BlockId, size_t> inputs;
    };

    explicit MemorySSA(const Function&);
    void verify(const Function&) const;
    void dump(std::ostream&) const;
    const std::vector<Access>& accesses() const { return nodes; }

    // A private slot cannot be overwritten through an alias. At a merge
    // with several possible reaching stores, the answer is unknown.
    ValueId storedValue(ValueId loaded) const;
    ValueId base(ValueId pointer) const;
    ValueId exactPointer(ValueId pointer) const;
    bool privateSlot(SlotId) const;
    bool inBounds(ValueId address, int width) const;

private:
    struct Address {
        ValueId root;
        int32_t offset = 0;
    };
    struct Allocation {
        int bytes = 0;
        size_t epoch = 0;
    };
    SymbolId owner;
    uint64_t fingerprint;
    std::vector<Access> nodes;
    std::vector<bool> local;
    std::vector<ValueId> stored;
    std::vector<Address> pointers;
    std::vector<Allocation> allocations;

    bool disjoint(const Instruction& read, const Instruction& def) const;
    size_t clobber(const Function&, const Access& use) const;
    friend int optimizeMemory(Function&, PassStats&);
};

} // namespace dumlet::backend
