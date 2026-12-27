/* Test-only dump of all published regions for a warmed input. Build
   separately against each revision so no private struct layout is shared. */
#include "dvm.h"
#include "dvm_ffi.h"
#include "dvm_external_ffi.h"
#include "lightjit/internal.h"
#include <assert.h>

int main(int argc,char **argv) {
    assert(argc==2);
    lj_options options=lj_defaults();
    options.mode=LJ_AUTO;
    dvm_ctx *vm=dvm_vm_create(0,0);
    assert(vm && lj_configure(vm,&options));
    init_internal_ffi(vm);
    init_external_ffi((reg_u *)vm->mem->registers,vm->mem->mem_space);
    assert(!dvm_interpret(vm,argv[1]));
    for (int i=0;i<7;i++) dvm_run(vm);
    assert(lj_read(vm).hits);
    for (int i=0;i<vm->lj->count;i++) {
        lj_site *s=vm->lj->sites+i;
        if (!s->page) continue;
        printf("%d %u\n",s->pc,s->bytes);
        assert(fwrite(s->page,1,s->bytes,stdout)==s->bytes);
    }
    dvm_vm_destroy(vm);
    return 0;
}
