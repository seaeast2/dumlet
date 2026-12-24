#pragma once
#include <unordered_set>

namespace dumlet {

// The legacy compiler transfers a parsed graph to the process. In a reusable
// host we also need to reclaim shared nodes, rewritten expressions and clones
// that are no longer reachable from the declaration lists. Scope this ledger
// to a single frontend invocation. Explicit deletes, rollback and temporaries
// unregister themselves, so only survivors of the invocation are reclaimed.
class AstLifetime {
    inline static thread_local AstLifetime* current = nullptr;
    AstLifetime* previous = current;
    std::unordered_set<ASTNode*> nodes;
    std::unordered_set<Type*> types;
public:
    AstLifetime() { current = this; }
    AstLifetime(const AstLifetime&) = delete;
    AstLifetime& operator=(const AstLifetime&) = delete;

    static void add(ASTNode* node) { if (current) current->nodes.insert(node); }
    static void add(Type* type) { if (current) current->types.insert(type); }
    static void remove(ASTNode* node) { if (current) current->nodes.erase(node); }
    static void remove(Type* type) { if (current) current->types.erase(type); }

    ~AstLifetime() {
        current = nullptr;
        // As for AstBuilder rollback, do not follow shared child pointers.
        for (auto* n : nodes) n->detached_ = true;
        for (auto* t : types) t->detached_ = true;
        for (auto* n : nodes) delete n;
        for (auto* t : types) delete t;
        current = previous;
    }
};
}
