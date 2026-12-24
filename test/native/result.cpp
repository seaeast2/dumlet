// Minimal C++17 host for a C11-compiled synchronous Dumlet program.
#include "native/dumlet_program.h"
#include <cinttypes>
#include <cstdio>

int main() {
    dn_config config{};
    config.size = sizeof config;
    config.version = DN_ABI_VERSION;
    config.output = [](void *, const char *bytes, size_t length) {
        std::fwrite(bytes, 1, length, stdout);
    };
    dn_error error{};
    dn_instance *instance = nullptr;
    int32_t value = 0;
    int status = dn_create(&config, &instance, &error);
    if (status == 1) {
        status = dn_run(instance, &value);
        if (status < 0) dn_last_error(instance, &error);
    }
    dn_destroy(instance);
    if (status != 1) {
        std::fprintf(stderr, "%s:%u:%u: %s\n", error.file, unsigned(error.line),
                     unsigned(error.column), error.message);
        return 1;
    }
    std::printf("%" PRId32 "\n", value);
    return 0;
}
