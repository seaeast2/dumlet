#include "native/dumlet_program.h"
#include <stdio.h>
#include <stdlib.h>

#define CHECK(expr) do { if (!(expr)) { fprintf(stderr, "%d: %s failed\n", __LINE__, #expr); exit(2); } } while (0)

static int calls;
static int callback(void *user, const dn_value *args, size_t n, dn_value *out) {
    CHECK(n == 1 && args[0].bits == 41 && user);
    ++calls;
    out->bits = args[0].bits + 1;
    return *(int *)user;
}

int main(void) {
    dn_error e = {0};
    dn_instance *i = NULL;
    dn_binding table[2] = {{"callback", "ii", callback}, {"callback", "ii", callback}};
    dn_config cfg = {0};
    cfg.bindings = table;
    for (int n = 0; n <= 2; ++n) {
        cfg.binding_count = (size_t)n;
        table[0].signature = n == 1 ? "fi" : "ii";
        CHECK(dn_create(&cfg, &i, &e) == -1 && !i && e.code);
    }
    cfg.binding_count = 1;
    for (int ok = 0; ok <= 1; ++ok) {
        cfg.user = &ok;
        CHECK(dn_create(&cfg, &i, &e) == 1);
        int32_t value = 17;
        calls = 0;
        int status = dn_run(i, &value);
        CHECK(calls == 1);
        if (ok) CHECK(status == 1 && value == 42);
        else CHECK(status == -1 && value == 17 && dn_last_error(i, &e) == 1 &&
                   e.code == DN_CALL && e.line && e.column);
        dn_destroy(i);
    }
    return 0;
}
