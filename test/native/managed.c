/* Context-only async ABI. Exercise two pools in lockstep and stop a third
 * instance early with live resources, so sanitizers also inspect teardown. */
#include "native/dumlet_program.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(expr) do { if (!(expr)) { fprintf(stderr, "%d: %s failed\n", __LINE__, #expr); exit(2); } } while (0)

typedef struct {
    dn_instance *instance;
    char text[256];
    size_t length;
    unsigned calls;
} Host;

static void output(void *user, const char *bytes, size_t n) {
    Host *host = user;
    CHECK(n < sizeof(host->text) - host->length);
    memcpy(host->text + host->length, bytes, n);
    host->length += n;
    ++host->calls;
}

static void make(Host *host) {
    dn_config cfg = {0};
    cfg.user = host;
    cfg.output = output;
    CHECK(dn_create(&cfg, &host->instance, NULL) == 1);
}

int main(int argc, char **argv) {
    CHECK(argc == 4);
    const int fixed = !strcmp(argv[1], "fixed");
    Host a = {0}, b = {0}, short_run = {0};
    make(&short_run);
    CHECK(dn_tick(short_run.instance, 0, 0) >= 0);
    dn_destroy(short_run.instance);
    make(&a);
    make(&b);
    int status = 0;
    for (uint64_t i = 0; !status && i < 100; ++i) {
        status = dn_tick(a.instance, i, 100*i);
        int other = dn_tick(b.instance, i, 100*i);
        CHECK(status >= 0 && status == other && a.length == b.length &&
              !memcmp(a.text, b.text, a.length));
    }
    CHECK(status == 1 && a.calls && a.calls == b.calls && !strcmp(a.text, argv[2]));
    if (!strcmp(argv[3], "wrapper")) CHECK(a.calls == 1);
    Host *hosts[] = {&a, &b};
    for (int i = 0; i < 2; ++i) {
        dn_stats stats = dn_inspect(hosts[i]->instance);
        da_stats s = stats.tasks;
        fprintf(stderr, "DN_END tasks=%u reserved=%u live=%u bytes=%u alloc=%u free=%u\n",
                s.created, s.reserved_bytes, stats.live_blocks, stats.live_bytes, stats.allocations, stats.frees);
        CHECK(s.created && s.created == s.completed && !s.tasks && !s.frames && !s.bytes);
        CHECK(!s.ready && !s.pending && !s.waiters && (!fixed || s.reserved_bytes));
        CHECK(!stats.live_blocks && !stats.live_bytes && stats.allocations == stats.frees);
        CHECK(dn_tick(hosts[i]->instance, 1000, 100000) == -1);
        dn_destroy(hosts[i]->instance);
    }
    return 0;
}
