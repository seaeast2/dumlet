/* Host for run.py --suite ffi. Every argument pointer is borrowed. */
#include "native/dumlet_program.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(expr) do { if (!(expr)) { \
    fprintf(stderr, "%d: %s failed\n", __LINE__, #expr); exit(1); \
} } while (0)

typedef struct {
    const char *scenario;
    int calls;
    char text[8];
} State;

static void check_values(dn_value v) {
    int32_t data[3];
    CHECK(v.length == sizeof data && v.bytes && !v.bits);
    memcpy(data, v.bytes, sizeof data);
    CHECK(data[0] == 7 && data[1] == -4 && data[2] == 13);
}

static int scale(void *user, const dn_value *args, size_t count, dn_value *out) {
    State *s = user;
    float f;
    CHECK(!s->calls && count == 1);
    memcpy(&f, &args[0].bits, 4);
    CHECK(f == 1.25f);
    f *= 2;
    memcpy(&out->bits, &f, 4);
    ++s->calls;
    return 1;
}

static int label(void *user, const dn_value *args, size_t count, dn_value *out) {
    State *s = user;
    float f;
    CHECK(s->calls == 1 && count == 3);
    check_values(args[0]);
    memcpy(&f, &args[1].bits, 4);
    CHECK(f == 2.5f);
    CHECK(args[2].length == 4 && !memcmp(args[2].bytes, "\xeb\x88\x88" "7", 4));
    memcpy(s->text, "\xed\x95\x9c!", 4); /* two Unicode scalars */
    if (!strcmp(s->scenario, "utf8")) s->text[0] = (char)0xc0;
    if (!strcmp(s->scenario, "nul")) s->text[1] = 0;
    out->bytes = s->text;
    out->length = 4;
    ++s->calls;
    return 1;
}

static int inspect(void *user, const dn_value *args, size_t count, dn_value *out) {
    State *s = user;
    CHECK(count == 2);
    if (!strcmp(s->scenario, "empty")) {
        CHECK(!s->calls && !args[0].length && !args[1].length);
        out->bits = 42;
    } else {
        CHECK(!strcmp(s->scenario, "mixed") && s->calls == 2);
        check_values(args[0]);
        /* Invalidate the host's previous result. The guest owns its copy. */
        memset(s->text, 0, sizeof s->text);
        CHECK(args[1].length == 4 && !memcmp(args[1].bytes, "\xed\x95\x9c!", 4));
        out->bits = 40;
    }
    ++s->calls;
    return 1;
}

static int callback(void *user, const dn_value *args, size_t count, dn_value *out) {
    State *s = user;
    CHECK(!s->calls && count == 1 && args[0].bits == 1);
    ++s->calls;
    out->bits = 2;
    return !strcmp(s->scenario, "async-ok");
}

int main(int argc, char **argv) {
    CHECK(argc == 2);
    State s = {argv[1], 0, {0}};
    int async = !strncmp(s.scenario, "async-", 6);
    int mismatch = !strcmp(s.scenario, "mismatch");
    dn_binding functions[] = {
        {"inspect", "ibs", inspect}, {"scale", "ff", scale},
        {"label", mismatch ? "sifs" : "sbfs", label}, {"callback", "ii", callback}
    };
    dn_instance *instance = NULL;
    dn_config cfg = {0};
    dn_error error = {0};
    cfg.user = &s;
    cfg.bindings = async ? functions + 3 : functions;
    cfg.binding_count = async || !strcmp(s.scenario, "empty") || !strcmp(s.scenario, "stale") ? 1 : 3;
    int status = dn_create(&cfg, &instance, &error);
    if (mismatch) {
        CHECK(status == -1 && !instance && error.code == DN_CALL && !s.calls);
        return 0;
    }
    CHECK(status == 1 && instance);
    memset(functions, 0, sizeof functions);
    int32_t answer = 99;
    status = async ? dn_tick(instance, 0, 0) : dn_run(instance, &answer);
    if (!strcmp(s.scenario, "mixed") || !strcmp(s.scenario, "empty")) {
        CHECK(status == 1 && answer == 42 && s.calls == (!strcmp(s.scenario, "empty") ? 1 : 3));
        dn_stats stats = dn_inspect(instance);
        CHECK(!stats.live_blocks && !stats.live_bytes && stats.allocations == stats.frees);
    } else if (!strcmp(s.scenario, "async-ok")) {
        CHECK(status == 1 && s.calls == 1 && !dn_inspect(instance).tasks.tasks);
    } else {
        CHECK(status == -1 && answer == 99 && dn_last_error(instance, &error) == 1);
        CHECK(error.line && error.code == (async ? DN_CALL : DN_MEMORY));
        CHECK(s.calls == (async ? 1 : !strcmp(s.scenario, "stale") ? 0 : 2));
        int before = s.calls;
        status = async ? dn_tick(instance, 1, 1) : dn_run(instance, &answer);
        CHECK(status == -1 && s.calls == before && answer == 99);
    }
    dn_destroy(instance);
    return 0;
}
