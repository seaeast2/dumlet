#pragma once

#include "Engine.h"
#include "backend/Compile.h"
#include <chrono>
#include <cstdint>
#include <string>

namespace dumlet::jit {
inline uint64_t now() {
    using namespace std::chrono;
    return duration_cast<nanoseconds>(steady_clock::now().time_since_epoch()).count();
}

struct Settings {
    CompileOptions compiler;
    bool initOnce = false, arc = false;
    Options llvm;
    std::string mode = "auto";
    uint64_t calls = 32, backedges = 4096, budget = 0, depth = 512;
    uint64_t maxFunctions = 128, codeLimit = 16u<<20, irLimit = 32u<<20;
    std::vector<std::string> includes, inputs;
    void parse(int argc, const char *const *argv);
};

// All source files and IR are owned here, never by the background worker.
struct Source {
    Module ssa;
    backend::DvmMap map;
    std::string bytes, disabled;
    uint64_t irBytes = 0, captureNs = 0;
    void compile(const Settings&);
private:
    std::deque<SourceFile> files;
    void capture(const Module&, uint64_t limit);
    void rebase();
};
}
