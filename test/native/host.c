/* Test the complete 32-bit result via the embedding ABI, not process status. */
#include "native/dumlet_program.h"
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(expr) do { if (!(expr)) { fprintf(stderr, "line %d: %s failed\n", __LINE__, #expr); exit(2); } } while (0)

static void emit(void *user, const char *text, size_t length) {
    ++*(unsigned *)user;
    if (length) CHECK(fwrite(text, 1, length, stdout) == length);
}

static int error_report(const dn_error *error) {
    fprintf(stderr, "%s:%u:%u: %s\nDN_ERROR %d\n", error->file,
            (unsigned)error->line, (unsigned)error->column, error->message, error->code);
    return 1;
}

int main(int argc, char **argv) {
    dn_config config = {0};
    dn_instance *instance = NULL;
    dn_error error = {0};
    unsigned outputs = 0;
    int32_t result = 0;
    CHECK(argc >= 2);
    config.size = sizeof config;
    config.version = DN_ABI_VERSION;
    config.user = &outputs;
    config.output = emit;
    if (argc == 6) {
        config.budget = (uint32_t)strtoul(argv[2], NULL, 10);
        config.max_depth = (uint32_t)strtoul(argv[3], NULL, 10);
        config.frame_bytes = (uint32_t)strtoul(argv[4], NULL, 10);
        config.heap_bytes = (uint32_t)strtoul(argv[5], NULL, 10);
    }
    int status = dn_create(&config, &instance, &error);
    if (status != 1) {
        CHECK(status == -1 && !instance);
        return error_report(&error);
    }
    CHECK(instance && dn_last_error(instance, &error) == 0);
    int runs = !strcmp(argv[1], "twice") ? 2 : 1;
    for (int n = 0; n < runs; ++n) {
        result = -123456789;
        status = dn_run(instance, &result);
        if (status != 1) {
            CHECK(status == -1 && result == -123456789);
            CHECK(dn_last_error(instance, &error) == 1 && error.code && error.message[0]);
            unsigned before = outputs;
            status = dn_run(instance, &result);
            CHECK(status == -1 && result == -123456789 && before == outputs);
            dn_error first = {0};
            CHECK(dn_last_error(instance, &first) == 1 && first.code == error.code &&
                  !strcmp(first.message, error.message));
            dn_destroy(instance);
            return error_report(&error);
        }
    }
    dn_stats stats = dn_inspect(instance);
    fprintf(stderr, "DN_REPORT {\"result\":%" PRId32 ",\"outputs\":%u,\"blocks\":%u,"
                    "\"depth\":%u,\"frame\":%u,\"live\":%u,\"bytes\":%u,"
                    "\"peak\":%u,\"alloc\":%u,\"free\":%u}\n",
            result, outputs, stats.blocks, stats.peak_depth, stats.peak_frame_bytes,
            stats.live_blocks, stats.live_bytes, stats.peak_bytes, stats.allocations, stats.frees);
    dn_destroy(instance);
    dn_destroy(NULL);
    return 0;
}
