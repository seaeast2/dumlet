#pragma once

#include "../stdafx.h"
#include <memory>
#include <type_traits>
#include <utility>

namespace dumlet {

// An incomplete declaration is a graph: a type or type node can have several
// parents. Until commit the builder owns every allocation exactly once.
class AstBuilder {
    std::vector<std::unique_ptr<ASTNode>> nodes_;
    std::vector<std::unique_ptr<Type>> types_;
public:
    struct Mark { size_t nodes, types; };
    Mark Save() const { return {nodes_.size(), types_.size()}; }

    template<class T, class... Args> T* Make(Args&&... args) {
        auto obj = std::make_unique<T>(std::forward<Args>(args)...);
        auto* value = obj.get();
        if constexpr (std::is_base_of_v<ASTNode, T>)
            nodes_.push_back(std::move(obj));
        else
            types_.push_back(std::move(obj));
        return value;
    }

    void Rollback(Mark mark) {
        // Disable legacy recursive child deletion for the nodes being discarded.
        for (size_t i = mark.nodes; i < nodes_.size(); ++i) nodes_[i]->detached_ = true;
        for (size_t i = mark.types; i < types_.size(); ++i) types_[i]->detached_ = true;
        nodes_.resize(mark.nodes);
        types_.resize(mark.types);
    }
    void Commit() {
        // Hand off to the existing AST and type ownership conventions.
        for (auto& n : nodes_) n.release();
        for (auto& t : types_) t.release();
        nodes_.clear();
        types_.clear();
    }
    ~AstBuilder() { Rollback({0, 0}); }
};

}
