/* Load both programs before running either. Their class IDs overlap. */
#include "dvm.h"
#include "dvm_ffi.h"
#include "dvm_external_ffi.h"

static int reuse(dvm_ctx* vm)
{
    int first = dvm_mem_vmalloc(vm, 4, 1);
    dvm_set_type(vm->mem, first, 2);
    if (dvm_actual_type(vm->mem, first, 0) != 2) return 2;
    dvm_mem_vmfree(vm, first);

    int second = dvm_mem_vmalloc(vm, 4, 1);
    if (second != first) return 3;
    int id;
    memcpy(&id, (char*)vm->mem->mem_space + second - 8, sizeof(id));
    if (id != 0) return 4;
    dvm_set_type(vm->mem, second, 3);
    if (dvm_is_type(vm->mem, second, 2) || !dvm_is_type(vm->mem, second, 3)) return 5;
    dvm_mem_vmfree(vm, second);
    return 0;
}

int main(int argc, char** argv)
{
    if (argc != 3) return 1;
    dvm_ctx* contexts[2];
    for (int i = 0; i < 2; ++i) {
        dvm_ctx* vm = contexts[i] = dvm_vm_create(0, 0);
        init_internal_ffi(vm);
        init_external_ffi((reg_u*)vm->mem->registers, vm->mem->mem_space);
        if (dvm_interpret(vm, argv[i + 1])) return 1;
        int code = reuse(vm);
        if (code) return code;
    }
    for (int i = 0; i < 4; ++i) dvm_run(contexts[i % 2]);
    for (int i = 0; i < 2; ++i) dvm_vm_destroy(contexts[i]);
    return 0;
}
