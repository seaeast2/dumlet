#pragma once
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>
#ifdef _WIN32
#include <process.h>
#else
#include <cerrno>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
extern char **environ;
#endif

namespace dumlet::backend {
namespace fs = std::filesystem;
inline std::string setting(const char* name, const std::string& fallback) {
    const char* value = std::getenv(name);
    return value && *value ? value : fallback;
}

// Pass arguments directly. Paths and symbol names must never be parsed by a shell.
inline void runTool(std::vector<std::string> args) {
    std::vector<char*> argv;
    for (auto& arg : args) argv.push_back(arg.data());
    argv.push_back(nullptr);
#ifdef _WIN32
    if (_spawnvp(_P_WAIT,argv[0],argv.data()) == 0) return;
#else
    pid_t pid;
    if (!posix_spawnp(&pid,argv[0],nullptr,nullptr,argv.data(),environ)) {
        int status;
        pid_t result;
        do result = waitpid(pid,&status,0); while (result < 0 && errno == EINTR);
        if (result == pid && WIFEXITED(status) && !WEXITSTATUS(status)) return;
    }
#endif
    throw std::runtime_error("external tool failed: " + args.front());
}
struct Scratch {
    fs::path dir;
    Scratch() {
        auto pid =
#ifdef _WIN32
            _getpid();
#else
            getpid();
#endif
        for (int n=0; n<100; ++n) {
            dir = fs::temp_directory_path() / ("dumlet-" + std::to_string(pid) + "-" + std::to_string(n));
            if (fs::create_directory(dir)) return;
        }
        throw std::runtime_error("cannot create temporary directory");
    }
    ~Scratch() { std::error_code ec; fs::remove_all(dir,ec); }
    void save(const std::string& file,const std::string& text) {
        std::ofstream out(dir/file,std::ios::binary);
        out << text;
        out.close();
        if (!out) throw std::runtime_error("cannot stage " + file);
    }
    std::string read(const std::string& file) {
        std::ifstream in(dir/file,std::ios::binary);
        if (!in) throw std::runtime_error("missing output " + file);
        return {std::istreambuf_iterator<char>(in),{}};
    }
};
}
