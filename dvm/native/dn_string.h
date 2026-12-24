#ifndef DUMLET_DN_STRING_H
#define DUMLET_DN_STRING_H
/* Included by dn_memory.h. UTF-8 strings use the same guest offsets as
 * objects. Frozen values, literals and writable builders are distinct. */
#include <locale.h>
#include <math.h>
#include <stdio.h>

static uint32_t dn_temp(dn_memory *m, uint32_t p) {
    dn_block *b = dn_string_block(m, p);
    if (!b || b->kind == DN_M_LITERAL) return p;
    if (m->temp_count == m->temp_capacity) {
        uint64_t n = m->temp_capacity ? 2u * (uint64_t)m->temp_capacity : 16;
        if (n > INT32_MAX || n > SIZE_MAX / sizeof(*m->temps))
            return dn_mem_fail(m, "string temporary overflow");
        uint32_t *temps = realloc(m->temps, (size_t)n * sizeof *temps);
        if (!temps) return dn_mem_fail(m, "temporary allocation failed");
        m->temps = temps;
        m->temp_capacity = (uint32_t)n;
    }
    m->temps[m->temp_count++] = p;
    return p;
}

static inline uint32_t dn_temp_copy(dn_memory *m, const char *bytes, size_t length) {
    return dn_temp(m, dn_copy_text(m, bytes, length));
}

static void dn_drain(dn_memory *m, uint32_t mark) {
    if (mark > m->temp_count) { dn_mem_fail(m, "invalid temporary mark"); return; }
    while (m->temp_count > mark && !m->error) dn_string_ref(m, m->temps[--m->temp_count], 0);
}

static uint32_t dn_text_store(dn_memory *m, uint32_t p, uint32_t value) {
    unsigned char *data = dn_bytes(m, p, 4, 1);
    if (!data) return 0;
    dn_block *owner = dn_lookup(m, p);
    if (!owner || p < owner->base || (p & 3)) return dn_mem_fail(m, "invalid string owner slot");
    dn_block *text = dn_string_block(m, value);
    if (m->error) return 0;
    int dynamic = text && text->kind == DN_M_STRING;
    if (dynamic && !owner->text_slots) {
        owner->text_slots = calloc(owner->size / 4, 1);
        if (!owner->text_slots) return dn_mem_fail(m, "string slot allocation failed");
    }
    /* Retain first so a self-assignment never invalidates its own input. */
    dn_string_ref(m, value, 1);
    if (m->error) return 0;
    if (owner->text_slots) {
        uint32_t i = (p - owner->base) / 4;
        if (owner->text_slots[i]) dn_string_ref(m, dn_read32(data), 0);
        owner->text_slots[i] = (unsigned char)dynamic;
    }
    dn_write32(data, value);
    return 0;
}

static dn_block *dn_new_string(dn_memory *m, uint64_t length, enum dn_kind kind) {
    if (length > INT32_MAX) {
        dn_mem_fail(m, "string length overflow");
        return NULL;
    }
    dn_block *b = dn_new_block(m, kind, (uint32_t)length + 1, 0);
    if (b) {
        b->refs = 1;
        if (kind == DN_M_STRING) b->length = (uint32_t)length;
    }
    return b;
}

static uint32_t dn_builder_op(dn_memory *m, const char *op, uint32_t p, uint32_t value) {
    dn_block *b = dn_lookup(m, p);
    if (!b || b->base != p || b->kind != DN_M_BUILDER)
        return dn_mem_fail(m, "invalid string builder");
    if (!strcmp(op, "dispose")) { dn_forget(m, b); return 0; }
    if (!strcmp(op, "clear")) {
        b->data[0] = 0;
        b->length = 0;
        return 0;
    }
    if (!strcmp(op, "snapshot")) return dn_copy_text(m, (const char *)b->data, b->length);
    int append = !strcmp(op, "append");
    const char *text = append ? dn_text(m, value) : "";
    if (m->error) return 0;
    size_t n = strlen(text);
    uint64_t required = append ? (uint64_t)b->length + n : value;
    if (required > DN_M_TEXT_LIMIT) return dn_mem_fail(m, "invalid reserve");
    if (required >= b->size) {
        uint64_t grown = 2u * (uint64_t)(b->size - 1);
        if (grown < required || grown >= DN_M_TEXT_LIMIT - m->text_bytes ||
            grown >= m->limit - m->live_bytes)
            grown = required;
        dn_block *next = dn_new_string(m, grown, DN_M_BUILDER);
        if (!next) return 0;
        memcpy(next->data, b->data, b->length);
        next->length = b->length;
        dn_forget(m, b);
        b = next;
    }
    if (append) {
        memcpy(b->data + b->length, text, n);
        b->length += (uint32_t)n;
        b->data[b->length] = 0;
    }
    return b->base;
}

static uint32_t dn_float_text(dn_memory *m, uint32_t bits) {
    float f;
    memcpy(&f, &bits, 4);
    if (isnan(f)) return dn_temp_copy(m, "NaN", 3);
    if (isinf(f)) return f < 0 ? dn_temp_copy(m, "-Infinity", 9) : dn_temp_copy(m, "Infinity", 8);
    if (!f) return signbit(f) ? dn_temp_copy(m, "-0", 2) : dn_temp_copy(m, "0", 1);
    /* Match DVM's first round-tripping precision. Do not change the host
     * locale. Parse using the same radix, then normalize it for the guest. */
    char buf[64];
    for (int digits = 1; digits <= 9; ++digits) {
        int n = snprintf(buf, sizeof buf, "%.*g", digits, (double)f);
        if (n < 0 || (size_t)n >= sizeof buf) return dn_mem_fail(m, "float formatting failed");
        if (strtof(buf, NULL) == f) break;
    }
    const char *radix = localeconv()->decimal_point;
    char *point = strstr(buf, radix);
    if (point && *radix && strcmp(radix, ".")) {
        const char *tail = point + strlen(radix);
        *point = '.';
        memmove(point + 1, tail, strlen(tail) + 1);
    }
    return dn_temp_copy(m, buf, strlen(buf));
}

static const char *dn_advance(dn_memory *m, const char *p, const char *end, uint32_t count) {
    if (count > INT32_MAX) { dn_mem_fail(m, "negative index or count"); return NULL; }
    for (uint32_t i = 0; i < count; ++i) {
        if (dvm_utf8_next(&p, end) < 0) {
            dn_mem_fail(m, "index out of range");
            return NULL;
        }
    }
    return p;
}

static uint32_t dn_replace(dn_memory *m, const char *source, const char *old, const char *value) {
    if (m->error) return 0;
    if (!*old) return dn_mem_fail(m, "empty search string");
    size_t n = strlen(old), k = strlen(value);
    int64_t length = (int64_t)strlen(source);
    const char *p = source, *match;
    while ((match = strstr(p, old)) != NULL) {
        length += (int64_t)k - (int64_t)n;
        if (length > INT32_MAX) return dn_mem_fail(m, "string length overflow");
        p = match + n;
    }
    dn_block *result = dn_new_string(m, (uint64_t)length, DN_M_STRING);
    if (!result) return 0;
    unsigned char *out = result->data;
    while ((match = strstr(source, old)) != NULL) {
        size_t prefix = (size_t)(match - source);
        memcpy(out, source, prefix);
        memcpy(out + prefix, value, k);
        out += prefix + k;
        source = match + n;
    }
    memcpy(out, source, strlen(source));
    return dn_temp(m, result->base);
}

static uint32_t dn_string_op(dn_memory *m, const char *op, uint32_t a, uint32_t b, uint32_t c) {
    if (!strcmp(op, "mark")) return m->temp_count;
    if (!strcmp(op, "drain")) { dn_drain(m, a); return 0; }
    if (!strcmp(op, "hold")) { dn_string_ref(m, a, 1); return dn_temp(m, a); }
    if (!strcmp(op, "take")) return dn_temp(m, a);
    if (!strcmp(op, "retain")) { dn_string_ref(m, a, 1); return 0; }
    if (!strcmp(op, "release")) { dn_string_ref(m, a, 0); return 0; }
    if (!strcmp(op, "store")) return dn_text_store(m, a, b);
    if (!strcmp(op, "box_keep") || !strcmp(op, "box_drop")) {
        if (!a) return 0;
        dn_block *box = dn_owner(m, a);
        if (!box) return 0;
        if (!strcmp(op, "box_keep")) {
            if (box->boxes == UINT32_MAX) return dn_mem_fail(m, "string capture count overflow");
            ++box->boxes;
        } else {
            if (!box->boxes) return dn_mem_fail(m, "unowned string capture");
            if (!--box->boxes) return dn_release(m, a);
        }
        return 0;
    }
    if (!strcmp(op, "identity")) return a;
    if (!strcmp(op, "error")) return dn_mem_fail(m, dn_text(m, a));
    if (!strcmp(op, "int")) {
        char buf[32];
        int n = snprintf(buf, sizeof buf, "%ld", (long)(int32_t)a);
        if (n < 0 || (size_t)n >= sizeof buf) return dn_mem_fail(m, "integer formatting failed");
        return dn_temp_copy(m, buf, (size_t)n);
    }
    if (!strcmp(op, "bool")) return a ? dn_temp_copy(m, "true", 4) : dn_temp_copy(m, "false", 5);
    if (!strcmp(op, "float")) return dn_float_text(m, a);
    if (!strcmp(op, "builder")) {
        dn_block *block = dn_new_string(m, 16, DN_M_BUILDER);
        return block ? block->base : 0;
    }
    if (!strcmp(op, "append") || !strcmp(op, "reserve") || !strcmp(op, "dispose") ||
        !strcmp(op, "clear") || !strcmp(op, "snapshot")) return dn_builder_op(m, op, a, b);

    const char *x = dn_text(m, a);
    if (m->error) return 0;
    size_t n = strlen(x);
    if (!strcmp(op, "bytes")) return (uint32_t)n;
    if (!strcmp(op, "length")) return (uint32_t)dvm_utf8_count(x, n);
    if (!strcmp(op, "empty")) return !n;
    if (!strcmp(op, "sub") || !strcmp(op, "at")) {
        const char *start = dn_advance(m, x, x + n, b);
        if (!start) return 0;
        if (!strcmp(op, "at")) {
            int scalar = dvm_utf8_next(&start, x + n);
            return scalar < 0 ? dn_mem_fail(m, "index out of range") : (uint32_t)scalar;
        }
        const char *end = dn_advance(m, start, x + n, c);
        return end ? dn_temp_copy(m, start, (size_t)(end - start)) : 0;
    }
    if (!strcmp(op, "trim")) {
        while (n && strchr(" \t\n\r\v\f", *x)) { ++x; --n; }
        while (n && strchr(" \t\n\r\v\f", x[n - 1])) --n;
        return dn_temp_copy(m, x, n);
    }
    const char *y = dn_text(m, b);
    if (m->error) return 0;
    size_t k = strlen(y);
    if (!strcmp(op, "concat")) {
        if (!n || !k) {
            uint32_t result = n ? a : b;
            dn_string_ref(m, result, 1);
            return dn_temp(m, result);
        }
        dn_block *result = dn_new_string(m, (uint64_t)n + k, DN_M_STRING);
        if (!result) return 0;
        memcpy(result->data, x, n);
        memcpy(result->data + n, y, k);
        return dn_temp(m, result->base);
    }
    if (!strcmp(op, "equal")) return n == k && !memcmp(x, y, n);
    if (!strcmp(op, "starts")) return n >= k && !memcmp(x, y, k);
    if (!strcmp(op, "ends")) return n >= k && !memcmp(x + n - k, y, k);
    if (!strcmp(op, "contains")) return strstr(x, y) != NULL;
    if (!strcmp(op, "index")) {
        const char *p = strstr(x, y);
        return p ? (uint32_t)dvm_utf8_count(x, (size_t)(p - x)) : UINT32_MAX;
    }
    if (!strcmp(op, "replace")) return dn_replace(m, x, y, dn_text(m, c));
    return dn_mem_fail(m, "unknown string operation");
}
#endif
