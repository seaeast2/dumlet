#include "include/dumlet_jit.h"
#include "Source.h"
#include "dvm/jit/bridge.h"
#include <rapidjson/stringbuffer.h>
#include <rapidjson/writer.h>
#include <atomic>
#include <cstring>
#include <fstream>
#include <future>
#include <iostream>
#include <thread>
#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#else
#include <time.h>
#endif

namespace dumlet::jit {
namespace {
std::atomic_flag inUse = ATOMIC_FLAG_INIT;
std::atomic<uint64_t> generations{0};

// Process CPU time would include the interpreter running concurrently.
uint64_t threadCpuNs() {
#if defined(_WIN32)
    FILETIME created, ended, kernel, user;
    if (GetThreadTimes(GetCurrentThread(),&created,&ended,&kernel,&user)) {
        auto ticks=[](FILETIME t) { return (uint64_t(t.dwHighDateTime)<<32) | t.dwLowDateTime; };
        return 100*(ticks(kernel)+ticks(user));
    }
#elif defined(CLOCK_THREAD_CPUTIME_ID)
    timespec t{};
    if (!clock_gettime(CLOCK_THREAD_CPUTIME_ID,&t)) return uint64_t(t.tv_sec)*1000000000+t.tv_nsec;
#endif
    return 0;
}

uint64_t memoryKiB(const char* field) {
    std::ifstream file("/proc/self/status");
    std::string line;
    while (std::getline(file,line))
        if (line.compare(0,std::strlen(field),field)==0)
            return std::strtoull(line.data()+std::strlen(field),nullptr,10);
    return 0;
}
const char* category(int err) {
    switch (err) {
    case DVM_JIT_NUMERIC: return "JIT_NUMERIC";
    case DVM_JIT_LIMIT: return "JIT_LIMIT";
    case DVM_JIT_MEMORY: return "JIT_MEMORY";
    case DVM_JIT_BIND: return "JIT_BIND";
    case DVM_JIT_LOAD: return "JIT_LOAD";
    default: return "JIT_RUNTIME";
    }
}
std::string location(SourceSpan span) {
    if (!span) return "<synthetic>";
    return span.Filename()+":"+std::to_string(span.Line())+":"+std::to_string(span.Column());
}

struct Slot {
    const Function* fn = nullptr;
    const backend::DvmMap::Range* range = nullptr;
    std::string name, reason;
    bool eligible = false;
    dvm_jit_stats counters{};
    uint64_t attempts = 0, firstUse = 0, compileNs = 0, bytes = 0;
    Code code;
};
struct Compilation {
    uint64_t generation, initNs = 0, compileNs = 0, cpuNs = 0;
    int entry;
    std::string error;
    Code code;
};
struct Sample { int32_t answer; uint64_t ns, hits; };

class Program {
    Source source;
    Settings settings;
    // A Program has immutable target, ABI, IR, limits and options. Its per-PC
    // cache is never shared across loads, even for identical symbol names.
    std::map<int,Slot> slots;
    std::unique_ptr<dvm_ctx,decltype(&dvm_jit_destroy)> vm{nullptr,dvm_jit_destroy};
    std::unique_ptr<Engine> engine;
    std::future<Compilation> pending;
    uint64_t entryNs = now(), frontendNs = 0, loadNs = 0, initNs = 0, compileNs = 0;
    uint64_t firstNs = 0, firstKiB = 0, closeNs = 0;
    uint64_t pendingSince = 0, pendingNs = 0, joinNs = 0, compilerCpuNs = 0;
    std::vector<Sample> samples;
    bool loaded = false, closed = false, initFailed = false, trace = false;
    std::string faultLocation, faultFunction;
public:
    dj_stats stats{};
    std::string error;
    explicit Program(bool record) : trace(record) { stats.generation=++generations; }
    Program(const Program&) = delete;
    Program& operator=(const Program&) = delete;
    ~Program() { close(); }

    void load(int argc,const char* const* argv) {
        settings.parse(argc,argv);
        auto start=now();
        source.compile(settings);
        frontendNs=now()-start;
        stats.ir_bytes=source.irBytes;
        start=now();
        vm.reset(dvm_jit_create(settings.arc,settings.compiler.debug));
        if (!vm || !dvm_jit_load(vm.get(),source.bytes.data(),source.bytes.size(),settings.inputs[0].c_str()))
            throw std::runtime_error("JIT_LOAD: VM initialization");
        if (dvm_jit_async(vm.get())) source.disabled="async";
        dvm_jit_config config{this,settings.mode=="profile" ? nullptr : &dispatch,
            settings.calls,settings.backedges,settings.budget,uint32_t(settings.depth),
            settings.llvm.fault=="alloc"};
        if (source.disabled.empty()) bind(config);
        if (!source.disabled.empty() && !dvm_jit_configure(vm.get(),&config))
            throw std::runtime_error("JIT_LOAD: configure");
        loadNs=now()-start;
        loaded=true;
        if (settings.mode=="eager" && source.disabled.empty())
            for (auto& [entry,s] : slots) if (s.eligible) request(entry,s);
    }

    bool run(int32_t& result) {
        if (!loaded || closed || !error.empty()) return false;
        uint32_t bits=0;
        auto previous=stats.hits;
        const auto start=now();
        int ok=dvm_jit_run(vm.get(),&bits);
        const auto end=now();
        if (!ok) {
            int pc=dvm_jit_error_pc(vm.get());
            if (faultLocation.empty() && size_t(pc)<source.map.positions.size())
                faultLocation=location(source.map.positions[pc]);
            if (faultFunction.empty()) {
                for (const auto& [entry,s]:slots)
                    if (pc>=entry && pc<s.range->end) faultFunction=s.name;
            }
            error=std::string(category(dvm_jit_error(vm.get())))+" "+faultFunction+
                " pc="+std::to_string(pc)+" "+faultLocation;
            return false;
        }
        if (!stats.runs) {
            firstNs=end;
            if (trace) firstKiB=memoryKiB("VmRSS:");
        }
        ++stats.runs;
        int32_t answer;
        std::memcpy(&answer,&bits,sizeof(answer));
        if (trace) samples.push_back({answer,end-start,stats.hits-previous});
        result=answer;
        return true;
    }

    void close() noexcept {
        if (closed) return;
        auto start=now();
        closed=true;
        if (vm) {
            for (auto& [pc,s]:slots)
                if (auto counters=dvm_jit_get(vm.get(),pc)) s.counters=*counters;
            stats.allocations=dvm_jit_allocations(vm.get());
            stats.frees=dvm_jit_frees(vm.get());
            dvm_jit_unbind(vm.get());
        }
        try {
            if (pending.valid()) {
                const auto before=now();
                auto result=pending.get();
                joinNs+=now()-before;
                publish(std::move(result));
            }
            for (auto& [entry,s]:slots) if (s.code.entry) {
                std::string why;
                if (!engine->remove(s.code,why)) error="JIT_REMOVE: "+why;
                else --stats.live_modules;
            }
        } catch (...) {
            error="JIT_REMOVE: cleanup failed";
        }
        engine.reset();
        vm.reset();
        closeNs=now()-start;
    }
    void report(const char* path) const;

private:
    void bind(const dvm_jit_config& config) {
        std::map<int,int> bySymbol;
        std::vector<dvm_jit_function> functions;
        std::vector<dvm_jit_site> sites;
        const auto& m=source.ssa;
        if (m.functions.size()!=source.map.functions.size()) {
            source.disabled="JIT_BIND: missing functions";
            return;
        }
        for (size_t n=0;n<m.functions.size();++n) {
            auto& r=source.map.functions[n];
            auto& f=m.functions[n];
            if (!(f.symbol==r.symbol) || !bySymbol.emplace(f.symbol.index,r.entry).second) {
                source.disabled="JIT_BIND: inconsistent function";
                return;
            }
            auto& slot=slots[r.entry];
            slot.range=&r;
            slot.fn=&f;
            slot.name=m.get(f.symbol).name;
            slot.reason=r.registerI32 ? eligibility(m,f) : "requires I32(I32)";
            slot.eligible=slot.reason.empty();
            if (!slot.eligible) slot.reason="JIT_UNSUPPORTED: "+slot.reason;
            functions.push_back({slot.name.c_str(),r.entry,r.end});
        }
        for (auto& site : source.map.sites) {
            auto caller=bySymbol.find(site.caller.index), target=bySymbol.find(site.target.index);
            if (caller==bySymbol.end() || target==bySymbol.end() || site.pc<caller->second ||
                site.pc>=slots.at(caller->second).range->end) {
                source.disabled="JIT_BIND: inconsistent call";
                return;
            }
            sites.push_back({site.pc,target->second});
        }
        if (settings.llvm.fault=="bind" && !functions.empty()) ++functions[0].entry;
        if (!dvm_jit_bind(vm.get(),functions.data(),functions.size(),sites.data(),sites.size(),&config))
            source.disabled="JIT_BIND: loader rejected map";
    }

    Compilation compile(int entry,const Function& fn) {
        Compilation c{};
        const auto cpuStart=threadCpuNs();
        c.entry=entry;
        c.generation=stats.generation;
        if (!engine) {
            const auto start=now();
            if (settings.llvm.fault=="init") c.error="init: injected failure";
            else engine=Engine::create(c.error);
            c.initNs=now()-start;
            if (!engine) {
                c.cpuNs=threadCpuNs()-cpuStart;
                return c;
            }
        }
        auto start=now();
        if (!engine->compile(source.ssa,fn,settings.llvm,c.code,c.error) && c.error.empty())
            c.error="compilation failed";
        c.compileNs=now()-start;
        c.cpuNs=threadCpuNs()-cpuStart;
        return c;
    }

    void publish(Compilation c) {
        auto& s=slots.at(c.entry);
        if (pendingSince) {
            pendingNs+=now()-pendingSince;
            pendingSince=0;
        }
        compilerCpuNs+=c.cpuNs;
        initNs+=c.initNs;
        compileNs+=c.compileNs;
        s.compileNs=c.compileNs;
        if (!c.code.entry) {
            if (!engine) initFailed=true;
            s.reason="JIT_COMPILE: "+c.error;
            return;
        }
        if (closed || c.generation!=stats.generation || c.code.bytes>settings.codeLimit-stats.code_bytes) {
            std::string why;
            if (!engine->remove(c.code,why)) throw std::runtime_error(why);
            s.reason=closed ? "retired before publication" : "JIT_LIMIT: code bytes";
            return;
        }
        s.bytes=c.code.bytes;
        s.code=std::move(c.code);
        ++stats.live_modules;
        ++stats.compiled;
        stats.code_bytes+=s.bytes;
    }

    void request(int pc,Slot& s) {
        if (s.attempts || !s.reason.empty() || pending.valid()) return;
        if (initFailed) { s.reason="JIT_COMPILE: engine unavailable"; return; }
        if (stats.compiled>=settings.maxFunctions || stats.code_bytes>=settings.codeLimit) {
            s.reason="JIT_LIMIT: cache full";
            return;
        }
        ++s.attempts;
        ++stats.attempts;
        if (settings.mode=="background") {
            // At most one worker owns the compiler. It only reads immutable SSA
            // and returns a private resource; the VM thread publishes on a call.
            try {
                pendingSince=now();
                pending=std::async(std::launch::async,[this,pc,fn=s.fn]{ return compile(pc,*fn); });
            } catch (const std::exception& e) { s.reason=std::string("JIT_COMPILE: ")+e.what(); }
        } else publish(compile(pc,*s.fn));
    }

    static int dispatch(void* user,int /*pc*/,int target,uint32_t arg,uint32_t* output) noexcept {
        auto& self=*static_cast<Program*>(user);
        try { return self.invoke(target,arg,*output); }
        catch (...) { return DVM_JIT_ERROR; }
    }

    int invoke(int target,uint32_t arg,uint32_t& output) {
        if (pending.valid() && pending.wait_for(std::chrono::seconds(0))==std::future_status::ready)
            publish(pending.get());
        auto& s=slots.at(target);
        if (!s.eligible) return JIT_MISS;
        if (!s.code.entry) {
            auto* observed=dvm_jit_get(vm.get(),target);
            if (!observed || !observed->hot) return JIT_MISS;
            request(target,s);
            if (!s.code.entry) return JIT_MISS;
        }
        JitCall call{JIT_CALL_ABI,arg,0,UINT32_MAX,dvm_jit_remaining(vm.get()),
                     dvm_jit_depth_remaining(vm.get()),0,vm.get(),dvm_jit_allocate,dvm_jit_release};
        int status=s.code.entry(&call);
        dvm_jit_set_remaining(vm.get(),call.remaining);
        if (status!=JIT_OK) {
            faultFunction=s.name;
            if (call.location<s.code.locations.size()) faultLocation=location(s.code.locations[call.location]);
            return status<0 ? status : DVM_JIT_ERROR;
        }
        if (!s.firstUse) s.firstUse=stats.runs+1;
        ++stats.hits;
        output=call.result;
        return JIT_OK;
    }
};

void Program::report(const char* path) const {
    rapidjson::StringBuffer buffer;
    rapidjson::Writer<rapidjson::StringBuffer> w(buffer);
    auto num=[&](const char* key,uint64_t n){ w.Key(key); w.Uint64(n); };
    auto str=[&](const char* key,const std::string& s){ w.Key(key); w.String(s.c_str()); };
    w.StartObject();
    str("mode",settings.mode);
    str("disabled",source.disabled);
    num("generation",stats.generation);
    num("entry_ns",entryNs);
    num("first_result_ns",firstNs);
    num("frontend_ns",frontendNs);
    num("capture_ns",source.captureNs);
    num("load_ns",loadNs);
    num("init_ns",initNs);
    num("compile_ns",compileNs);
    num("compiler_cpu_ns",compilerCpuNs);
    num("background_pending_ns",pendingNs);
    num("background_join_ns",joinNs);
    num("close_ns",closeNs);
    num("first_kib",firstKiB);
    num("peak_kib",memoryKiB("VmHWM:"));
    num("code_bytes",stats.code_bytes);
    num("ir_bytes",stats.ir_bytes);
    num("live_modules",stats.live_modules);
    num("allocations",stats.allocations);
    num("frees",stats.frees);
    num("calls_threshold",settings.calls);
    num("backedge_threshold",settings.backedges);
    num("budget",settings.budget);
    num("depth",settings.depth);
    w.Key("errors"); w.StartArray();
    if (!error.empty()) w.String(error.c_str());
    w.EndArray();
    w.Key("functions"); w.StartArray();
    for (auto& [pc,s]:slots) {
        auto& c=s.counters;
        w.StartObject();
        str("name",s.name);
        num("entry",pc);
        num("end",s.range->end);
        num("frame_bytes",s.range->frameBytes);
        w.Key("eligible"); w.Bool(s.eligible);
        str("reason",s.reason);
        num("entries",c.entries);
        num("completed",c.completed);
        num("backedges",c.backedges);
        num("attempts",s.attempts);
        num("hits",c.hits);
        num("misses",c.misses);
        num("compile_ns",s.compileNs);
        num("code_bytes",s.bytes);
        num("first_use",s.firstUse);
        w.EndObject();
    }
    w.EndArray();
    w.Key("runs"); w.StartArray();
    for (auto& s:samples) {
        w.StartObject();
        w.Key("answer"); w.Int(s.answer);
        num("ns",s.ns);
        num("hits",s.hits);
        w.EndObject();
    }
    w.EndArray();
    w.EndObject();
    if (std::strcmp(path,"-")==0) std::cout<<buffer.GetString()<<'\n';
    else {
        std::ofstream stream(path,std::ios::binary);
        stream<<buffer.GetString()<<'\n';
        stream.close();
        if (!stream) throw std::runtime_error(std::string("cannot write trace ")+path);
    }
}
}
}

using namespace dumlet::jit;
struct dj_session {
    std::thread::id owner=std::this_thread::get_id();
    std::unique_ptr<Program> program;
    std::string failure;
    bool busy=false, trace=false;
};

namespace {
bool owned(const dj_session* s) { return s && s->owner==std::this_thread::get_id() && !s->busy; }
template<class Action>
int guarded(dj_session* s,Action fn) noexcept {
    if (!owned(s)) return 0;
    s->busy=true;
    struct Guard { dj_session* s; ~Guard(){s->busy=false;} } guard{s};
    try { return fn() ? 1 : 0; }
    catch (const std::exception& e) {
        try { s->failure=e.what(); } catch (...) {}
    } catch (...) {}
    return 0;
}
}

extern "C" dj_session* dj_create() {
    if (inUse.test_and_set()) return nullptr;
    try { return new dj_session; }
    catch (...) { inUse.clear(); return nullptr; }
}

extern "C" int dj_load(dj_session* s,int argc,const char*const* argv) {
    return guarded(s,[&]{
        s->failure.clear();
        s->program.reset();
        if (!argv || argc<=0) throw std::invalid_argument("empty source list");
        s->program=std::make_unique<Program>(s->trace);
        s->program->load(argc,argv);
        return true;
    });
}
extern "C" int dj_run(dj_session* s,int32_t* result) {
    return guarded(s,[&]{ return s->program && s->failure.empty() && result && s->program->run(*result); });
}
extern "C" int dj_get_stats(const dj_session* s,dj_stats* out) {
    if (!owned(s) || !s->program || !out) return 0;
    *out=s->program->stats;
    return 1;
}
extern "C" const char* dj_error(const dj_session* s) {
    if (!owned(s)) return "invalid session or thread";
    if (!s->failure.empty()) return s->failure.c_str();
    return s->program ? s->program->error.c_str() : "no program";
}
extern "C" int dj_trace(dj_session* s,int enabled) {
    if (!owned(s)) return 0;
    s->trace=enabled!=0;
    return 1;
}
extern "C" int dj_finish(dj_session* s,const char* path) {
    return guarded(s,[&]{
        if (!s->program) return false;
        s->program->close();
        if (path && *path) s->program->report(path);
        return s->failure.empty() && s->program->error.empty();
    });
}
extern "C" void dj_destroy(dj_session* s) {
    if (!owned(s)) return;
    delete s;
    inUse.clear();
}
