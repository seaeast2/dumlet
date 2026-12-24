#include "dvm_task.h"
#include <stdlib.h>
#include <string.h>
#ifdef DVM_EMBEDDED
#include "guard.h"
#endif

enum state { FREE, BUILDING, READY, RUNNING, WAITING, FRAME, TIMER, EVENT, POSTED, DONE };
typedef uint32_t word;
typedef struct { word bits, owned; } field;
typedef struct {
    word handle, state, refs, kind, pc, result, resource, cancelled;
    word next, first, last, target, count;
    uint64_t deadline, serial;
    field *fields;
} task;
struct da_pool {
    da_limits max;
    da_stats used;
    task *slots;
    task **due;
    field *arena;
    word stride;
    word capacity, free, head, tail, current, active, posted;
    uint64_t frame, ms, serial, instance;
    int started, in_tick;
    const char *error;
    da_resource resource;
    void *owner;
    da_trace trace;
    void *user;
};

static word fail(da_pool *p, const char *message) {
    if (!p->error) p->error = message;
    return 0;
}
const char *da_error(const da_pool *p) { return p ? p->error : "missing scheduler"; }
da_stats da_inspect(const da_pool *p) { return p->used; }
word da_current(const da_pool *p) { return p->current; }
void da_set_resource(da_pool *p, da_resource f, void *owner) { p->resource = f; p->owner = owner; }
void da_set_trace(da_pool *p, da_trace fn, void *user) { p->trace = fn; p->user = user; }
static void trace(da_pool *p, const char *action, task *t) {
    if (p->trace) p->trace(p->user, p->frame, p->ms, action, t->handle, t->kind, t->pc);
}
da_pool *da_new(uint64_t instance, const da_limits *limits) {
    da_limits defaults = {65535, 16u << 20, 65535, 4096};
    da_pool *p;
    if (!limits) limits = &defaults;
    if (!instance || !limits->tasks || limits->tasks > 65535) return NULL;
    p = calloc(1, sizeof *p);
    if (p) { p->instance = instance; p->max = *limits; }
    return p;
}
static int grow(da_pool *p, word n) {
    word index;
    if (n > p->max.tasks) n = p->max.tasks;
    if (n == p->capacity) return fail(p,"task slot limit");
    task **due = realloc(p->due,sizeof(task*) * n);
    if (!due) return fail(p,"scheduler workspace allocation");
    p->due = due;
    task *slots = realloc(p->slots,sizeof(task) * n);
    if (!slots) return fail(p,"task allocation");
    p->slots = slots;
    memset(slots+p->capacity,0,(n-p->capacity)*sizeof(task));
    for (index = n; index > p->capacity; --index) {
        slots[index-1].next = p->free;
        p->free = index;
    }
    p->capacity = n;
    p->used.reserved_bytes = (word)(sizeof(*p) + n*(sizeof(task)+sizeof(task*)));
    return 1;
}
int da_reserve(da_pool *p, word stride) {
    if (!p || p->capacity || !stride || p->in_tick ||
        stride > p->max.bytes / sizeof(field) / p->max.tasks) return 0;
    if (!grow(p,p->max.tasks)) return 0;
    word count = stride * p->max.tasks;
    if (count > (UINT32_MAX - p->used.reserved_bytes) / sizeof(field)) return fail(p,"arena overflow");
    p->arena = calloc(count,sizeof(field));
    if (!p->arena) return fail(p,"arena allocation");
    p->stride = stride;
    p->used.reserved_bytes += count*sizeof(field);
    return 1;
}
void da_free(da_pool *p) {
    word i;
    if (!p) return;
    if (!p->arena) for (i = 0; i < p->capacity; ++i) free(p->slots[i].fields);
    free(p->arena);
    free(p->due);
    free(p->slots);
    free(p);
}

static task *lookup(da_pool *p, word h) {
    word i = (h & 65535u) - 1u;
    if (i < p->capacity && p->slots[i].handle == h && p->slots[i].state != FREE)
        return p->slots + i;
    fail(p, "invalid or stale task handle");
    return NULL;
}
static task *allocate(da_pool *p, word state, word kind, word count) {
    word index, h;
    task *t;
    if (count > (p->max.bytes - p->used.bytes) / sizeof(field)) {
        fail(p, "task frame byte limit");
        return NULL;
    }
    if (!p->free && !grow(p,p->capacity ? p->capacity*2 : 16)) return NULL;
    index = p->free;
    t = p->slots + index - 1;
    p->free = t->next;
    h = ((t->handle & 0xffff0000u) + 65536u) | index;
    memset(t, 0, sizeof *t);
    if (count) {
        if (p->arena) {
            if (count > p->stride) { fail(p,"fixed frame limit"); return NULL; }
            t->fields = p->arena + (index-1)*p->stride;
            memset(t->fields,0,count*sizeof(field));
        } else t->fields = calloc(count, sizeof(field));
        if (!t->fields) { fail(p, "frame allocation"); return NULL; }
    }
    t->count = count;
    t->handle = h;
    t->kind = kind;
    t->state = state;
    t->refs = 2; /* execution + returned handle */
    t->serial = ++p->serial;
    ++p->active;
    ++p->used.created;
    ++p->used.tasks;
    if (kind) ++p->used.frames;
    else ++p->used.pending;
    p->used.bytes += count * sizeof(field);
    if (p->used.bytes > p->used.peak_bytes) p->used.peak_bytes = p->used.bytes;
    if (p->used.tasks > p->used.peak_tasks) p->used.peak_tasks = p->used.tasks;
    trace(p, "create", t);
    return t;
}
static word retain(da_pool *p, word h) {
    task *t = lookup(p, h);
    if (!t || t->refs == UINT32_MAX) return fail(p, "task reference overflow");
    ++t->refs;
    return h;
}
static word release(da_pool *p, word h) {
    task *t = lookup(p, h);
    if (!t || !t->refs || (t->refs == 1 && t->state != DONE)) return fail(p, "invalid release");
    if (!--t->refs) {
        if (t->resource && t->result && p->resource) p->resource(p->owner, t->resource, t->result, 0);
        t->state = FREE;
        --p->used.tasks;
        if ((h >> 16) < 65535u) {
            t->next = p->free;
            p->free = h & 65535u;
        }
    }
    return 1;
}
static void enqueue(da_pool *p, task *t) {
    if (++p->used.ready > p->used.peak_ready) p->used.peak_ready = p->used.ready;
    t->state = READY;
    t->next = 0;
    if (p->tail) lookup(p, p->tail)->next = t->handle;
    else p->head = t->handle;
    p->tail = t->handle;
}
static void drop(da_pool *p, field *f) {
    if (f->owned == DA_BIND) release(p,f->bits);
    else if ((f->owned == DA_STRING || f->owned == DA_OBJECT) && p->resource) p->resource(p->owner, f->owned, f->bits, 0);
}
static void finish(da_pool *p, task *t, word value) {
    word i;
    t->result = value;
    t->state = DONE;
    --p->active;
    ++p->used.completed;
    if (t->kind) --p->used.frames;
    else --p->used.pending;
    trace(p, "finish", t);
    for (i = 0; i < t->count; ++i) {
        field *f = &t->fields[i];
        if (t->cancelled && p->resource && (f->owned == DA_LOCAL_STRING || f->owned == DA_LOCAL_OBJECT))
            p->resource(p->owner, f->owned, f->bits, 0);
        drop(p, f);
    }
    p->used.bytes -= t->count * sizeof(field);
    if (!p->arena) free(t->fields);
    t->fields = NULL;
    t->count = 0;
    while (t->first) {
        task *waiter = lookup(p, t->first);
        t->first = waiter->next;
        --p->used.waiters;
        enqueue(p, waiter);
    }
    release(p, t->handle);
}

/* Snapshot scheduler inputs before executing user code. For equal deadlines
 * registration order is stable even when the slot free list has been reused. */
static int deadline_order(const void *left, const void *right) {
    const task *a = *(task *const *)left, *b = *(task *const *)right;
    if (a->state != b->state) return a->state < b->state ? -1 : 1;
    if (a->deadline != b->deadline) return a->deadline < b->deadline ? -1 : 1;
    return (a->serial > b->serial) - (a->serial < b->serial);
}
int da_begin(da_pool *p, uint64_t frame, uint64_t ms) {
    word i, count = 0;
    if (!p || p->error || p->in_tick || frame < p->frame || ms < p->ms) return 0;
    p->frame = frame;
    p->ms = ms;
    p->in_tick = 1;
    for (i=0; i<p->capacity; ++i) {
        task *t = p->slots+i;
        if ((t->state == FRAME && frame > t->deadline) || (t->state == TIMER && ms >= t->deadline) ||
            t->state == POSTED) p->due[count++] = t;
    }
    if (count > 1) qsort(p->due,count,sizeof(task*),deadline_order);
    for (i=0; i<count; ++i) {
        task *t = p->due[i];
        if (t->state == POSTED) --p->posted;
        finish(p,t,t->result);
    }
    return 1;
}
int da_has_events(const da_pool *p) {
    if (p) for (word i=0; i<p->capacity; ++i)
        if (p->slots[i].state == EVENT) return 1;
    return 0;
}
int da_end(da_pool *p) {
    if (!p || p->error) return -1;
    p->in_tick = 0;
    if (p->current || p->head || (p->active && !p->used.pending)) {
        fail(p, "scheduler stalled");
        return -1;
    }
    return !p->active;
}
int da_request(const da_pool *p, word key, da_token *token) {
    word i;
    if (!p || !token || p->error || p->in_tick) return 0;
    token->instance = p->instance;
    token->request = 0;
    for (i = 0; i < p->capacity; ++i) {
        const task *t = p->slots + i;
        if (t->state == EVENT && t->result == key && (!token->request || t->serial < token->request))
            token->request = t->serial;
    }
    return token->request != 0;
}
int da_post(da_pool *p, da_token token, int success, word value) {
    word i;
    if (!p || p->in_tick || p->error || p->instance != token.instance) return 0;
    for (i = 0; i < p->capacity; ++i) {
        task *t = p->slots + i;
        if (t->state != EVENT || t->serial != token.request) continue;
        if (!success) { fail(p, "external operation failed"); return -1; }
        if (p->posted >= p->max.events) { fail(p, "event queue limit"); return -1; }
        ++p->posted;
        t->result = value;
        t->state = POSTED;
        return 1;
    }
    return 0;
}

static void unlink_task(da_pool *p, task *t, word *head, word *tail) {
    word before = 0, current = *head;
    while (current && current != t->handle) {
        before = current;
        current = lookup(p,current)->next;
    }
    if (!current) { fail(p,"missing queue node"); return; }
    if (before) lookup(p,before)->next = t->next;
    else *head = t->next;
    if (*tail == current) *tail = before;
    t->next = 0;
}

/* Calls only run between other tasks' resume invocations. Queued children
 * are independent. The first terminal transition wins. */
static word cancel(da_pool *p, task *t) {
    if (t->state == DONE || t->state == RUNNING || t->state == BUILDING) return 0;
    if (t->state == READY) { unlink_task(p,t,&p->head,&p->tail); --p->used.ready; }
    if (t->state == POSTED) --p->posted;
    task *target = t->target ? lookup(p,t->target) : NULL;
    if (t->state == WAITING && target) {
        unlink_task(p,t,&target->first,&target->last);
        --p->used.waiters;
    }
    if (target) {
        release(p,t->target);
        t->target = 0;
    }
    t->cancelled = 1;
    finish(p,t,0);
    /* Disarm an unshared timer or event after the frame dropped its handles. */
    if (target && target->refs == 1 && target->state >= FRAME && target->state <= POSTED)
        cancel(p,target);
    return 1;
}

word da_invoke(da_pool *p, int op, word a, word b, word c) {
    task *t, *other;
    if (!p || p->error) return 0;
    if (!p->in_tick) return fail(p, "operation outside tick");
    switch (op) {
    case DA_IDLE: return !p->active;
    case DA_START:
        if (p->started) return 0;
        return p->started = 1;
    case DA_CREATE:
        if (!a) return fail(p, "invalid function id");
        t = allocate(p, BUILDING, a, b);
        return t ? t->handle : 0;
    case DA_DELAY:
        if (a > INT32_MAX || UINT64_MAX - p->ms < a) return fail(p, "invalid delay or deadline overflow");
        t = allocate(p, a ? TIMER : FRAME, 0, 0);
        if (!t) return 0;
        t->deadline = a ? p->ms + a : p->frame;
        return t->handle;
    case DA_EVENT:
        if (b && a > INT32_MAX) return fail(p,"invalid event key");
        if (b == 2) a |= UINT32_C(0x80000000);
        t = allocate(p, EVENT, 0, 0);
        if (!t) return 0;
        t->result = a;
        return t->handle;
    case DA_TAKE:
        if (p->current) return fail(p, "recursive task dispatch");
        if (!p->head) return 0;
        t = lookup(p, p->head);
        p->head = t->next;
        if (!p->head) p->tail = 0;
        t->next = 0;
        --p->used.ready;
        t->state = RUNNING;
        p->current = t->handle;
        trace(p, "resume", t);
        return p->current;
    case DA_RETAIN: return retain(p, a);
    case DA_RELEASE: return release(p, a);
    }
    t = lookup(p, a);
    if (!t) return 0;
    switch (op) {
    case DA_CANCEL: return cancel(p,t);
    case DA_PUBLISH:
        if (t->state != BUILDING) return fail(p, "duplicate task publication");
        enqueue(p, t);
        return a;
    case DA_LOCAL_STRING: case DA_LOCAL_OBJECT: case DA_STRING: case DA_OBJECT: case DA_READ: case DA_WRITE: case DA_BIND:
        if (b >= t->count || (t->state != BUILDING && t->state != RUNNING))
            return fail(p, "invalid frame field");
        if (op == DA_READ) return t->fields[b].bits;
        if (op == DA_BIND && c && !retain(p, c)) return 0;
        if ((op == DA_STRING || op == DA_OBJECT) && c && p->resource)
            p->resource(p->owner, op, c, 1);
        drop(p, &t->fields[b]);
        t->fields[b].owned = c && op != DA_WRITE ? op : 0;
        return t->fields[b].bits = c;
    }
    if (p->current != a || t->state != RUNNING) return fail(p, "task is not running");
    switch (op) {
    case DA_KIND: return t->kind;
    case DA_PC: return t->pc;
    case DA_AWAIT:
        if (t->target || !c) return fail(p, "invalid wait state");
        other = lookup(p, b);
        if (!other || other->state == BUILDING) return fail(p, "invalid await target");
        {
            task *v = other;
            for (;;) {
                if (v == t) return fail(p, "cyclic wait");
                if (v->state != WAITING) break;
                v = lookup(p, v->target);
                if (!v) return 0;
            }
        }
        if (!retain(p, b)) return 0;
        t->target = b;
        if (other->state == DONE) return 1;
        if (p->used.waiters == p->max.waiters) return fail(p, "waiter limit");
        ++p->used.waiters;
        t->pc = c;
        t->state = WAITING;
        if (other->last) lookup(p, other->last)->next = a;
        else other->first = a;
        other->last = a;
        p->current = 0;
        trace(p, "wait", t);
        return 0;
    case DA_RESULT:
        other = lookup(p, t->target);
        if (!other || other->state != DONE) return fail(p, "result not ready");
        if (other->cancelled) return fail(p,"awaited task cancelled");
        b = other->result;
        release(p, t->target);
        t->target = 0;
        return b;
    case DA_FINISH:
        if (t->target) return fail(p, "unread await result");
        /* The string return sequence has already transferred one reference.
         * ARC results need a pin until the last handle is released. */
        if (c && c != DA_STRING && c != DA_OBJECT) return fail(p, "invalid result tag");
        t->resource = c;
        if (c == DA_OBJECT && b && p->resource) p->resource(p->owner, c, b, 1);
        finish(p, t, b);
        p->current = 0;
        return 1;
    default: return fail(p, "invalid async opcode");
    }
}

/* Debug-only observation must never poison the scheduler on a stale handle. */
int da_snapshot(const da_pool *p, word h, word *kind, word *pc, word index, word *value) {
    word i = (h & 65535u) - 1u;
    if (!p || !kind || !pc || i >= p->capacity) return 0;
    const task *t = &p->slots[i];
    if (t->handle != h || (t->state != WAITING && t->state != READY && t->state != RUNNING)) return 0;
    *kind = t->kind;
    *pc = t->pc;
    if (!value) return 1;
    if (t->state == RUNNING || index >= t->count) return 0;
    *value = t->fields[index].bits;
    return 1;
}
