/* Exercise shared FFI converters with two live VMs and a reusable host buffer. */
#include "dvm.h"
#include "../../../dvm/dvm_string.h"
#include <math.h>
#include "dvm_ffi.h"
#include "dvm_external_ffi.h"

static int instance;
static char scratch[32];

static const char* echo(const char* value)
{
    sprintf_s(scratch, sizeof(scratch), "%c%s", 'A' + instance, value);
    return scratch;
}

static int image(char* name)
{
    if (strcmp(name, "icon.png") != 0) exit(2);
    return 42;
}

/* Run failure paths in child processes because a DVM text error exits. */
static int boundaries(const char* mode)
{
    dvm_ctx* vm = dvm_vm_create(0, 0);
    dvm_mem* mem = vm->mem;
    if (!strcmp(mode, "utf8")) dvm_string_copy(mem, "\xf0\x80\x80\x80", 4);
    if (!strcmp(mode, "nul")) dvm_string_copy(mem, "A\0B", 3);

    /* Leave only the 16-byte header and a single terminator. */
    const int max = 1024 * 1024 - 16 - 1;
    static char bytes[1024 * 1024];
    memset(bytes, 'x', sizeof(bytes));
    if (!strcmp(mode, "overflow")) dvm_string_copy(mem, bytes, max + 1);
    if (strcmp(mode, "boundaries")) return 3;

    int first = dvm_string_copy(mem, bytes, 128);
    int second = dvm_string_copy(mem, bytes, 4096);
    dvm_string_retain(mem, first);
    dvm_string_release(mem, first);
    dvm_string_release(mem, second);
    if (strlen(dvm_string_data(mem, first)) != 128) return 4;
    dvm_string_release(mem, first);
    int large = dvm_string_copy(mem, bytes, max);
    if (large != first || strlen(dvm_string_data(mem, large)) != max) return 5;
    dvm_string_release(mem, large);

    float inputs[] = { -0.0f, INFINITY, -INFINITY, NAN, 1.2345678f };
    const char* expected[] = { "-0", "Infinity", "-Infinity", "NaN", "1.2345678" };
    for (int i = 0; i < 5; ++i) {
        mem->registers[XMM0].f32 = inputs[i];
        dvm_text_execute(mem, ds_float);
        if (strcmp(dvm_string_data(mem, mem->registers[EAX].i32), expected[i])) return 6;
        mem->registers[EDI].i32 = 0;
        dvm_text_execute(mem, ds_drain);
    }
    dvm_vm_destroy(vm);
    return 0;
}

int main(int argc, char** argv)
{
    if (argc == 3 && !strcmp(argv[1], "--test")) return boundaries(argv[2]);
    if (argc != 2) return 1;
    dvm_ctx* contexts[2];
    for (instance = 0; instance < 2; ++instance) {
        dvm_ctx* vm = contexts[instance] = dvm_vm_create(0, 0);
        init_internal_ffi(vm);
        init_external_ffi((reg_u*)vm->mem->registers, vm->mem->mem_space);
        if (dvm_interpret(vm, argv[1])) return 1;
    }
    set_ffi((ffi_ptr)echo, 63);
    set_ffi((ffi_ptr)image, 34);
    for (int round = 0; round < 2; ++round) {
        for (instance = 0; instance < 2; ++instance) {
            dvm_run(contexts[instance]);
            memset(scratch, 0, sizeof(scratch));
        }
    }
    for (int i = 0; i < 2; ++i) dvm_vm_destroy(contexts[i]);
    return 0;
}
