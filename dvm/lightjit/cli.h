#include "lightjit.h"

typedef struct {
    lj_options options;
    const char *path;
    unsigned seen, repeat;
    uint64_t load_ns;
} lj_cli;

static int lj_option(lj_cli *cli, const char *arg) {
    static const char *names[] = {
        "--lightjit=", "--lightjit-calls=", "--lightjit-backedges=",
        "--lightjit-code-kib=", "--lightjit-memory-kib=", "--lightjit-stats=",
        "--repeat="
    };
    lj_options *o = &cli->options;
    uint32_t *values[] = {NULL, &o->calls, &o->backedges, &o->code_kib,
                          &o->memory_kib, NULL, &cli->repeat};
    for (unsigned i = 0; i < sizeof names / sizeof *names; ++i) {
        size_t n = strlen(names[i]);
        if (strncmp(arg, names[i], n)) continue;
        if (cli->seen & (1u << i) || !arg[n]) return -1;
        cli->seen |= 1u << i;
        arg += n;
        if (!i) {
            if (!strcmp(arg, "off")) o->mode = LJ_OFF;
            else if (!strcmp(arg, "profile")) o->mode = LJ_PROFILE;
            else if (!strcmp(arg, "auto")) o->mode = LJ_AUTO;
            else return -1;
        } else if (i == 5) cli->path = arg;
        else {
            char *end;
            errno = 0;
            unsigned long v = strtoul(arg, &end, 10);
            if (!isdigit((unsigned char)*arg) || errno || *end || v > UINT32_MAX ||
                (i == 6 && (!v || v > 1000000))) return -1;
            *values[i] = v;
        }
        return 1;
    }
    return 0;
}
static uint64_t lj_timestamp(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC,&t);
    return (uint64_t)t.tv_sec*1000000000 + t.tv_nsec;
}

static unsigned lj_peak_kib(void) {
    FILE *f = fopen("/proc/self/status","r");
    unsigned peak = 0;
    char line[160];
    if (f) {
        while (fgets(line,sizeof line,f))
            if (sscanf(line,"VmHWM: %u",&peak) == 1) break;
        fclose(f);
    }
    return peak;
}

static int lj_run_cli(dvm_ctx *vm, lj_cli *cli, int twice) {
    FILE *out = cli->path ? fopen(cli->path, "w") : NULL;
    if (cli->path && !out) { perror(cli->path); return 1; }
    if (out) fputs("{\"runs\":[", out);
    for (unsigned i = 0; i < (twice ? 2 : cli->repeat); i++) {
        if (!out) { dvm_run(vm); continue; }
        uint64_t hits = lj_read(vm).hits;
        uint64_t t = lj_timestamp();
        dvm_run(vm);
        uint64_t duration = lj_timestamp() - t;
        fprintf(out, "%s{\"eax\":%d,\"hits\":%" PRIu64 ",\"ns\":%" PRIu64 "}",
                         i ? "," : "", vm->mem->registers[EAX].i32, lj_read(vm).hits - hits,
                         duration);
    }
    if (!out) return 0;
    fprintf(out,"],\"load_ns\":%" PRIu64 ",\"peak_kib\":%u,\"stats\":",cli->load_ns,lj_peak_kib());
    lj_report(vm, out);
    fputs("}\n", out);
    int error = ferror(out);
    return fclose(out) || error;
}
