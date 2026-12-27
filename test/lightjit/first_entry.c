/* Link only this executable with --wrap=lj_publish. Time the first transfer
   through the generated entry pointer without modifying the RX mapping. */
#include "dvm.h"
#include "dvm_ffi.h"
#include "dvm_external_ffi.h"
#include "lightjit/internal.h"
#include <assert.h>
#include <inttypes.h>

static lj_site *pending;
static void *page;
static uint64_t first;

static uint32_t timed(lj_frame *frame) {
    first=lj_now();
    pending->page=page;
    return ((lj_entry)page)(frame);
}

const char *__real_lj_publish(lj_state *,lj_site *,lj_region *);
const char *__wrap_lj_publish(lj_state *j,lj_site *s,lj_region *r) {
    const char *why=__real_lj_publish(j,s,r);
    if (!why && !pending) {
        assert(r->recursive);
        pending=s;
        page=s->page;
        s->page=(void *)timed;
    }
    return why;
}

int main(int argc,char **argv) {
    assert(argc==2);
    dvm_ctx *vm=dvm_vm_create(0,0);
    lj_options opt=lj_defaults();
    opt.mode=LJ_AUTO;
    assert(vm && lj_configure(vm,&opt));
    init_internal_ffi(vm);
    init_external_ffi((reg_u *)vm->mem->registers,vm->mem->mem_space);
    assert(!dvm_interpret(vm,argv[1]));
    uint64_t begin=lj_now();
    dvm_run(vm);
    uint64_t end=lj_now();
    assert(first>=begin && first<=end && pending && pending->page==page);
    assert(lj_read(vm).hits==21 && vm->mem->registers[EAX].i32==46368);
    printf("%" PRIu64 " %" PRIu64 " %" PRIu64 "\n",first-begin,pending->compile_ns,end-begin);
    dvm_vm_destroy(vm);
}
