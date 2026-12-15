#pragma once
#include <stddef.h>
#include <stdint.h>

/* One Unicode scalar. Reject overlong forms, UTF-16 surrogates, NUL and
 * truncated input. A negative result leaves the cursor unchanged. */
static inline int dvm_utf8_next(const char** cursor, const char* end)
{
    const unsigned char* p = (const unsigned char*)*cursor;
    if (*cursor >= end || !*p) return -1;
    unsigned first = *p++;
    if (first < 128) { ++*cursor; return (int)first; }
    if (first < 0xc2 || first > 0xf4) return -1;
    int n = first < 0xe0 ? 1 : first < 0xf0 ? 2 : 3;
    unsigned scalar = first & (0x7f >> (n + 1));
    if (end - *cursor <= n) return -1;
    for (int i = 0; i < n; ++i) {
        if ((*p & 0xc0) != 0x80) return -1;
        scalar = (scalar << 6) | (*p++ & 63);
    }
    if ((n == 2 && scalar < 0x800) || (n == 3 && scalar < 0x10000) ||
        (scalar >= 0xd800 && scalar <= 0xdfff) || scalar > 0x10ffff) return -1;
    *cursor = (const char*)p;
    return (int)scalar;
}

static inline int dvm_utf8_count(const char* p, size_t size)
{
    const char* end = p + size;
    int length = 0;
    while (p < end) {
        if (dvm_utf8_next(&p, end) < 0) return -1;
        ++length;
    }
    return length;
}
