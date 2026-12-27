#include "internal.h"

/* Compile-time switches for ablation measurements. */
#ifndef LJ_REC
#define LJ_REC 7
#endif
enum { COLD_EXITS=1, LEAF_CALL=2, FIXED_FRAME=4, SHARE_RESTORE=8 };

static void put(lj_region *r, uint32_t word) {
    if (r->length > LJ_BYTES-4) { r->error = 1; return; }
    memcpy(r->code+r->length, &word, 4);
    r->length += 4;
}

static int internal(lj_region *r, int pc) {
    return pc >= r->start && pc < r->end;
}

#if defined(__linux__) && defined(__x86_64__)
#include "emit_x64.inc"
#elif defined(__linux__) && (defined(__arm__) || defined(__aarch64__)) && __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
#include "emit_arm.inc"
#else
static const char *generate(lj_region *r) { (void)r; return "unsupported-cpu"; }
#endif

const char *lj_emit(lj_region *r) {
    int size = 0;
    for (r->pass = 0; r->pass < 2; ++r->pass) {
        r->length = 0;
        const char *why = generate(r);
        if (why) return why;
        if (r->error || !r->length || (r->pass && size != r->length)) return "encoding";
        size = r->length;
    }
    return NULL;
}
