#include "internal.h"
#include <sys/mman.h>
#include <time.h>

uint64_t lj_now(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000000000 + t.tv_nsec;
}

void lj_drop(lj_state *j, lj_site *s) {
    if (!s->page || s->active) return;
    void *old = s->page;
    s->page = NULL;
    munmap(old, s->mapped);
    j->stats.code_bytes -= s->mapped;
    j->stats.live_pages -= s->mapped / j->page_size;
}

const char *lj_publish(lj_state *j, lj_site *s, lj_region *r) {
    unsigned page = j->page_size;
    if (!page || page > (1u << 20)) return "page-size";
    unsigned size = (r->length + page - 1) / page * page;
    uint64_t limit = (uint64_t)j->opt.memory_kib * 1024;
    uint64_t code = (uint64_t)j->opt.code_kib * 1024;
    uint64_t fixed = sizeof *j + sizeof *r + 4096;
    if (size > code) return "code-limit";
    if (fixed + size > limit) return "memory-limit";
    while (j->stats.code_bytes + size > code ||
           j->stats.code_bytes + fixed + size > limit) {
        lj_site *victim = NULL;
        for (int i = 0; i < j->count; ++i) {
            lj_site *p = j->sites + i;
            if (p->page && !p->active && (!victim || p->stamp < victim->stamp))
                victim = p;
        }
        if (!victim) return "busy";
        lj_drop(j, victim);
        victim->reason = "evicted";
        ++j->stats.evictions;
    }
#ifdef LJ_TEST_FAILURE
    if (LJ_TEST_FAILURE == 1) return "allocation";
#endif
    void *p = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (p == MAP_FAILED) return "allocation";
    uint64_t peak = fixed + size + j->stats.code_bytes;
    if (peak > j->stats.peak_bytes) j->stats.peak_bytes = peak;
    memcpy(p, r->code, r->length);
    __builtin___clear_cache((char *)p, (char *)p + r->length);
    if (
#ifdef LJ_TEST_FAILURE
        LJ_TEST_FAILURE == 2 ||
#endif
        mprotect(p, size, PROT_READ | PROT_EXEC)) {
        munmap(p, size);
        return "protection";
    }
    s->page = p;
    s->mapped = size;
    s->bytes = r->length;
    s->stamp = ++j->clock;
    j->stats.live_pages += size / page;
    j->stats.code_bytes += size;
    ++s->compiled;
    return NULL;
}
