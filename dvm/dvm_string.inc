/* Included by dvm_memory.c so the instrumented VM uses exactly the same
 * allocator. The arena follows the original VM address space. Offsets in
 * legacy programs, the stack top, and both fixed pools stay unchanged. */
#include "dvm_string.h"
#include "dvm_utf8.h"
#include <locale.h>
#include <math.h>

#define TEXT_BYTES (1024 * 1024)
#define TEXT_BUFFER 1
#define TEXT_FROZEN 2
typedef struct {
    int size, refs, length, kind;
} text_block;

struct dvm_strings {
    int* temps;
    int count, capacity;
    int* literals;                  /* byte length + 1, indexed by word */
    unsigned char* slots;           /* dynamic field/array/global owners */
    dvm_string_stats stats;
    int version;
};

#ifndef DVM_TEXT_REPORT
#define DVM_TEXT_REPORT(stats) ((void)0)
#endif

static void text_error(const char* reason)
{
    fprintf(stderr, "DVM string error: %s\n", reason);
#ifdef DVM_EMBEDDED
    dvm_trap(reason);
#else
    exit(72);
#endif
}

static char* text_ptr(dvm_mem* m, int offset)
{
    return (char*)m->mem_space + offset;
}

static void text_init(dvm_mem* m)
{
    struct dvm_strings* s = calloc(1, sizeof(*s));
    if (!s) text_error("state allocation failed");
    m->strings = s;
    s->literals = calloc(m->mem_space_size / 4, sizeof(int));
    s->slots = calloc(m->mem_space_size / 4, 1);
    if (!s->literals || !s->slots) text_error("slot allocation failed");
    ((text_block*)text_ptr(m, m->mem_space_size))->size = TEXT_BYTES;
}

void dvm_text_literal(dvm_mem* m, int offset, int limit)
{
    if (offset <= 0 || (offset & 3) || limit > m->mem_space_size || offset >= limit)
        text_error("invalid literal bounds");
    const char* bytes = text_ptr(m, offset);
    const char* end = memchr(bytes, 0, limit - offset);
    if (!end || dvm_utf8_count(bytes, end - bytes) < 0) text_error("invalid literal");
    m->strings->version = 1;
    m->strings->literals[offset / 4] = (int)(end - bytes) + 1;
}

static text_block* text_header(dvm_mem* m, int addr, int kind)
{
    int base = m->mem_space_size;
    if ((addr & 3) || addr < base + (int)sizeof(text_block) || addr >= base + TEXT_BYTES)
        text_error("invalid string address");
    text_block* h = (text_block*)text_ptr(m, addr) - 1;
    if (h->kind != kind || h->refs <= 0 || h->length < 0 ||
        h->length >= h->size - (int)sizeof(*h) ||
        h->size > base + TEXT_BYTES - addr + (int)sizeof(*h)) {
        ++m->strings->stats.invalid;
        text_error("invalid string block");
    }
    return h;
}

static int text_bytes(dvm_mem* m, int addr)
{
    if (!addr) return 0;
    if (addr >= m->mem_space_size) return text_header(m, addr, TEXT_FROZEN)->length;
    if (addr < 0 || (addr & 3) || !m->strings->literals[addr / 4])
        text_error("invalid literal address");
    return m->strings->literals[addr / 4] - 1;
}

const char* dvm_string_data(dvm_mem* m, int addr)
{
    /* Legacy bytecode can put its very first literal at offset zero. */
    if (!m->strings->version && addr >= 0 && addr < m->heap_offset)
        return text_ptr(m, addr);
    if (!addr) return "";
    text_bytes(m, addr);
    return text_ptr(m, addr);
}

static int text_alloc(dvm_mem* m, int capacity, int kind)
{
    if (capacity < 0 || capacity > TEXT_BYTES - (int)sizeof(text_block) - 1)
        text_error("length overflow");
    int need = (capacity + 4) / 4 * 4 + (int)sizeof(text_block);
    int base = m->mem_space_size, end = base + TEXT_BYTES;
    for (int i = base; i < end;) {
        text_block* h = (text_block*)text_ptr(m, i);
        if (h->size <= 0 || h->size > end - i) text_error("invalid arena");
        if (!h->refs) {
            /* Coalesce adjacent holes before testing a free span. */
            while (i + h->size < end) {
                text_block* next = (text_block*)text_ptr(m, i + h->size);
                if (next->refs) break;
                if (next->size <= 0 || next->size > end - i - h->size) text_error("invalid free span");
                h->size += next->size;
            }
            if (h->size >= need) {
                if (h->size - need >= (int)sizeof(*h) + 4) {
                    text_block* tail = (text_block*)text_ptr(m, i + need);
                    memset(tail, 0, sizeof(*tail));
                    tail->size = h->size - need;
                    h->size = need;
                }
                h->kind = kind;
                h->refs = 1;
                h->length = 0;
                *(char*)(h + 1) = 0;
                dvm_string_stats* s = &m->strings->stats;
                ++s->alloc;
                s->live += h->size;
                if (s->peak < s->live) s->peak = s->live;
                return i + (int)sizeof(*h);
            }
        }
        i += h->size;
    }
    text_error("arena exhausted");
    return 0;
}

void dvm_string_retain(dvm_mem* m, int addr)
{
    if (addr < m->mem_space_size) return;
    text_block* h = text_header(m, addr, TEXT_FROZEN);
    if (h->refs == INT32_MAX) text_error("reference overflow");
    ++h->refs;
}

static void text_release(dvm_mem* m, int addr, int kind)
{
    if (addr < m->mem_space_size && kind == TEXT_FROZEN) return;
    text_block* h = text_header(m, addr, kind);
    if (--h->refs == 0) {
        h->kind = 0;
        m->strings->stats.live -= h->size;
        ++m->strings->stats.released;
    }
}

void dvm_string_release(dvm_mem* m, int addr)
{
    text_release(m, addr, TEXT_FROZEN);
}

static void text_drop_slots(dvm_mem* m, int start, int size)
{
    for (int i = start; i + 4 <= start + size; i += 4) {
        if (!m->strings->slots[i / 4]) continue;
        m->strings->slots[i / 4] = 0;
        int value;
        memcpy(&value, text_ptr(m, i), sizeof(value));
        dvm_string_release(m, value);
    }
}

static void text_destroy(dvm_mem* m)
{
    struct dvm_strings* s = m->strings;
    text_drop_slots(m, 0, m->heap_offset);
    DVM_TEXT_REPORT(s->stats);
    free(s->slots);
    free(s->literals);
    free(s->temps);
    free(s);
}

/* A mark delimits full-expression temporaries in a single activation.
 * Nested calls drain only their own entries, including on early return. */
static int text_temp(dvm_mem* m, int addr)
{
    if (addr < m->mem_space_size) return addr;
    struct dvm_strings* s = m->strings;
    if (s->count == s->capacity) {
        if (s->capacity > INT32_MAX / 2) text_error("temporary overflow");
        s->capacity = s->capacity ? s->capacity * 2 : 16;
        s->temps = realloc(s->temps, sizeof(int) * s->capacity);
        if (!s->temps) text_error("temporary allocation failed");
    }
    s->temps[s->count++] = addr;
    return addr;
}

static void text_drain(dvm_mem* m, int mark)
{
    struct dvm_strings* s = m->strings;
    if (mark < 0 || mark > s->count) text_error("invalid temporary mark");
    while (s->count > mark) dvm_string_release(m, s->temps[--s->count]);
}

static void text_copy(dvm_mem* m, int addr, const char* bytes, int count)
{
    text_block* h = (text_block*)text_ptr(m, addr) - 1;
    if (count < 0 || count >= h->size - (int)sizeof(*h) - h->length)
        text_error("copy exceeds capacity");
    memcpy(text_ptr(m, addr) + h->length, bytes, count);
    h->length += count;
    text_ptr(m, addr)[h->length] = 0;
    m->strings->stats.copied += count;
}

int dvm_string_copy(dvm_mem* m, const char* bytes, size_t count)
{
    if (!bytes || count > TEXT_BYTES || dvm_utf8_count(bytes, count) < 0)
        text_error("invalid UTF-8 or embedded NUL");
    m->strings->version = 1;
    if (!count) return 0;
    int addr = text_alloc(m, (int)count, TEXT_FROZEN);
    text_copy(m, addr, bytes, (int)count);
    return addr; /* Owned by host until explicitly released or transferred. */
}

static int text_from(dvm_mem* m, const char* p, int n)
{
    return text_temp(m, dvm_string_copy(m, p, n));
}

static const char* text_advance(const char* p, const char* end, int count)
{
    if (count < 0) text_error("negative index or count");
    while (count--) if (dvm_utf8_next(&p, end) < 0) text_error("index out of range");
    return p;
}

static int text_replace(dvm_mem* m, const char* src, const char* old, const char* value)
{
    int n = (int)strlen(old), k = (int)strlen(value);
    if (!n) text_error("empty search string");
    int64_t length = strlen(src);
    const char* p = src;
    while ((p = strstr(p, old)) != NULL) {
        length += k - n;
        if (length > TEXT_BYTES) text_error("length overflow");
        p += n;
    }
    int result = text_alloc(m, (int)length, TEXT_FROZEN);
    const char* found;
    while ((found = strstr(src, old)) != NULL) {
        text_copy(m, result, src, (int)(found - src));
        text_copy(m, result, value, k);
        src = found + n;
    }
    text_copy(m, result, src, (int)strlen(src));
    return text_temp(m, result);
}

static int text_builder_grow(dvm_mem* m, int addr, int capacity)
{
    text_block* h = text_header(m, addr, TEXT_BUFFER);
    int current = h->size - (int)sizeof(*h) - 1;
    if (capacity < 0 || capacity > TEXT_BYTES) text_error("invalid reserve");
    if (current >= capacity) return addr;
    int next = current <= TEXT_BYTES / 2 && 2 * current > capacity ? 2 * current : capacity;
    int result = text_alloc(m, next, TEXT_BUFFER);
    text_copy(m, result, text_ptr(m, addr), h->length);
    text_release(m, addr, TEXT_BUFFER);
    return result;
}

static int text_float(dvm_mem* m, float f)
{
    if (isnan(f)) return text_from(m, "NaN", 3);
    if (isinf(f)) return f < 0 ? text_from(m, "-Infinity", 9) : text_from(m, "Infinity", 8);
    if (f == 0) return signbit(f) ? text_from(m, "-0", 2) : text_from(m, "0", 1);
    char buf[48];
#ifdef _WIN32
    _locale_t locale = _create_locale(LC_NUMERIC, "C");
#else
    locale_t locale = newlocale(LC_NUMERIC_MASK, "C", (locale_t)0);
#endif
    if (!locale) text_error("numeric locale unavailable");
#ifndef _WIN32
    locale_t previous = uselocale(locale);
    if (!previous) text_error("cannot switch numeric locale");
#endif
    for (int digits = 1; digits <= 9; ++digits) {
#ifdef _WIN32
        _snprintf_l(buf, sizeof(buf), "%.*g", locale, digits, (double)f);
        if (_strtof_l(buf, NULL, locale) == f) break;
#else
        snprintf(buf, sizeof(buf), "%.*g", digits, (double)f);
        if (strtof(buf, NULL) == f) break;
#endif
    }
#ifdef _WIN32
    _free_locale(locale);
#else
    uselocale(previous);
    freelocale(locale);
#endif
    return text_from(m, buf, (int)strlen(buf));
}

static int text_op(dvm_mem* m, enum dvm_text_op op, int a, int b, int c)
{
    char buf[32];
    switch (op) {
    case ds_box_keep:
        if (a) ++live_block(m, a)->string_box_owners;
        return 0;
    case ds_box_drop:
        if (!a) return 0;
        if (!live_block(m, a)->string_box_owners) text_error("unowned string capture");
        return --live_block(m, a)->string_box_owners ? 0 : a;
    case ds_mark: return m->strings->count;
    case ds_drain: text_drain(m, a); return 0;
    case ds_hold: dvm_string_retain(m, a); return text_temp(m, a);
    case ds_take: return text_temp(m, a);
    case ds_retain: dvm_string_retain(m, a); return 0;
    case ds_release: dvm_string_release(m, a); return 0;
    case ds_store: {
        if (a < 0 || (a & 3) || a > m->mem_space_size - 4) text_error("invalid owner slot");
        dvm_string_retain(m, b);
        text_drop_slots(m, a, 4);
        memcpy(text_ptr(m, a), &b, 4);
        m->strings->slots[a / 4] = b >= m->mem_space_size;
        return 0;
    }
    case ds_int:
        snprintf(buf, sizeof(buf), "%d", a);
        return text_from(m, buf, (int)strlen(buf));
    case ds_bool: return a ? text_from(m, "true", 4) : text_from(m, "false", 5);
    case ds_float: return text_float(m, m->registers[XMM0].f32);
    case ds_identity: return a;
    case ds_error: text_error(dvm_string_data(m, a)); return 0;
    case ds_builder: return text_alloc(m, 16, TEXT_BUFFER);
    case ds_dispose: text_release(m, a, TEXT_BUFFER); return 0;
    case ds_reserve: return text_builder_grow(m, a, b);
    case ds_clear: {
        text_block* h = text_header(m, a, TEXT_BUFFER);
        h->length = 0;
        *text_ptr(m, a) = 0;
        return 0;
    }
    case ds_append: {
        int n = text_bytes(m, b);
        int result = text_builder_grow(m, a, text_header(m, a, TEXT_BUFFER)->length + n);
        text_copy(m, result, dvm_string_data(m, b), n);
        return result;
    }
    case ds_snapshot: return dvm_string_copy(m, text_ptr(m, a), text_header(m, a, TEXT_BUFFER)->length);
    default: break;
    }
    const char* x = dvm_string_data(m, a);
    int n = text_bytes(m, a);
    switch (op) {
    case ds_bytes: return n;
    case ds_length: return dvm_utf8_count(x, n);
    case ds_empty: return n == 0;
    case ds_sub: {
        const char* p = text_advance(x, x + n, b);
        return text_from(m, p, (int)(text_advance(p, x + n, c) - p));
    }
    case ds_at: {
        const char* p = text_advance(x, x + n, b);
        int scalar = dvm_utf8_next(&p, x + n);
        if (scalar < 0) text_error("index out of range");
        return scalar;
    }
    case ds_trim:
        while (n && strchr(" \t\n\r\v\f", *x)) { ++x; --n; }
        while (n && strchr(" \t\n\r\v\f", x[n - 1])) --n;
        return text_from(m, x, n);
    default: break;
    }
    if (op == ds_equal && a == b) return 1;
    const char* y = dvm_string_data(m, b);
    int k = text_bytes(m, b);
    switch (op) {
    case ds_concat: {
        if (!n || !k) {
            int result = n ? a : b;
            dvm_string_retain(m, result);
            return text_temp(m, result);
        }
        int result = text_alloc(m, n + k, TEXT_FROZEN);
        text_copy(m, result, x, n);
        text_copy(m, result, y, k);
        return text_temp(m, result);
    }
    case ds_equal: return n == k && !memcmp(x, y, n);
    case ds_starts: return n >= k && !memcmp(x, y, k);
    case ds_ends: return n >= k && !memcmp(x + n - k, y, k);
    case ds_contains: return strstr(x, y) != NULL;
    case ds_index: {
        const char* p = strstr(x, y);
        return p ? dvm_utf8_count(x, p - x) : -1;
    }
    case ds_replace: return text_replace(m, x, y, dvm_string_data(m, c));
    default: text_error("unknown operation"); return 0;
    }
}

void dvm_text_execute(dvm_mem* m, enum dvm_text_op op)
{
    m->strings->version = 1;
    dvm_reg_u* regs = m->registers;
    regs[EAX].i32 = text_op(m, op, regs[EDI].i32, regs[ESI].i32, regs[EDX].i32);
}
