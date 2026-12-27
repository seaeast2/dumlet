#define DVM_GUARD_IMPLEMENTATION
#include "dvm_embed.h"
#include "guard.h"
#include "dvm.h"
#include "dvm_ffi.h"
#include "dvm_external_ffi.h"
#include "dvm_string.h"
#include <limits.h>
#include <setjmp.h>
#include <time.h>
#include <sys/mman.h>
#ifdef DVM_ENABLE_LIGHTJIT
#include "lightjit/internal.h"

/* No generated frame can span a checked instruction boundary. Let the
   interpreter perform the time check and report the original error PC. */
unsigned lj_available(void);
void lj_charge(unsigned);
#endif

/* A failed load can leave a partially built parser graph. Track its storage
 * independently of the graph, including reallocations and string temporaries. */
typedef union block block;
union block {
    long double align;
    struct { block *next, **link; size_t bytes; } list;
};
typedef struct { block *head; size_t used; } storage;
struct dvm_program {
    storage arena;
    unsigned refs;
    dvm_ctx *image;
    uint64_t bindings;
};
struct dvm_instance {
    storage arena;
    dvm_program *program;
    dvm_ctx vm;
    dvm_reg_u *saved;
    dvm_callback callback;
    void *user;
    unsigned steps, limit;
    uint64_t deadline;
    int stack_min, started, finished;
    char output[4096];
    size_t written;
};
static storage *current;
static dvm_instance *running;
static jmp_buf boundary;
static char error[256];
extern dvm_ctx *g_vm;
void dvm_run_embedded(dvm_ctx *);
void dvm_copy_data(dvm_mem *, dvm_mem *);

const char *dvm_last_error(void) { return error; }
unsigned dvm_steps(const dvm_instance *i) { return i->steps; }

/* Never block in the interpreter on a full host output pipe. */
const char *dvm_output(const dvm_instance *i) { return i->output; }
void dvm_print(const char *format, ...) {
    size_t room = sizeof running->output - running->written;
    va_list args;
    va_start(args, format);
    int n = vsnprintf(running->output + running->written, room, format, args);
    va_end(args);
    if (n < 0 || (size_t)n >= room) dvm_trap("script output limit");
    running->written += n;
}

void dvm_trap(const char *reason) {
    snprintf(error, sizeof error, "%s", reason);
    longjmp(boundary, DVM_ERROR);
}

/* Reserve large zero-filled arenas lazily. libc can otherwise reuse a large
 * freed block and touch every page when clearing it for a new instance. */
enum { MAP_THRESHOLD = 32768 };
static void drop(block *b) {
    if (b->list.bytes >= MAP_THRESHOLD) munmap(b, sizeof *b + b->list.bytes);
    else free(b);
}

void dvm_discard(void *ptr) {
    if (!ptr) return;
    block *b = (block *)ptr - 1;
    *b->list.link = b->list.next;
    if (b->list.next) b->list.next->list.link = b->list.link;
    current->used -= b->list.bytes;
    drop(b);
}

void *dvm_resize(void *ptr, size_t count, size_t size) {
    const size_t cap = 64u << 20;
    block *old = ptr ? (block *)ptr - 1 : NULL;
    size_t before = old ? old->list.bytes : 0;
    if (size && count > (cap - current->used + before) / size)
        dvm_trap("allocation limit");
    size_t bytes = count * size;
    block **link = old ? old->list.link : &current->head;
    block *next = old ? old->list.next : *link;
    block *b;
    if (old && bytes >= MAP_THRESHOLD && before >= MAP_THRESHOLD) {
        b = mremap(old, sizeof *b + before, sizeof *b + bytes, MREMAP_MAYMOVE);
        if (b == MAP_FAILED) dvm_trap("virtual memory resize failed");
    } else if (bytes >= MAP_THRESHOLD) {
        b = mmap(NULL, sizeof *b + bytes, PROT_READ | PROT_WRITE,
                 MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        if (b == MAP_FAILED) dvm_trap("virtual memory allocation failed");
    } else {
        b = old && before < MAP_THRESHOLD ? realloc(old, sizeof *b + bytes)
                                           : calloc(1, sizeof *b + bytes);
    }
    if (!b) dvm_trap("out of memory");
    if (old && (before >= MAP_THRESHOLD) != (bytes >= MAP_THRESHOLD)) {
        memcpy(b + 1, ptr, bytes < before ? bytes : before);
        drop(old);
    }
    *link = b;
    b->list.link = link;
    b->list.next = next;
    b->list.bytes = bytes;
    if (next) next->list.link = &b->list.next;
    current->used = current->used - before + bytes;
    return b + 1;
}

static void release(storage *arena) {
    block *b = arena->head;
    while (b) {
        block *next = b->list.next;
        drop(b);
        b = next;
    }
}

static uint64_t now_ns(void) {
    struct timespec t;
    /* Charge only the monotonic CPU time of the executing thread. A scheduler
     * preemption must never permanently disable a healthy script. */
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t);
    return (uint64_t)t.tv_sec * 1000000000 + t.tv_nsec;
}

#ifdef DVM_ENABLE_LIGHTJIT
unsigned lj_available(void) {
    unsigned n = running->steps, room = 1024 - n%1024;
    if (!(n%1024) || n >= running->limit) return 0;
    return room < running->limit-n ? room : running->limit-n;
}
void lj_charge(unsigned count) { running->steps += count; }
lj_stats dvm_lightjit_stats(const dvm_instance *i) { return lj_read(&i->vm); }
int dvm_lightjit_poll(dvm_instance *i) {
    if (current || !i || i->finished) return 0;
    dvm_reg_u *saved = i->vm.mem->registers;
    i->vm.mem->registers = i->program->image->mem->registers;
    int result = lj_poll(&i->vm);
    i->vm.mem->registers = saved;
    return result;
}
#endif

void dvm_check_pc(int pc, int count, int stack) {
    if ((unsigned)pc >= (unsigned)count) dvm_trap("invalid instruction address");
    if (stack < running->stack_min || stack > MAX_MEMORY_SIZE / 4) dvm_trap("stack exhausted");
    unsigned n = running->steps++;
    /* Time checks are for sustained computation. Short frame handlers can
     * finish within one quantum even when a VM host reports a clock jump. */
    enum { quantum = 1024 };
    if (n >= running->limit || (n && n % quantum == 0 && now_ns() >= running->deadline)) {
        snprintf(error, sizeof error, "execution limit at instruction %d", pc);
        longjmp(boundary, DVM_LIMIT);
    }
}

void *dvm_address(void *base, int offset) {
    if ((unsigned)offset > MAX_MEMORY_SIZE - 4) dvm_trap("memory out of bounds");
    return (char *)base + offset;
}

int *dvm_stack_slot(void *base, int word) {
    if (word < running->stack_min || word >= MAX_MEMORY_SIZE / 4) dvm_trap("invalid stack address");
    return (int *)base + word;
}

int dvm_divisor(int dividend, int divisor) {
    if (!divisor || (dividend == INT_MIN && divisor == -1)) dvm_trap("invalid integer division");
    return divisor;
}

int dvm_external(int slot) {
    dvm_instance *i = running;
    if ((unsigned)slot < 18 || (i->vm.tasks && slot == DA_FFI_SLOT) || (slot >= 64 && slot < 64 + ds_count)) {
        call_external_func(&i->vm, slot);
        return 0;
    }
    if ((unsigned)slot >= 63 || !(i->program->bindings & (UINT64_C(1) << slot)))
        dvm_trap("unregistered host function");
    dvm_reg_u *r = i->vm.mem->registers;
    dvm_action action = i->callback(i->user, slot, r[EDI].i32, r[ESI].i32, r[EDX].i32, &r[EAX].i32);
    if (action == DVM_REJECT) dvm_trap("host callback rejected");
    if (action == DVM_SUSPEND && i->vm.tasks) dvm_trap("async callback cannot suspend");
    return action == DVM_SUSPEND;
}

static void leave(void) {
    g_vm = NULL;
    current = NULL;
    running = NULL;
}

#ifdef DVM_ENABLE_LIGHTJIT
dvm_program *dvm_program_load(const char *code, size_t size, const dvm_binding *bindings, size_t count) {
    return dvm_program_load_lightjit(code, size, bindings, count, NULL);
}

dvm_program *dvm_program_load_lightjit(const char *code, size_t size, const dvm_binding *bindings,
                                       size_t count, const lj_options *opt) {
#else
dvm_program *dvm_program_load(const char *code, size_t size, const dvm_binding *bindings, size_t count) {
#endif
    if (current || !code || !size || size > (8u << 20) || memchr(code, 0, size)) {
        snprintf(error, sizeof error, "invalid program or reentrant load");
        return NULL;
    }
    dvm_program *p = calloc(1, sizeof *p);
    if (!p) { snprintf(error, sizeof error, "program allocation failed"); return NULL; }
    current = &p->arena;
    p->refs = 1;
    if (setjmp(boundary)) {
        dvm_freeall();
        leave();
        dvm_program_release(p);
        return NULL;
    }
    p->image = dvm_vm_create(0, 1);
#ifdef DVM_ENABLE_LIGHTJIT
    if (opt && !lj_configure(p->image,opt)) dvm_trap("invalid lightjit options");
    if (p->image->lj) lj_reset(p->image);
#endif
    init_internal_ffi(p->image);
    for (int slot = 32; slot < 64; ++slot) dvm_ext_func_map[slot] = NULL;
    for (size_t j = 0; j < count; ++j) {
        int slot = bindings[j].slot;
        if (slot < 32 || slot >= 63 || !bindings[j].name || dvm_ext_func_map[slot])
            dvm_trap("invalid binding");
        dvm_ext_func_map[slot] = bindings[j].name;
        p->bindings |= UINT64_C(1) << slot;
    }
    char *source = dvm_resize(NULL, size + 2, 1);
    memcpy(source, code, size);
    source[size] = '\n';
    int length = size + 2;
    if (!dvm_read_header(p->image, source, &length)) dvm_trap("invalid async header");
    if (p->image->async_program && strstr(source, "\tcall da_submit_increment\n")) {
        int found = 0;
        for (size_t j=0; j<count; ++j)
            if (!strcmp(bindings[j].name,"da_submit_increment")) found = 1;
        if (!found) dvm_trap("missing submitIncrement GPU provider");
    }
    dvm_load_types(p->image->mem, source, &length);
    dvm_lex_init(source, "embedded");
    p->image->prog->start = -1;
    if (dvm_parse_program(p->image) || p->image->prog->start < 0 ||
        p->image->prog->start >= p->image->prog->num_instr - 1)
        dvm_trap("invalid program entry");
    dvm_freeall();
    dvm_discard(source);
    dvm_mem_init_fheap();
    leave();
    return p;
}

void dvm_program_release(dvm_program *p) {
    if (p && !--p->refs) {
#ifdef DVM_ENABLE_LIGHTJIT
        if (p->image) lj_dispose(p->image);
#endif
        release(&p->arena);
        free(p);
    }
}

dvm_instance *dvm_instance_create(dvm_program *p, dvm_callback callback, void *user) {
    if (current || !p || !callback) return NULL;
    dvm_instance *i = calloc(1, sizeof *i);
    if (!i) { snprintf(error, sizeof error, "instance allocation failed"); return NULL; }
    current = &i->arena;
    i->program = p;
    ++p->refs;
    if (setjmp(boundary)) {
        leave();
        dvm_instance_destroy(i);
        return NULL;
    }
    i->callback = callback;
    i->user = user;
    i->vm.prog = p->image->prog;
#ifdef DVM_ENABLE_LIGHTJIT
    /* The program image never runs. Each copy starts with empty counters,
       no code pages, and references only immutable program symbols. */
    if (p->image->lj) {
        i->vm.lj = malloc(sizeof(lj_state));
        if (i->vm.lj) *i->vm.lj = *p->image->lj;
        else i->vm.lj_disabled = "allocation";
    } else i->vm.lj_disabled = p->image->lj_disabled;
#endif
    if (p->image->async_program) {
        static uint64_t generation;
        if (generation == UINT64_MAX) dvm_trap("instance generation exhausted");
        i->vm.tasks = da_new(++generation, NULL);
        if (!i->vm.tasks) dvm_trap("scheduler allocation");
        i->vm.async_program = 1;
    }
    i->vm.mem = dvm_mem_create(MAX_MEMORY_SIZE);
    dvm_copy_data(i->vm.mem, p->image->mem);
    if (i->vm.tasks) i->vm.mem->arc = p->image->mem->arc;
    i->stack_min = (i->vm.mem->heap_offset + dvm_mem_get_fheap_size(HEAP_KIND_32)
                    + dvm_mem_get_fheap_size(HEAP_KIND_128) + 3) / 4;
    dvm_reset_stack(&i->vm);
    dvm_mem_set_inst_ptr(i->vm.mem, i->vm.prog->start);
    i->saved = i->vm.mem->registers;
    leave();
    return i;
}

void dvm_instance_destroy(dvm_instance *i) {
    if (i && !current) {
#ifdef DVM_ENABLE_LIGHTJIT
        lj_dispose(&i->vm);
#endif
        release(&i->arena);
        dvm_program_release(i->program);
        free(i);
    }
}

static dvm_result execute(dvm_instance *i, int input, unsigned instructions, unsigned microseconds) {
    if (current || !i || i->finished) return DVM_ERROR;
    current = &i->arena;
    running = i;
    i->steps = 0;
    i->written = 0;
    i->output[0] = 0;
    i->limit = microseconds ? instructions : 0;
    const uint64_t start = now_ns();
    i->deadline = start + (uint64_t)microseconds * 1000;
    /* Parsed operands point to registers in the program image. Only this
     * activation can use the bank. Never borrow another instance's memory. */
    dvm_reg_u *bank = i->program->image->mem->registers;
    memcpy(bank, i->saved, NReg * sizeof *bank);
    i->vm.mem->registers = bank;
    if (i->vm.tasks) {
        dvm_reset_stack(&i->vm);
        dvm_mem_set_inst_ptr(i->vm.mem, i->vm.prog->start);
    } else if (i->started) bank[EAX].i32 = input;
    i->started = 1;
    dvm_result fault = DVM_FRAME;
    switch (setjmp(boundary)) {
        case 0: dvm_run_embedded(&i->vm); break;
        case DVM_LIMIT: fault = DVM_LIMIT; break;
        default: fault = DVM_ERROR; break;
    }
    memcpy(i->saved, bank, NReg * sizeof *bank);
    i->vm.mem->registers = i->saved;
    leave();
    if (fault) {
        if (i->vm.tasks) {
            uint32_t kind=0, state=0, task=da_current(i->vm.tasks);
            if (task && da_snapshot(i->vm.tasks,task,&kind,&state,0,NULL)) {
                size_t used = strlen(error);
                snprintf(error + used, sizeof error - used, " task %u function %u state %u",task,kind,state);
            }
        }
        int pc = bank[EIP].i32;
        if (pc >= i->vm.prog->num_instr) pc = i->vm.prog->num_instr - 1;
        while (pc >= 0 && i->vm.prog->instr[pc] != 0x31) --pc;
        if (pc >= 0) {
            dvm_operand *loc = i->vm.prog->operands[pc];
            int id = loc->scale_or_dbgfid;
            const char *file = id > 0 ? dvm_debug_get_file(i->program->image->debug, id) : NULL;
            size_t used = strlen(error);
            if (file) snprintf(error + used, sizeof error - used, " at %s:%d", file, loc->disp_or_dbgline);
        }
    }
    if (i->vm.tasks) {
        int done = fault ? -1 : da_end(i->vm.tasks);
        if (!fault && done < 0) {
            snprintf(error, sizeof error, "%s", da_error(i->vm.tasks));
            fault = DVM_ERROR;
        }
        i->finished = done != 0;
    } else i->finished = fault || bank[EIP].i32 == i->vm.prog->num_instr - 1;
    return fault ? (dvm_result)fault : (i->finished ? DVM_DONE : DVM_FRAME);
}

dvm_result dvm_resume(dvm_instance *i, int input, unsigned instructions, unsigned microseconds) {
    if (!i || i->vm.tasks) return DVM_ERROR;
    return execute(i, input, instructions, microseconds);
}

dvm_result dvm_tick(dvm_instance *i, uint64_t frame, uint64_t ms, unsigned instructions, unsigned microseconds) {
    if (!i || !i->vm.tasks || current || i->finished) return DVM_ERROR;
    current = &i->arena;
    int ok = da_begin(i->vm.tasks, frame, ms);
    current = NULL;
    if (!ok) {
        const char *reason = da_error(i->vm.tasks);
        snprintf(error, sizeof error, "%s", reason ? reason : "non-monotonic async clock");
        if (reason) i->finished = 1;
        return DVM_ERROR;
    }
    return execute(i, 0, instructions, microseconds);
}

int dvm_request_token(const dvm_instance *i, uint32_t key, da_token *out) {
    return i && !current && !i->finished && da_request(i->vm.tasks, key, out);
}
int dvm_post_event(dvm_instance *i, da_token token, int success, uint32_t result) {
    if (!i || current || i->finished) return 0;
    return da_post(i->vm.tasks, token, success, result);
}
