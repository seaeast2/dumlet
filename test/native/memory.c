/* Exercise address and ownership invariants not directly expressible in Dumlet. */
#include "native/dn_memory.h"
#include <stdio.h>

#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr, "%d: %s (%s)\n", __LINE__, #condition, m.error ? m.error : "no guest error"); \
    return 1; \
} } while (0)

#define CALL(name, a, b, c) dn_builtin(&m, #name, a, b, c, 0)
#define EXPECT_FAILURE(operation, reason) do { \
    CHECK(!m.error); \
    (void)(operation); \
    CHECK(m.error && strstr(m.error, reason)); \
    dn_mem_destroy(&m); \
    CHECK(dn_mem_init(&m, 1024, 0)); \
} while (0)

int main(void) {
    dn_memory m;
    CHECK(dn_mem_init(&m, 1024, 0));
    uint32_t p = dn_alloc(&m, 64, 0);
    uint32_t end = dn_ptr(&m, p, (int32_t)dn_array_index(&m, p, 15, 4, 0));
    CHECK(end == p + 60 && dn_load(&m, end) == 0);
    dn_store(&m, end, UINT32_C(0xf1234567));
    CHECK(dn_load(&m, end) == UINT32_C(0xf1234567));
    dn_release(&m, p);
    CHECK(!m.error && !m.live_blocks && m.allocations == 1 && m.frees == 1 && m.peak_bytes == 64);
    uint32_t q = dn_alloc(&m, 64, 0);
    CHECK(q > end && !dn_load(&m, q + 60));
    EXPECT_FAILURE(dn_load(&m, end), "use after free");
    p = dn_alloc(&m, 4, 0);
    dn_release(&m, p);
    EXPECT_FAILURE(dn_release(&m, p), "double free");
    p = dn_alloc(&m, 8, 0);
    EXPECT_FAILURE(dn_release(&m, p + 4), "non-base");
    p = dn_alloc(&m, 0, 0);
    CHECK(p && !dn_span_size(&m, p));
    EXPECT_FAILURE(dn_load(&m, p), "bounds");
    EXPECT_FAILURE(dn_alloc(&m, 1025, 0), "heap limit");
    EXPECT_FAILURE(dn_array_size(&m, 1 << 30, 4), "overflow");
    EXPECT_FAILURE(dn_array_size(&m, -2, 8), "negative");
    p = dn_alloc(&m, 4, 0);
    q = dn_alloc(&m, 4, 0);
    EXPECT_FAILURE(dn_ptr(&m, p, (int32_t)(q - p)), "bounds");
    p = dn_alloc(&m, 4, 0);
    EXPECT_FAILURE(dn_ptr(&m, p, -4), "bounds");
    p = dn_alloc(&m, 24, 0);
    uint32_t lengths[2] = {2, 3};
    dn_array_shape(&m, p, 2, lengths);
    CHECK(dn_array_index(&m, p, 1, 12, 0) == 12);
    CHECK(dn_array_index(&m, p + 12, 2, 4, 1) == 8);
    EXPECT_FAILURE(dn_array_index(&m, p, 3, 4, 1), "bounds");
    p = dn_segment(&m, 7, 0);
    dn_store(&m, p + 1, 0x12345678);
    CHECK(dn_load(&m, p + 1) == 0x12345678);
    dn_drop_segment(&m, p);
    EXPECT_FAILURE(dn_load(&m, p), "use after free");
    p = dn_segment(&m, 4, 1);
    dn_write32(dn_bytes(&m, p, 4, 2), 42);
    CHECK(dn_load(&m, p) == 42);
    EXPECT_FAILURE(dn_store(&m, p, 1), "read-only");
    /* A new offset costs 64 payload + 8 header bytes even when no prior
     * allocation remains alive. Only a single physical block is needed. */
    for (uint32_t i = 0; i < 65536; ++i) {
        p = dn_alloc(&m, 64, 0);
        CHECK(p == 12 + 72 * i && m.count == 1);
        dn_release(&m, p);
    }
    CHECK(!m.live_bytes && m.peak_bytes == 64 && m.next == 4 + 72 * 65536);
    CHECK(m.allocations == 65536 && m.frees == m.allocations);
    m.next = UINT32_MAX - 3;
    EXPECT_FAILURE(dn_alloc(&m, 16, 0), "address space");

    dn_mem_destroy(&m);
    CHECK(dn_mem_init(&m, 1024, 1));
    p = CALL(dr_alloc, 4, 2, 135);
    q = dn_ptr(&m, p, -4);
    dn_store(&m, dn_ptr(&m, p, -16), 77);
    CHECK(dn_load(&m, dn_ptr(&m, q, -12)) == 77);
    CHECK(dn_type(&m, q) == 135 && dn_ptr(&m, q, 4) == p);
    CALL(incref, q, 0, 0);
    CHECK(CALL(refcnt, p, 0, 0) == 1);
    dn_resource(&m, DA_OBJECT, p, 1);
    CHECK(!CALL(arc_delete, q, 0, 0));
    CHECK(!CALL(deadmem, 0, 0, 0));
    dn_resource(&m, DA_OBJECT, p, 0);
    CALL(incref, p, 0, 0);
    CHECK(!CALL(deadmem, 0, 0, 0)); /* re-acquired before delivery */
    q = dn_alloc(&m, 8, 0);
    CALL(arc_array, q, 2, 0);
    dn_store(&m, q, p);
    CALL(reg_deadmem, 0, 0, 0);
    CHECK(CALL(deadmem, 0, 0, 0) == q);
    CHECK(CALL(arc_delete, q, 0, 0) == 1 && !CALL(arc_delete, q, 0, 0));
    dn_release(&m, q);
    CHECK(CALL(deadmem, 0, 0, 0) == p);
    dn_release(&m, p);
    CHECK(!m.live_blocks && !m.error);

    const char text[] = "a\xEB\x88\x88\xF0\x9F\x98\x80";
    p = dn_segment(&m, sizeof text, 1);
    memcpy(dn_bytes(&m, p, sizeof text, 2), text, sizeof text);
    dn_literal(&m, p, sizeof text - 1);
    CHECK(CALL(ds_bytes, p, 0, 0) == 8 && CALL(ds_length, p, 0, 0) == 3);
    CHECK(CALL(ds_at, p, 2, 0) == 0x1f600);
    uint32_t mark = CALL(ds_mark, 0, 0, 0);
    q = CALL(ds_sub, p, 1, 1);
    CHECK(CALL(ds_index, p, q, 0) == 1);
    uint32_t capture = dn_alloc(&m, 4, 1);
    CALL(ds_box_keep, capture, 0, 0);
    CALL(ds_store, capture, q, 0);
    CALL(ds_store, capture, q, 0);
    CALL(ds_drain, mark, 0, 0);
    CHECK(!strcmp(dn_text(&m, dn_load(&m, capture)), "\xEB\x88\x88"));
    dn_resource(&m, DA_STRING, q, 1);
    CALL(ds_box_drop, capture, 0, 0);
    CHECK(!strcmp(dn_text(&m, q), "\xEB\x88\x88"));
    dn_resource(&m, DA_STRING, q, 0);
    uint32_t builder = CALL(ds_builder, 0, 0, 0);
    for (int i = 0; i < 5; ++i) builder = CALL(ds_append, builder, p, 0);
    q = CALL(ds_snapshot, builder, 0, 0);
    CALL(ds_dispose, builder, 0, 0);
    CHECK(CALL(ds_length, q, 0, 0) == 15);
    dn_resource(&m, DA_LOCAL_STRING, q, 0);
    CHECK(!m.error && !m.live_blocks && m.allocations == m.frees);
    q = CALL(ds_float, 0x80000000u, 0, 0);
    CHECK(!strcmp(dn_text(&m, q), "-0"));
    q = CALL(ds_float, 0x7f800000u, 0, 0);
    CHECK(!strcmp(dn_text(&m, q), "Infinity"));
    q = CALL(ds_float, 0x7fc00000u, 0, 0);
    CHECK(!strcmp(dn_text(&m, q), "NaN"));
    q = CALL(ds_float, 0x3f400000u, 0, 0);
    CHECK(!strcmp(dn_text(&m, q), "0.75"));
    q = CALL(ds_int, 0x80000000u, 0, 0);
    CHECK(!strcmp(dn_text(&m, q), "-2147483648"));
    CALL(ds_drain, mark, 0, 0);
    CHECK(!m.error && !m.live_blocks && m.allocations == m.frees);
    EXPECT_FAILURE(dn_copy_text(&m, "\xC0\x80", 2), "UTF-8");
    dn_mem_destroy(&m);
    return 0;
}
