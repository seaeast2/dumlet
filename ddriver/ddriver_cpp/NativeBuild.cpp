#include "NativeBuild.h"
#include "Context.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <utility>
#ifdef _WIN32
#include <process.h>
#else
#include <unistd.h>
#endif

namespace fs = std::filesystem;

namespace {
std::string setting(const char* key, const char* fallback) {
    const char* value = std::getenv(key);
    return value && *value ? value : fallback;
}

// Keep the executable on the destination volume, even when TMPDIR is elsewhere.
struct Stage {
    fs::path dir;

    explicit Stage(const fs::path& parent) {
#ifdef _WIN32
        const int pid = _getpid();
#else
        const int pid = getpid();
#endif
        for (int n = 0; n < 100; ++n) {
            dir = parent / (".dumlet-" + std::to_string(pid) + "-" + std::to_string(n));
            if (fs::create_directory(dir)) return;
        }
        throw std::runtime_error("cannot create native build directory");
    }
    ~Stage() {
        std::error_code ec;
        fs::remove_all(dir, ec);
    }
};

void separate(const fs::path& dest, const fs::path& source) {
    if (fs::weakly_canonical(dest) == fs::weakly_canonical(source) ||
        (fs::exists(dest) && fs::exists(source) && fs::equivalent(dest, source)))
        throw std::runtime_error("conflicting native output path: " + dest.string());
}

void validateOutput(const fs::path& path, const fs::path& compiler, const fs::path& runtime) {
    if (fs::is_symlink(path) || (fs::exists(path) && !fs::is_regular_file(path)))
        throw std::runtime_error("not a regular output file: " + path.string());
    if (!fs::exists(path)) return;
    separate(path, compiler);
    separate(path, compiler.parent_path() / ("dl" + compiler.extension().string()));
    separate(path, runtime / "include" / "dvm_utf8.h");
    separate(path, runtime / "dvm_task.h");
    if (fs::is_directory(runtime / "native"))
        for (const auto& file : fs::directory_iterator(runtime / "native"))
            separate(path, file.path());
}

std::vector<std::string> linkCommand(const fs::path& source, const fs::path& executable,
                                     const fs::path& runtime) {
    const auto cli = runtime / "native" / "cli.c";
#ifdef _WIN32
    const auto cc = setting("DUMLET_CC", "cl");
    std::string name = fs::path(cc).stem().string();
    std::transform(name.begin(), name.end(), name.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (name == "cl" || name == "clang-cl") {
        return {cc, "/nologo", "/TC", "/std:c11", "/utf-8", "/O2", "/fp:strict",
                "/I" + runtime.string(), "/Fo" + source.parent_path().string() + "\\",
                source.string(), cli.string(), "/Fe" + executable.string(), "/link", "/INCREMENTAL:NO"};
    }
#else
    const auto cc = setting("DUMLET_CC", "cc");
#endif
    return {cc, "-std=c11", "-O2", "-ffp-contract=off", "-I", runtime.string(),
            source.string(), cli.string(), "-lm", "-o", executable.string()};
}
}

bool BuildNative(Context& context, std::vector<std::string> args) {
    fs::path dest = context.final_output_file();
#ifdef _WIN32
    dest += ".exe";
#endif
    const auto runtime = fs::absolute(setting("DUMLET_RUNTIME", "dvm"));
    validateOutput(dest, args.front(), runtime);
    Stage stage(dest.parent_path());
    auto source = stage.dir / "program.c";
    auto deps = stage.dir / "source.deps";
    // Ask the compiler for the actual source list, including imported files.
    fs::path requested;
    auto dep = std::find(args.begin(), args.end(), "--depfile");
    if (dep == args.end()) args.insert(args.end(), {"--depfile", deps.string()});
    else {
        requested = fs::absolute(*++dep);
        validateOutput(requested, args.front(), runtime);
        separate(dest, requested);
        *dep = deps.string();
    }
    args.insert(args.end(), {"-o", source.string()});
    if (!RunTool(std::move(args), source.string(), context.verbos())) return false;
    std::ifstream files(deps, std::ios::binary);
    if (!files || files.peek() == EOF) throw std::runtime_error("missing native dependencies");
    std::string path;
    while (std::getline(files, path, '\0')) {
        separate(dest, path);
        if (!requested.empty()) separate(requested, path);
    }
    files.close();

    // The emitter labels its C file with the ABI and entry kind. v2 synchronous
    // modules require only headers and the CLI host, never a DVM interpreter.
    std::ifstream program(source);
    std::string header;
    std::getline(program, header);
    if (header == "/* Dumlet Native C v2: async */")
        throw std::runtime_error("--native-exe requires synchronous main(); link the generated C "
                                 "with dvm_task.c and an async host providing clocks and events");
    if (header != "/* Dumlet Native C v2: sync */")
        throw std::runtime_error("unsupported generated Native C ABI");
    const auto executable = stage.dir / "app.exe";
    auto command = linkCommand(source, executable, runtime);
    if (!RunTool(std::move(command), executable.string(), context.verbos())) return false;
#ifndef _WIN32
    if (access(executable.c_str(), X_OK) != 0)
        throw std::runtime_error("C compiler did not produce an executable");
#endif
    if (!requested.empty()) fs::copy_file(deps, requested, fs::copy_options::overwrite_existing);
    fs::rename(executable, dest);
    return true;
}
