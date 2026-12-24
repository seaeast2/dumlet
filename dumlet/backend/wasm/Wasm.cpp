#include "../../stdafx.h"
#include "Wasm.h"
#include "../Tools.h"
#include "WasmSource.h"

namespace dumlet::backend {
std::string emitWasm(const Module& m) {
    // Clang structures the CFG and links the same small C scheduler as native.
    // No interpreter, Asyncify, JSPI, thread or WASI host is required at runtime.
    Scratch tmp;
    tmp.save("program.c",emitWasmSource(m));
    fs::path runtime = setting("DUMLET_RUNTIME","dvm");
    fs::path sysroot = setting("DUMLET_WASI_SYSROOT","out/async-tools/sysroot/usr");
    if (!fs::exists(sysroot)) sysroot = "/usr";
    auto tools = sysroot/"lib/llvm-21";
    std::vector<std::string> args = {setting("DUMLET_CLANG","clang"),"--target=wasm32-wasi",
        "--sysroot="+sysroot.string(),"-std=c11","-O2","-nostartfiles","-I"+runtime.string(),
        (tmp.dir/"program.c").string(),(runtime/"dvm_task.c").string(),
        "-Wl,--no-entry","-Wl,--export-memory","-Wl,--max-memory=67108864",
        "-Wl,--export=dumlet_init","-Wl,--export=dumlet_tick","-Wl,--export=dumlet_post_event",
        "-Wl,--export=dumlet_error","-Wl,--export=dumlet_request","-Wl,--export=dumlet_destroy","-Wl,--allow-undefined",
        "-o",(tmp.dir/"program.wasm").string()};
    if (fs::exists(sysroot/"bin/wasm-ld-21")) args.push_back("-B"+(sysroot/"bin").string());
    auto builtins = tools/"lib/clang/21/lib/wasi/libclang_rt.builtins-wasm32.a";
    if (fs::exists(builtins)) {
        args.push_back("-nodefaultlibs");
        args.push_back("-lc");
        args.push_back(builtins.string());
    }
    runTool(args);
    runTool({setting("DUMLET_WASM_VALIDATE","wasm-validate"),(tmp.dir/"program.wasm").string()});
    return tmp.read("program.wasm");
}
}
