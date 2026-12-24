// Link this C++17 host with a separately compiled C11 translation unit.
#include "native/dumlet_program.h"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>

#define CHECK(expr) do { if (!(expr)) { std::fprintf(stderr, "%d: %s failed\n", __LINE__, #expr); std::exit(1); } } while (0)

struct State {
    dn_instance *instance = nullptr;
    int outputs = 0;
    int value = 0;
    bool destroy = false;
};

static void output(void *user, const char *bytes, size_t size) {
    auto& s = *static_cast<State *>(user);
    CHECK(size == 1 && bytes[0] >= '0' && bytes[0] <= '9');
    ++s.outputs;
    s.value = bytes[0] - '0';
    int32_t nested = 8;
    CHECK(dn_run(s.instance, &nested) == -1 && nested == 8);
    if (s.destroy) dn_destroy(s.instance);
}

static void start(State& state) {
    dn_config cfg{};
    dn_error error{};
    cfg.user = &state;
    cfg.output = output;
    CHECK(dn_create(&cfg, &state.instance, &error) == 1 && state.instance);
}

static void invalid_config() {
    dn_instance *p = nullptr;
    dn_error error{};
    dn_config cfg{};
    cfg.version = DN_ABI_VERSION + 1;
    CHECK(dn_create(&cfg, &p, &error) == -1 && !p && error.code != DN_OK);
    cfg.version = DN_ABI_VERSION;
    cfg.size = 1;
    CHECK(dn_create(&cfg, &p, &error) == -1 && !p && error.code != DN_OK);
    CHECK(dn_last_error(nullptr, &error) == -1);
    dn_destroy(nullptr);
}

static void event() {
    State a, b;
    start(a);
    start(b);
    int32_t unused = 123;
    CHECK(dn_run(a.instance, &unused) == -1 && unused == 123);
    CHECK(dn_tick(a.instance, 0, 0) == 0 && dn_tick(b.instance, 0, 0) == 0);
    uint64_t x = dn_request(a.instance, 42);
    uint64_t y = dn_request(b.instance, 42);
    CHECK(x && y && x != y);
    CHECK(dn_post_event(a.instance, y, 1, 4) == 0);
    CHECK(dn_post_event(b.instance, y, 1, 7) == 1);
    CHECK(dn_post_event(b.instance, y, 1, 6) == 0);
    CHECK(dn_tick(b.instance, 1, UINT64_C(1) << 40) == 1);
    CHECK(dn_tick(b.instance, 2, UINT64_C(1) << 41) == -1);
    CHECK(b.outputs == 1 && b.value == 7 && !a.outputs);
    CHECK(!dn_inspect(b.instance).tasks.tasks);
    dn_destroy(b.instance);
    start(b);
    CHECK(dn_tick(b.instance, 0, 0) == 0);
    CHECK(!dn_post_event(b.instance, y, 1, 9));
    dn_destroy(b.instance);
    CHECK(dn_post_event(a.instance, x, 1, 5) == 1);
    CHECK(dn_tick(a.instance, 1, 1) == 1);
    CHECK(a.outputs == 1 && a.value == 5);
    dn_destroy(a.instance);
}

int main(int argc, char **argv) {
    CHECK(argc == 2);
    invalid_config();
    if (std::strcmp(argv[1], "event") == 0) {
        event();
        return 0;
    }
    State a, b;
    start(a);
    start(b);
    CHECK(dn_tick(a.instance, 0, 0) == -1);
    const bool once = !std::strcmp(argv[1], "init_once");
    for (int i = 1; i <= 100; ++i) {
        for (auto *state : {&a, &b}) {
            int32_t result = -1;
            CHECK(dn_run(state->instance, &result) == 1);
            CHECK(result == (once ? 1 : i));
            CHECK(state->outputs == i && state->value == 3);
        }
    }
    dn_destroy(a.instance);
    dn_destroy(b.instance);
    // Destruction requested during a callback must wait until the call unwinds.
    State c;
    start(c);
    c.destroy = true;
    int32_t result;
    dn_run(c.instance, &result);
    CHECK(c.outputs == 1);
    return 0;
}
