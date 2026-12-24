#include "include/dumlet_jit.h"
#include <charconv>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

int main(int argc,char** argv) try {
    std::vector<const char*> args;
    std::string path;
    unsigned repeats=1;
    bool seen=false;
    for (int i=1;i<argc;++i) {
        std::string option(argv[i]);
        if (option=="--help") {
            std::cout<<"dumlet-jit [--jit=auto|off|profile|eager|background] [--repeat=N] "
                       "[--jit-stats=FILE] [--jit-calls=N] [--jit-backedges=N] [--jit-budget=N] "
                       "[--jit-depth=N] [--jit-code-bytes=N] [--jit-ir-bytes=N] [--jit-max-functions=N] "
                       "[--jit-llvm-opt=0|2] [-I path] [-r] [-d] [-init_once] [--verify-ir] [--dump-ir=DIR] file.dum ...\n";
            return 0;
        } else if (option.find("--repeat=")==0) {
            auto end=option.data()+option.size();
            auto r=std::from_chars(option.data()+9,end,repeats);
            if (seen || r.ec!=std::errc() || r.ptr!=end || !repeats || repeats>1000000)
                throw std::invalid_argument("expected one --repeat in [1,1000000]");
            seen=true;
        } else if (option.find("--jit-stats=")==0) {
            if (!path.empty() || option.size()==12) throw std::invalid_argument("expected one --jit-stats=FILE");
            path=option.substr(12);
        } else args.push_back(argv[i]);
    }
    std::unique_ptr<dj_session,decltype(&dj_destroy)> session(dj_create(),dj_destroy);
    auto* s=session.get();
    if (!s) throw std::runtime_error("cannot open JIT session");
    dj_trace(s,!path.empty());
    if (!dj_load(s,int(args.size()),args.data())) throw std::runtime_error(dj_error(s));
    for (unsigned n=0;n<repeats;n++) {
        int32_t value=0;
        if (!dj_run(s,&value)) {
            auto message=std::string(dj_error(s));
            dj_finish(s,path.c_str());
            throw std::runtime_error(message);
        }
    }
    if (!dj_finish(s,path.c_str())) throw std::runtime_error(dj_error(s));
    return 0;
} catch (const std::exception& e) {
    std::cerr<<"dumlet-jit: "<<e.what()<<'\n';
    return 1;
}
