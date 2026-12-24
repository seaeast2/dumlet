#pragma once
#include "Call.h"
#include "backend/ir/IR.h"
#include <memory>
#include <string>
#include <vector>

namespace dumlet::jit {
using backend::Module;
using backend::Function;
struct Code {
    JitEntry entry = nullptr;
    size_t bytes = 0; // executable + associated read-only data (or conservative object bytes)
    std::vector<SourceSpan> locations;
    std::string symbol;
};
struct Options {
    bool optimize = true;
    bool limited = false; // track remaining at function entry and taken backedges
    std::string dump; // existing directory, or empty
    std::string fault; // optional "init", "verify", "link", "lookup"
};
std::string eligibility(const Module&, const Function&);
class Engine {
public:
    static std::unique_ptr<Engine> create(std::string& error);
    virtual ~Engine() = default;
    virtual bool compile(const Module&, const Function&, const Options&, Code&, std::string& error) = 0;
    virtual bool remove(Code&, std::string& error) = 0;
};
}
