/* Use the public embedded VM interface. Linker wrapping observes the task pool
 * on instance creation, outside the timed calls. Only one instance is live. */
#include "dvm_embed.h"
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define CHECK(x) do { if (!(x)) { \
    fprintf(stderr, "%s:%d: %s failed (%s)\n", __FILE__, __LINE__, #x, dvm_last_error()); \
    exit(1); \
} } while (0)

static da_pool *pool;
da_pool *__real_da_new(uint64_t, const da_limits *);
da_pool *__wrap_da_new(uint64_t id, const da_limits *limits) {
    pool = __real_da_new(id, limits);
    return pool;
}

static uint64_t clock_ns(void) {
    struct timespec t;
    CHECK(clock_gettime(CLOCK_MONOTONIC, &t) == 0);
    return (uint64_t)t.tv_sec * 1000000000 + t.tv_nsec;
}

static dvm_action frame(void *user, int slot, int index, int sum, int state, int *result) {
    int *next = user;
    (void)result;
    CHECK(slot == 55 && index == *next && state == 1);
    /* Each update adds 4 complete periods of 0..31 minus the final value. */
    int rest = index % 32;
    CHECK(sum == 1984*index - (index/32)*496 - rest*(rest-1)/2);
    ++*next;
    return DVM_SUSPEND;
}

static dvm_program *load(const char *path) {
    FILE *fp = fopen(path, "rb");
    CHECK(fp && !fseek(fp, 0, SEEK_END));
    long size = ftell(fp);
    CHECK(size > 0);
    rewind(fp);
    char *text = malloc(size);
    CHECK(text && fread(text, 1, size, fp) == (size_t)size);
    fclose(fp);
    dvm_binding binding = {"frame", 55};
    dvm_program *p = dvm_program_load(text, size, &binding, 1);
    CHECK(p);
    free(text);
    return p;
}

static dvm_result step(dvm_instance *vm, int tick, int i, unsigned budget, unsigned us) {
    if (tick) return dvm_tick(vm, i, i * 16, budget, us);
    return dvm_resume(vm, i, budget, us);
}

/* Check both sides of the exact instruction boundary of the first invocation
 * and verify that an exhausted instance cannot resume. */
static void limits(dvm_program *p, int tick, unsigned first, int calls) {
    for (int mode = 0; mode < 3; ++mode) {
        int next = 0;
        dvm_instance *vm = dvm_instance_create(p, frame, &next);
        CHECK(vm);
        unsigned budget = first - (mode == 1);
        dvm_result state = step(vm, tick, 0, budget, mode == 2 ? 0 : 1000000);
        if (!mode) {
            CHECK(state == (calls == 1 ? DVM_DONE : DVM_FRAME));
            CHECK(dvm_steps(vm) == first);
        } else {
            CHECK(state == DVM_LIMIT && strstr(dvm_last_error(), "execution limit"));
            CHECK(dvm_steps(vm) == (mode == 1 ? first : 1));
            CHECK(step(vm, tick, 1, first, 1000000) == DVM_ERROR);
        }
        dvm_instance_destroy(vm);
    }
}

int main(int argc, char **argv) {
    CHECK(argc == 7);
    dvm_program *p = load(argv[1]);
    int tick = atoi(argv[2]), calls = atoi(argv[3]);
    int warm = atoi(argv[5]), count = atoi(argv[6]);
    CHECK(calls >= 1 && calls <= 256 && warm >= 0 && count > 0);
    uint64_t ns[256];
    unsigned steps[256];
    for (int trial = -warm; trial < count; ++trial) {
        int next = 0;
        pool = NULL;
        dvm_instance *vm = dvm_instance_create(p, frame, &next);
        CHECK(vm && (!!pool == tick));
        for (int i = 0; i < calls; ++i) {
            int last = i == calls - 1;
            uint64_t start = clock_ns();
            dvm_result result = step(vm, tick, i, 10000000, 1000000);
            ns[i] = clock_ns() - start;
            steps[i] = dvm_steps(vm);
            CHECK(result == (last ? DVM_DONE : DVM_FRAME));
            CHECK(!strcmp(dvm_output(vm), last ? argv[4] : ""));
        }
        CHECK(tick || next == calls - 1);
        da_stats stats = {0};
        if (pool) {
            stats = da_inspect(pool);
            CHECK(stats.created == stats.completed && !stats.tasks && !stats.bytes);
            CHECK(!stats.waiters && !stats.frames && !stats.ready && !stats.pending);
        }
        if (trial >= 0) {
            printf("%u %u %u", stats.created, stats.peak_tasks, stats.peak_bytes);
            for (int i = 0; i < calls; ++i) printf(" %" PRIu64 " %u", ns[i], steps[i]);
            putchar('\n');
        }
        dvm_instance_destroy(vm);
    }
    limits(p, tick, steps[0], calls);
    dvm_program_release(p);
    /* VmHWM belongs to this executable. getrusage can include the Python parent's
     * high water mark inherited between fork and exec. */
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
