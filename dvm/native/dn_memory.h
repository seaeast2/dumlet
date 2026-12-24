#ifndef DUMLET_DN_MEMORY_H
#define DUMLET_DN_MEMORY_H

/* Private to generated C11. Guest addresses are monotonically assigned byte
 * offsets. Only host storage is reused, never an offset held by guest code. */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "../dvm_task.h"
#include "../include/dvm_utf8.h"

enum dn_kind { DN_M_SEGMENT, DN_M_LITERAL, DN_M_HEAP, DN_M_STRING, DN_M_BUILDER };
enum dn_phase { DN_M_LIVE, DN_M_DELIVERED, DN_M_DELETING };
/* Match the separate text arena bound in dvm_string.inc. */
enum { DN_M_TEXT_LIMIT = 1024 * 1024 };
typedef struct dn_block dn_block;
typedef struct { dn_block *head, *tail; } dn_queue;
typedef struct { uint32_t length, stride; } dn_dimension;

struct dn_block {
    uint32_t start, span, base, size;
    enum dn_kind kind;
    int readonly;
    dn_dimension *shape;
    uint32_t rank, tables, pins, slots, boxes;
    enum dn_phase phase;
    dn_queue *queue;
    dn_block *prev, *next;
    uint32_t length, refs;
    unsigned char *text_slots;
    unsigned char data[];
};

typedef struct dn_memory {
    const char *error;
    uint32_t limit, next, live_blocks, live_bytes, peak_bytes;
    uint32_t allocations, frees, text_bytes;
    int arc;
    /* Sorted, live blocks only. The payload and queue nodes stay at stable
     * host addresses when the index grows or another allocation is freed. */
    dn_block **blocks, *last;
    size_t count, capacity;
    dn_queue temporary, pending;
    uint32_t *temps, temp_count, temp_capacity;
} dn_memory;

static inline uint32_t dn_mem_fail(dn_memory *m, const char *reason) {
    if (!m->error) m->error = reason;
    return 0;
}

static inline int dn_mem_init(dn_memory *m, uint32_t limit_bytes, int arc) {
    memset(m, 0, sizeof *m);
    m->limit = limit_bytes;
    m->arc = arc;
    m->next = 4;
    return 1;
}

static inline void dn_block_destroy(dn_block *b) {
    free(b->shape);
    free(b->text_slots);
    free(b);
}

static inline void dn_mem_destroy(dn_memory *m) {
    /* Includes manually leaked objects, cycles, temporaries and suspended
     * owners. No calls back into a failed or partially initialized program. */
    for (size_t i = 0; i < m->count; ++i) dn_block_destroy(m->blocks[i]);
    free(m->blocks);
    free(m->temps);
    memset(m, 0, sizeof *m);
}

static inline uint32_t dn_charge(uint32_t size) {
    return size ? size : 1;
}

static dn_block *dn_new_block(dn_memory *m, enum dn_kind kind, uint32_t size, uint32_t prefix) {
    if (m->error) return NULL;
    uint32_t charge = dn_charge(size);
    int dynamic = kind != DN_M_SEGMENT;
    int text = kind == DN_M_STRING || kind == DN_M_BUILDER;
    if (text && charge > DN_M_TEXT_LIMIT - m->text_bytes) {
        dn_mem_fail(m, "string arena exhausted");
        return NULL;
    }
    if (dynamic && charge > m->limit - m->live_bytes) {
        dn_mem_fail(m, "heap limit exceeded");
        return NULL;
    }
    uint64_t span = (uint64_t)prefix + charge;
    uint64_t next = ((uint64_t)m->next + span + 3) & ~UINT64_C(3);
    if (next > UINT32_MAX || span > SIZE_MAX - sizeof(dn_block)) {
        dn_mem_fail(m, "virtual address space exhausted");
        return NULL;
    }
    if (m->count == m->capacity) {
        if (m->capacity > SIZE_MAX / sizeof(*m->blocks) / 2) {
            dn_mem_fail(m, "allocation index overflow");
            return NULL;
        }
        size_t n = m->capacity ? 2 * m->capacity : 16;
        dn_block **blocks = realloc(m->blocks, n * sizeof(*blocks));
        if (!blocks) {
            dn_mem_fail(m, "allocation index exhausted");
            return NULL;
        }
        m->blocks = blocks;
        m->capacity = n;
    }
    dn_block *b = calloc(1, sizeof *b + (size_t)span);
    if (!b) {
        dn_mem_fail(m, "allocation failed");
        return NULL;
    }
    b->kind = kind;
    b->start = m->next;
    b->base = b->start + prefix;
    b->span = (uint32_t)span;
    b->size = size;
    m->next = (uint32_t)next;
    m->blocks[m->count++] = m->last = b;
    if (text) m->text_bytes += charge;
    if (dynamic) {
        ++m->allocations;
        ++m->live_blocks;
        m->live_bytes += charge;
        if (m->live_bytes > m->peak_bytes) m->peak_bytes = m->live_bytes;
    }
    return b;
}

/* Index of the first block whose end lies above p. */
static inline size_t dn_block_index(const dn_memory *m, uint32_t p) {
    size_t lo = 0, hi = m->count;
    while (lo < hi) {
        size_t mid = lo + (hi - lo) / 2;
        const dn_block *b = m->blocks[mid];
        if (b->start + b->span <= p) lo = mid + 1;
        else hi = mid;
    }
    return lo;
}

static inline dn_block *dn_find(dn_memory *m, uint32_t p) {
    dn_block *b = m->last;
    if (b && p - b->start < b->span) return b;
    size_t i = dn_block_index(m, p);
    if (i < m->count && m->blocks[i]->start <= p) return m->last = m->blocks[i];
    return NULL;
}

static inline dn_block *dn_lookup(dn_memory *m, uint32_t p) {
    dn_block *b = dn_find(m, p);
    if (!b) dn_mem_fail(m, !p ? "null address" :
                        p < m->next ? "use after free" : "invalid address");
    return b;
}

static void dn_forget(dn_memory *m, dn_block *b) {
    size_t i = dn_block_index(m, b->start);
    if (b->kind == DN_M_STRING || b->kind == DN_M_BUILDER)
        m->text_bytes -= dn_charge(b->size);
    if (b->kind != DN_M_SEGMENT && b->kind != DN_M_LITERAL) {
        ++m->frees;
        --m->live_blocks;
        m->live_bytes -= dn_charge(b->size);
    }
    --m->count;
    memmove(m->blocks + i, m->blocks + i + 1, (m->count - i) * sizeof *m->blocks);
    m->last = m->count ? m->blocks[m->count - 1] : NULL;
    dn_block_destroy(b);
}

static inline uint32_t dn_segment(dn_memory *m, uint32_t size, int readonly) {
    dn_block *b = dn_new_block(m, DN_M_SEGMENT, size, 0);
    if (!b) return 0;
    b->readonly = readonly;
    return b->base;
}

/* write=2 is reserved for the generated static initializer. Each access
 * fits one interval. Heap header access is limited to aligned vtable words. */
static inline unsigned char *dn_bytes(dn_memory *m, uint32_t p, uint32_t size, int write) {
    dn_block *b = dn_lookup(m, p);
    if (!b || m->error) return NULL;
    if (b->kind == DN_M_BUILDER || b->kind == DN_M_STRING ||
        (write && b->readonly && !(write == 2 && b->kind == DN_M_SEGMENT))) {
        dn_mem_fail(m, "read-only or invalid memory access");
        return NULL;
    }
    if (p < b->base) {
        if (!b->tables || size != 4 || (p & 3) || b->base - p < 12) {
            dn_mem_fail(m, "invalid object header access");
            return NULL;
        }
    } else if (size > b->size - (p - b->base)) {
        dn_mem_fail(m, "memory access out of bounds");
        return NULL;
    }
    return b->data + (p - b->start);
}

static inline uint32_t dn_read32(const unsigned char *p) {
    uint32_t value;
    memcpy(&value, p, sizeof value);
    return value;
}

static inline void dn_write32(unsigned char *p, uint32_t value) {
    memcpy(p, &value, sizeof value);
}

static inline uint32_t dn_load(dn_memory *m, uint32_t p) {
    unsigned char *data = dn_bytes(m, p, 4, 0);
    return data ? dn_read32(data) : 0;
}

static inline uint32_t dn_store(dn_memory *m, uint32_t p, uint32_t value) {
    unsigned char *data = dn_bytes(m, p, 4, 1);
    if (data) dn_write32(data, value);
    return 0;
}

static inline int dn_is_view(const dn_block *b, uint32_t p) {
    return p == b->base || (p < b->base && !(p & 3) && (b->base - p) / 4 < b->tables);
}

static inline uint32_t dn_ptr(dn_memory *m, uint32_t p, int32_t delta) {
    if (!p && !delta) return 0; /* null interface adjustment */
    dn_block *b = dn_lookup(m, p);
    if (!b) return 0;
    int64_t target = (int64_t)p + delta;
    if (target >= b->base && target < (int64_t)b->base + dn_charge(b->size))
        return (uint32_t)target;
    /* Interface views live in the header. The vtable of each view is
     * exactly 12 bytes before that receiver, even for adjusted views. */
    if (b->tables && dn_is_view(b, p) && target >= b->start && target < b->base &&
        !(target & 3) && (dn_is_view(b, (uint32_t)target) || b->base - target >= 12))
        return (uint32_t)target;
    return dn_mem_fail(m, "pointer out of bounds");
}

static inline uint32_t dn_array_size(dn_memory *m, int32_t count, int32_t stride) {
    if (count < 0 || stride < 0) return dn_mem_fail(m, "negative array length");
    int64_t bytes = (int64_t)count * stride;
    if (bytes > INT32_MAX) return dn_mem_fail(m, "array size overflow");
    return (uint32_t)bytes;
}

static inline uint32_t dn_array_shape(dn_memory *m, uint32_t base, uint32_t rank,
                                      const uint32_t *lengths) {
    dn_block *b = dn_lookup(m, base);
    if (!b) return 0;
    if (b->kind != DN_M_HEAP || b->tables || b->base != base || b->shape || !rank ||
        !lengths || (uint64_t)rank * sizeof(*b->shape) > SIZE_MAX)
        return dn_mem_fail(m, "invalid array shape");
    b->shape = calloc(rank, sizeof *b->shape);
    if (!b->shape) return dn_mem_fail(m, "array shape allocation failed");
    uint32_t stride = 4;
    for (uint32_t i = rank; i-- > 0;) {
        b->shape[i].length = lengths[i];
        b->shape[i].stride = stride;
        if (lengths[i] > INT32_MAX) return dn_mem_fail(m, "negative array length");
        stride = dn_array_size(m, (int32_t)lengths[i], (int32_t)stride);
        if (m->error) return 0;
    }
    if (stride != b->size) return dn_mem_fail(m, "array shape size mismatch");
    b->rank = rank;
    return 0;
}

static inline uint32_t dn_array_index(dn_memory *m, uint32_t base, int32_t index,
                                      int32_t stride, uint32_t dimension) {
    dn_block *b = dn_lookup(m, base);
    if (!b) return 0;
    if (b->kind != DN_M_HEAP || b->tables || base < b->base || (base & 3))
        return dn_mem_fail(m, "invalid array address");
    if (!b->shape) {
        if (dimension || stride != 4 || base != b->base || (uint32_t)index >= b->size / 4)
            return dn_mem_fail(m, "array index out of bounds");
        return (uint32_t)index * 4;
    }
    if (dimension >= b->rank || b->shape[dimension].stride != (uint32_t)stride)
        return dn_mem_fail(m, "array dimension mismatch");
    uint32_t length = b->shape[dimension].length;
    uint32_t row = length * (uint32_t)stride;
    if ((uint32_t)index >= length || (row && (base - b->base) % row) ||
        row > b->size - (base - b->base))
        return dn_mem_fail(m, "array index out of bounds");
    return (uint32_t)index * (uint32_t)stride;
}

static inline uint32_t dn_span_size(dn_memory *m, uint32_t p) {
    dn_block *b = dn_lookup(m, p);
    if (!b) return 0;
    if (b->base != p || b->kind != DN_M_HEAP || b->tables)
        return dn_mem_fail(m, "expected an array base");
    return b->size;
}

static void dn_enqueue(dn_queue *q, dn_block *b) {
    b->queue = q;
    b->prev = q->tail;
    if (q->tail) q->tail->next = b;
    else q->head = b;
    q->tail = b;
}

static void dn_unlink(dn_block *b) {
    dn_queue *q = b->queue;
    if (!q) return;
    if (b->prev) b->prev->next = b->next;
    else q->head = b->next;
    if (b->next) b->next->prev = b->prev;
    else q->tail = b->prev;
    b->queue = NULL;
    b->prev = b->next = NULL;
}

static inline uint32_t dn_alloc(dn_memory *m, int32_t bytes, int32_t tables) {
    if (bytes < 0 || tables < 0 || tables > UINT16_MAX)
        return dn_mem_fail(m, "invalid heap allocation");
    uint32_t header = ((uint32_t)tables + 2) * 4;
    dn_block *b = dn_new_block(m, DN_M_HEAP, (uint32_t)bytes, header);
    if (!b) return 0;
    b->tables = (uint32_t)tables;
    dn_write32(b->data + header - 4, b->tables);
    if (m->arc) dn_enqueue(&m->temporary, b);
    return b->base;
}

static dn_block *dn_owner(dn_memory *m, uint32_t p) {
    dn_block *b = dn_lookup(m, p);
    if (!b) return NULL;
    if (b->kind != DN_M_HEAP || !dn_is_view(b, p)) {
        dn_mem_fail(m, "invalid object reference");
        return NULL;
    }
    return b;
}

static inline uint32_t dn_type(dn_memory *m, uint32_t p) {
    dn_block *b = dn_owner(m, p);
    return b ? dn_read32(b->data + (b->base - b->start) - 8) : 0;
}

static inline uint32_t dn_set_type(dn_memory *m, uint32_t p, uint32_t type) {
    dn_block *b = dn_owner(m, p);
    if (b) dn_write32(b->data + (b->base - b->start) - 8, type);
    return p;
}

static void dn_change_refs(dn_memory *m, dn_block *b, int delta) {
    if (!b) return;
    if (delta > 0) {
        if (b->refs == UINT16_MAX) { dn_mem_fail(m, "ARC refcount overflow"); return; }
        dn_unlink(b);
        ++b->refs;
    } else {
        if (delta && !b->refs) { dn_mem_fail(m, "ARC refcount underflow"); return; }
        b->refs = delta ? b->refs - 1 : 0;
        if (!b->refs && b->phase == DN_M_LIVE && !b->queue) dn_enqueue(&m->pending, b);
    }
    dn_write32(b->data + (b->base - b->start) - 4, (b->refs << 16) | b->tables);
}

static void dn_change_pin(dn_memory *m, dn_block *b, int retain) {
    if (!b) return;
    if (retain) {
        if (b->pins == UINT32_MAX) dn_mem_fail(m, "ARC pin overflow");
        else ++b->pins;
    } else if (!b->pins) dn_mem_fail(m, "ARC unbalanced unpin");
    else --b->pins;
}

/* A delivered block belongs to the active collector. Its transient owner
 * in clearmem() must not schedule the destructor a second time. */
static uint32_t dn_begin_delete(dn_memory *m, dn_block *b) {
    if (!b || b->phase == DN_M_DELETING) return 0;
    if (b->phase == DN_M_LIVE) {
        if (b->refs) dn_change_refs(m, b, -1);
        if (b->refs || b->pins) return 0;
        dn_unlink(b);
    }
    b->phase = DN_M_DELETING;
    return 1;
}

static void dn_register_dead(dn_memory *m) {
    for (dn_block *b = m->temporary.head, *next; b; b = next) {
        next = b->next;
        if (b->pins) continue;
        dn_unlink(b);
        dn_enqueue(&m->pending, b);
    }
}

static uint32_t dn_dead(dn_memory *m) {
    for (dn_block *b = m->pending.head, *next; b; b = next) {
        next = b->next;
        if (b->pins) continue;
        dn_unlink(b);
        if (b->refs) continue;
        b->phase = DN_M_DELIVERED;
        return b->base;
    }
    return 0;
}

static inline void dn_literal(dn_memory *m, uint32_t p, uint32_t length) {
    dn_block *b = dn_lookup(m, p);
    if (!b) return;
    if (b->base != p || b->kind != DN_M_SEGMENT || length >= b->size ||
        length > INT32_MAX || b->data[length] || dvm_utf8_count((const char *)b->data, length) < 0) {
        dn_mem_fail(m, "invalid UTF-8 literal");
        return;
    }
    b->kind = DN_M_LITERAL;
    b->readonly = 1;
    b->length = length;
}

static dn_block *dn_string_block(dn_memory *m, uint32_t p) {
    if (!p) return NULL; /* The empty string. */
    dn_block *b = dn_lookup(m, p);
    if (!b) return NULL;
    if (b->base != p || (b->kind != DN_M_STRING && b->kind != DN_M_LITERAL)) {
        dn_mem_fail(m, "invalid string address");
        return NULL;
    }
    return b;
}

static inline const char *dn_text(dn_memory *m, uint32_t p) {
    dn_block *b = dn_string_block(m, p);
    return b ? (const char *)b->data : "";
}

static inline uint32_t dn_copy_text(dn_memory *m, const char *bytes, size_t size) {
    if (!size) return 0;
    if (size >= DN_M_TEXT_LIMIT) return dn_mem_fail(m, "string arena exhausted");
    if (!bytes || dvm_utf8_count(bytes, size) < 0)
        return dn_mem_fail(m, "invalid UTF-8 or embedded NUL");
    dn_block *b = dn_new_block(m, DN_M_STRING, (uint32_t)size + 1, 0);
    if (!b) return 0;
    memcpy(b->data, bytes, size);
    b->length = (uint32_t)size;
    b->refs = 1;
    return b->base;
}

static void dn_string_ref(dn_memory *m, uint32_t p, int retain) {
    dn_block *b = dn_string_block(m, p);
    if (!b || b->kind == DN_M_LITERAL) return;
    if (retain) {
        if (b->refs == INT32_MAX) dn_mem_fail(m, "string reference overflow");
        else ++b->refs;
    } else if (!--b->refs) dn_forget(m, b);
}

static void dn_drop_text_slots(dn_memory *m, dn_block *b) {
    if (!b->text_slots) return;
    for (uint32_t i = 0; i < b->size / 4 && !m->error; ++i) {
        if (b->text_slots[i])
            dn_string_ref(m, dn_read32(b->data + (b->base - b->start) + i * 4), 0);
    }
}

static inline uint32_t dn_drop_segment(dn_memory *m, uint32_t p) {
    if (!p) return 0;
    dn_block *b = dn_lookup(m, p);
    if (!b || b->kind != DN_M_SEGMENT || b->base != p)
        return dn_mem_fail(m, "invalid frame segment");
    dn_drop_text_slots(m, b);
    dn_forget(m, b);
    return 0;
}

static uint32_t dn_release(dn_memory *m, uint32_t p) {
    if (!p || m->error) return 0;
    dn_block *b = dn_find(m, p);
    if (!b) return dn_mem_fail(m, p < m->next ? "double free" : "invalid free");
    if (b->kind != DN_M_HEAP || b->base != p)
        return dn_mem_fail(m, "invalid free of non-base address");
    if (b->pins) return dn_mem_fail(m, "ARC protected free");
    dn_unlink(b);
    b->phase = DN_M_DELETING;
    dn_drop_text_slots(m, b);
    for (uint32_t i = 0; i < b->slots && !m->error; ++i) {
        uint32_t ref = dn_read32(b->data + (b->base - b->start) + 4 * i);
        if (ref) dn_change_refs(m, dn_owner(m, ref), -1);
    }
    dn_forget(m, b);
    return 0;
}

static inline void dn_resource(void *owner, int kind, uint32_t p, int retain) {
    dn_memory *m = owner;
    if (!p || m->error) return;
    switch (kind) {
    case DA_LOCAL_STRING: dn_string_ref(m, p, 0); break;
    case DA_LOCAL_OBJECT: dn_change_refs(m, dn_owner(m, p), -1); break;
    case DA_STRING: dn_string_ref(m, p, retain); break;
    case DA_OBJECT: dn_change_pin(m, dn_owner(m, p), retain); break;
    default: dn_mem_fail(m, "unknown task resource"); break;
    }
}

#include "dn_string.h"

static inline uint32_t dn_builtin(dn_memory *m, const char *name, uint32_t a, uint32_t b,
                                  uint32_t c, uint32_t d) {
    (void)d;
    if (m->error) return 0;
    if (!strncmp(name, "ds_", 3)) return dn_string_op(m, name + 3, a, b, c);
    if (!strcmp(name, "vmalloc")) return dn_alloc(m, (int32_t)a, (int32_t)b);
    if (!strcmp(name, "vmfree")) return dn_release(m, a);
    if (!strcmp(name, "dr_alloc")) {
        uint32_t p = dn_alloc(m, (int32_t)a, (int32_t)b);
        return p ? dn_set_type(m, p, c) : 0;
    }
    if (!strcmp(name, "reg_deadmem")) { dn_register_dead(m); return 0; }
    if (!strcmp(name, "deadmem")) return dn_dead(m);
    dn_block *object = a ? dn_owner(m, a) : NULL;
    if (!strcmp(name, "vtnum")) return object ? object->tables : UINT32_MAX;
    if (!strcmp(name, "refcnt")) return object ? object->refs : UINT32_MAX;
    if (!strcmp(name, "arc_delete")) return dn_begin_delete(m, object);
    if (!strcmp(name, "arc_pin")) dn_change_pin(m, object, 1);
    else if (!strcmp(name, "arc_unpin")) dn_change_pin(m, object, 0);
    else if (!strcmp(name, "incref")) dn_change_refs(m, object, 1);
    else if (!strcmp(name, "decref")) dn_change_refs(m, object, -1);
    else if (!strcmp(name, "setref")) dn_change_refs(m, object, 0);
    else if (!strcmp(name, "arc_array")) {
        if (!object || object->tables || object->size % 4 || object->size / 4 != b)
            return dn_mem_fail(m, "ARC invalid reference array");
        object->slots = b;
    } else return dn_mem_fail(m, "unknown memory operation");
    return 0;
}
#endif
