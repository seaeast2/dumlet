#pragma once
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

namespace dumlet {
enum class TargetKind { Dvm, NativeC, Wasm, Spirv };
struct CompileOptions {
    TargetKind target = TargetKind::Dvm;
    std::string extension() const {
        switch (target) {
        case TargetKind::NativeC: return ".c";
        case TargetKind::Wasm: return ".wasm";
        case TargetKind::Spirv: return ".spv";
        default: return ".vm";
        }
    }
    int level = 0;
    bool linear = false, debug = false, verify = false, roundtrip = false;
    std::string dump;
    std::vector<std::string> forwarded;
    std::set<std::string> seen;
    std::set<std::string> disabled;
    int unrollFactor = 1;

    void unique(const std::string& key) {
        if (!seen.insert(key).second) throw std::invalid_argument("duplicate option " + key);
    }
    void parse(const std::string& arg) {
        const auto pos = arg.find('=');
        const auto key = arg.substr(0,pos);
        unique(key == "--disable-pass" ? arg : key);
        const auto value = pos == std::string::npos ? "" : arg.substr(pos+1);
        if (arg == "-d") debug = true;
        else if (arg == "--verify-ir") verify = true;
        else if (arg == "--ssa-roundtrip") roundtrip = true;
        else if (key == "--dump-ir" && !value.empty()) dump = value;
        else if (key == "--disable-pass") {
            static const std::set<std::string> names = {
                "ssa-opt", "ptr-ssa", "inline", "memory-ssa", "load-cse", "arc-opt", "stack-objects", "unroll",
                "dvm-branch", "dvm-move", "dvm-regalloc", "dvm-call"
            };
            if (!names.count(value)) throw std::invalid_argument("unknown pass " + value);
            disabled.insert(value);
        } else if (key == "--unroll-factor" && (value == "2" || value == "4"))
            unrollFactor = value[0]-'0';
        else if (key == "--backend") {
            if (value == "spirv") target = TargetKind::Spirv;
            else if (value == "native-c") target = TargetKind::NativeC;
            else if (value == "wasm") target = TargetKind::Wasm;
            else if (value == "dvm") target = TargetKind::Dvm;
            else throw std::invalid_argument("unsupported backend: " + value);
        } else if (key == "--regalloc" && (value == "linear" || value == "stack"))
            linear = value == "linear";
        else if (key == "--opt" && (value == "0" || value == "1" || value == "2"))
            level = value[0]-'0';
        else throw std::invalid_argument("unknown option " + arg);
        forwarded.push_back(arg);
    }
    void validate() const {
        for (const auto& pass : disabled)
            if (target != TargetKind::Dvm && pass.compare(0, 4, "dvm-") == 0)
                throw std::invalid_argument(pass + " requires --backend=dvm");
        if (debug && target != TargetKind::Dvm)
            throw std::invalid_argument("-d requires --backend=dvm");
        if (level != 2 && (!disabled.empty() || unrollFactor != 1))
            throw std::invalid_argument("pass controls require --opt=2");
        if (debug && (level || linear || roundtrip))
            throw std::invalid_argument("-d requires --opt=0 --regalloc=stack");
        if (roundtrip && level) throw std::invalid_argument("--ssa-roundtrip requires --opt=0");
    }
};
}
