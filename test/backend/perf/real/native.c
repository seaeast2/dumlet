/* Exercise the same output, clock and first-call boundaries as host.c.
 * Native C charges basic blocks, whereas the DVM counts VM instructions. */
#define _POSIX_C_SOURCE 200809L
#include "native/dumlet_program.h"
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define CHECK(x) do { if (!(x)) { \
    fprintf(stderr, "%s:%d: %s failed\n", __FILE__, __LINE__, #x); \
    exit(1); \
} } while (0)

typedef struct {
    char text[4096];
    size_t length;
} Output;

static void append(void *user, const char *bytes, size_t count) {
    Output *out = user;
    CHECK(count < sizeof(out->text) - out->length);
    memcpy(out->text + out->length, bytes, count);
    out->length += count;
}

static uint64_t clock_ns(void) {
    struct timespec t;
    CHECK(clock_gettime(CLOCK_MONOTONIC, &t) == 0);
    return (uint64_t)t.tv_sec * 1000000000 + t.tv_nsec;
}

static int step(dn_instance *instance, int tick, int i) {
    if (tick) return dn_tick(instance, i, i * 16);
    int32_t answer = 0;
    int status = dn_run(instance, &answer);
    CHECK(answer == 0);
    return status;
}

static void limits(dn_config config, int tick, unsigned first, int calls) {
    CHECK(first > 1);
    for (int less = 0; less < 2; ++less) {
        dn_instance *instance = NULL;
        dn_error error;
        Output output = {0};
        config.user = &output;
        config.budget = first - less;
        CHECK(dn_create(&config, &instance, &error) == 1);
        if (less) {
            CHECK(step(instance, tick, 0) == -1);
            CHECK(dn_last_error(instance, &error) == 1 && error.code == DN_LIMIT);
            CHECK(step(instance, tick, 0) == -1);
        } else {
            CHECK(step(instance, tick, 0) == (calls == 1));
            CHECK(dn_inspect(instance).blocks == first);
        }
        dn_destroy(instance);
    }
}

int main(int argc, char **argv) {
    CHECK(argc == 6);
    int tick = atoi(argv[1]), calls = atoi(argv[2]), warm = atoi(argv[4]), count = atoi(argv[5]);
    CHECK(calls >= 1 && calls <= 256 && warm >= 0 && count > 0);
    dn_config config = {0};
    config.output = append;
    uint64_t ns[256];
    unsigned blocks[256];
    for (int trial = -warm; trial < count; ++trial) {
        dn_instance *instance = NULL;
        dn_error error;
        Output output = {0};
        config.user = &output;
        CHECK(dn_create(&config, &instance, &error) == 1);
        for (int i = 0; i < calls; ++i) {
            int last = i == calls - 1;
            uint64_t start = clock_ns();
            int status = step(instance, tick, i);
            ns[i] = clock_ns() - start;
            blocks[i] = dn_inspect(instance).blocks;
            if (dn_last_error(instance, &error) == 1)
                fprintf(stderr, "%s:%u: %s\n", error.file, error.line, error.message);
            CHECK(status == last);
            CHECK(output.length == (last ? strlen(argv[3]) : 0));
            CHECK(!memcmp(output.text, argv[3], output.length));
        }
        dn_stats stats = dn_inspect(instance);
        da_stats tasks = stats.tasks;
        CHECK(!stats.live_blocks && !stats.live_bytes && stats.allocations == stats.frees);
        CHECK(tasks.created == tasks.completed && !tasks.tasks && !tasks.bytes);
        CHECK(!tasks.waiters && !tasks.frames && !tasks.ready && !tasks.pending);
        if (trial >= 0) {
            printf("%u %u %u %u %u %u %u", tasks.created, tasks.peak_tasks, tasks.peak_bytes,
                   tasks.reserved_bytes, stats.peak_frame_bytes, stats.peak_bytes, stats.allocations);
            for (int i = 0; i < calls; ++i) printf(" %" PRIu64 " %u", ns[i], blocks[i]);
            putchar('\n');
        }
        dn_destroy(instance);
    }
    limits(config, tick, blocks[0], calls);
    FILE *status = fopen("/proc/self/status", "r");
    char line[256];
    unsigned peak = 0;
    CHECK(status);
    while (fgets(line, sizeof line, status))
        if (sscanf(line, "VmHWM: %u", &peak) == 1) break;
    fclose(status);
    CHECK(peak);
    printf("%u\n", peak);
    return 0;
}
