#include "dvm.h"
#include "dvm_ffi.h"
#include "dvm_external_ffi.h"
#include "lightjit/internal.h"
#include <assert.h>
#include "reference.h"

static dvm_ctx *player;
static int calls;
static void frame(void) {
    dvm_reg_u *regs = player->mem->registers;
    int i = calls++, rest = i%32;
    assert(i == regs[EDI].i32 && regs[EDX].i32 == 1);
    assert(regs[ESI].i32 == 1984*i - (i/32)*496 - rest*(rest-1)/2);
    regs[EAX].i32 = i+1;
}
static dvm_ctx *create(int mode, int deferred) {
    lj_options o = lj_defaults();
    o.mode = mode;
    o.backedges = 1;
    o.calls = 1;
    o.deferred = deferred;
    dvm_ctx *vm = dvm_vm_create(0,0);
    assert(vm && lj_configure(vm,&o));
    init_internal_ffi(vm);
    init_external_ffi((reg_u *)vm->mem->registers,vm->mem->mem_space);
    dvm_ext_func_map[55] = "frame";
    ffi_converter_ptrs[55] = frame;
    return vm;
}
static void state(char *file, int native) {
    dvm_ctx *v = create(LJ_OFF,0);
    assert(!dvm_interpret(v,file));
    dvm_run(v);
    dvm_ctx *w = create(LJ_AUTO,0);
    assert(!dvm_interpret(w,file));
    dvm_run(w);
    dvm_mem *a = v->mem, *b = w->mem;
    assert(!memcmp(a->registers,b->registers,NReg*sizeof(dvm_reg_u)));
    assert(a->FLAGS == b->FLAGS && a->remainder == b->remainder);
    assert(!memcmp(a->mem_space,b->mem_space,MAX_MEMORY_SIZE));
    if (native) assert(lj_read(w).hits);
    first_exit(w);
    dvm_vm_destroy(v);
    dvm_vm_destroy(w);
}
int main(int argc, char **argv) {
    assert(argc >= 3);
    if (!strcmp(argv[1],"state")) {
        for (int i = 2; i < argc; ++i) state(argv[i],1);
        printf("state: %d full register, flag and memory comparisons passed\n",argc-2);
    } else if (!strcmp(argv[1],"frame") || !strcmp(argv[1],"game")) {
        int mode = argc == 4 && !strcmp(argv[3],"off") ? LJ_OFF : LJ_AUTO;
        player = create(mode,0);
        player->mem->arc = !strcmp(argv[1],"game");
        assert(!dvm_interpret(player,argv[2]));
        dvm_run(player);
        assert(calls == 64);
        if (argc == 4 && !strcmp(argv[3],"unsupported")) {
            lj_stats t = lj_read(player);
            assert(t.disabled && !strcmp(t.disabled,"unsupported-cpu") && !t.hits && !t.live_pages);
        } else assert(mode == LJ_OFF || lj_read(player).hits);
        dvm_vm_destroy(player);
    } else {
        assert(argc == 4);
        dvm_ctx *vm = create(LJ_AUTO,1);
        assert(!dvm_interpret(vm,argv[2]));
        dvm_run(vm);
        assert(!lj_read(vm).hits && lj_poll(vm));
        lj_site *pending = &vm->lj->sites[vm->lj->loops[3]-1];
        dvm_run(vm);
        assert(vm->mem->registers[EAX].i32 == 100);
        if (!pending->page) {
            assert(pending->reason && !strcmp(pending->reason,"compile-budget"));
            printf("deferred compilation exceeded 1ms, fallback verified\n");
        } else assert(lj_read(vm).hits);
        dvm_vm_destroy(vm);
        vm = create(LJ_AUTO,0);
        for (int i = 0; i < 1000; ++i) {
            assert(!dvm_interpret(vm,argv[2+i%2]));
            assert(lj_read(vm).generation == (unsigned)i+1 && !lj_read(vm).live_pages);
            dvm_run(vm);
            assert(lj_read(vm).hits);
            assert(vm->mem->registers[EAX].i32 == 100+i%2);
            assert(lj_read(vm).hits && lj_read(vm).live_pages == 1);
            lj_site *s = &vm->lj->sites[vm->lj->loops[3]-1];
            assert(s->page);
            s->active = 1;
            lj_drop(vm->lj,s);
            assert(s->page);
            s->active = 0;
        }
        lj_reset(vm);
        assert(!lj_read(vm).live_pages && !lj_read(vm).code_bytes);
        dvm_vm_destroy(vm);
        puts("lifetime: 1000 generations passed");
    }
}
