#include "dvm.h"
#include "dvm_ffi.h"
#include "dvm_external_ffi.h"
#include "lightjit/internal.h"
#include <assert.h>
#include "reference.h"
#include "payload.h"

static dvm_ctx *player;
static int calls, timed;
static uint64_t started, elapsed[64];
static void frame(void) {
    dvm_reg_u *regs = player->mem->registers;
    int i = calls++, rest = i%32;
    assert(i == regs[EDI].i32 && regs[EDX].i32 == 1);
    assert(regs[ESI].i32 == 1984*i - (i/32)*496 - rest*(rest-1)/2);
    regs[EAX].i32 = i+1;
    if (timed) {
        uint64_t now = lj_now();
        if (i) elapsed[i-1] = now - started;
        started = now;
    }
}
static int sounds;
static void event(int output) {
    dvm_reg_u *r = player->mem->registers;
    int index = output ? sounds++ : calls++;
    assert(calls == sounds + !output && index < 64);
    assert(r[EDI].i32 == index && r[EDX].i32 == index / 8);
    assert(r[ESI].i32 == (index%8 + output)*148);
    /* An external call invalidates caller-saved state. */
    r[EAX].i32 = output ? -1 : index*17+3;
    r[ESI].i32 = r[EDX].i32 = -10000;
}
static void input(void) { event(0); }
static void sound(void) { event(1); }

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
#include "recursion.h"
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
#ifndef LJ_TRACE_EXPERIMENT
    first_exit(w);
#endif
    dvm_vm_destroy(v);
    dvm_vm_destroy(w);
}
int main(int argc, char **argv) {
    assert(argc >= 3);
    if (!strcmp(argv[1],"recursion")) {
        player=create(LJ_AUTO,0);
        recursion_test(player,argv[2],argc==4 ? argv[3] : NULL);
        dvm_vm_destroy(player);
    } else if (!strcmp(argv[1],"float-guards")) {
        player = create(LJ_AUTO,0);
        float_guards(player,argv[2]);
        dvm_vm_destroy(player);
    } else if (!strcmp(argv[1],"scaled")) {
        player = create(LJ_AUTO,0);
        check_scaled(player,argv[2]);
        dvm_vm_destroy(player);
    } else if (!strcmp(argv[1],"payload")) {
        player = create(LJ_AUTO,0);
        check_payload(player,argv[2]);
        dvm_vm_destroy(player);
    } else if (!strcmp(argv[1],"events")) {
        int native = argc == 3;
        player = create(native ? LJ_AUTO : LJ_OFF,0);
        player->mem->arc = 1;
        dvm_ext_func_map[56] = "inputFrame";
        dvm_ext_func_map[57] = "sound";
        ffi_converter_ptrs[56] = input;
        ffi_converter_ptrs[57] = sound;
        assert(!dvm_interpret(player,argv[2]));
        dvm_run(player);
        assert(calls == 64 && sounds == 64);
        if (native) {
            int loops = 0, functions = 0;
            for (int k=0;k<player->lj->count;k++) {
                lj_site *s = player->lj->sites+k;
                if (s->guard_exits || !s->hits) continue;
                if (s->function) ++functions;
                else ++loops;
            }
            if (!loops || !functions) lj_report(player,stderr);
            assert(loops && functions);
        }
        dvm_vm_destroy(player);
#ifdef LJ_TRACE_EXPERIMENT
    } else if (!strcmp(argv[1],"trace-exit")) {
        assert(argc == 5);
        player = create(LJ_AUTO,0);
        assert(!dvm_interpret(player,argv[2]));
        dvm_run(player);
        lj_state *j = player->lj;
        assert(j->loops[3]);
        lj_site *s = j->sites+j->loops[3]-1;
        assert(s->page && s->hits && s->guard_exits);
        /* Enter the recorded path directly with the opposite condition.
           Check the first exit before the interpreter can hide a mismatch. */
        dvm_reg_u bank[NReg] = {0};
        int value = atoi(argv[3]);
        bank[EAX].i32 = value;
        bank[ECX].i32 = 99;
        unsigned char *mem = calloc(1,MAX_MEMORY_SIZE);
        assert(mem);
        lj_frame f = {.regs=bank,.memory=mem,.size=MAX_MEMORY_SIZE,.span=j->span};
        assert(checked_entry(&f,(lj_entry)s->page)==LJ_GUARD);
        assert(f.next_pc == (unsigned)atoi(argv[4]));
        assert(f.flags == (value==500 ? 1 : 2) && f.remainder==value%7);
        assert(bank[EAX].i32==value && bank[ECX].i32==99 && !bank[EDX].i32);
        assert(j->global_count==1 && *(int *)(mem+j->globals[0].offset)==value);
        free(mem);
        dvm_vm_destroy(player);
#endif
    } else if (!strcmp(argv[1],"state")) {
        for (int i = 2; i < argc; ++i) state(argv[i],1);
        printf("state: %d full register, flag and memory comparisons passed\n",argc-2);
    } else if (!strcmp(argv[1],"timed")) {
        timed = 1;
        player = create(LJ_AUTO,0);
        assert(!dvm_interpret(player,argv[2]));
        uint64_t begin = lj_now();
        dvm_run(player);
        uint64_t end = lj_now();
        assert(calls == 64 && lj_read(player).hits);
        elapsed[63] = end-started;
        FILE *f = fopen(argv[3],"w");
        assert(f);
        fprintf(f,"{\"ns\":%llu,\"frames\":[",(unsigned long long)(end-begin));
        for (int i=0;i<64;i++) fprintf(f,"%s%llu",i?",":"",(unsigned long long)elapsed[i]);
        fputs("],\"stats\":",f);
        lj_report(player,f);
        fputs("}\n",f);
        assert(!fclose(f));
        dvm_vm_destroy(player);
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
