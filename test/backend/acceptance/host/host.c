/* Small embedding host linked against the same libraries as a deployed client.
 * Guest stdout is separate from native observations on stderr. */
#include <windows.h>
#include "dvm.h"
#include "dvm_ffi.h"
#include "dvm_external_ffi.h"

static int instance, run, next_id = 730;

static int image_create(char* path)
{
    int id = ++next_id;
    if (strcmp(path, "host-ffi-probe") != 0)
        exit(2);
    fprintf(stderr, "callback %d %d %s %s %d\n",
            instance, run, dvm_ext_func_map[34], path, id);
    return id;
}

static double now_ms(void)
{
    LARGE_INTEGER ticks, frequency;
    QueryPerformanceFrequency(&frequency);
    QueryPerformanceCounter(&ticks);
    return 1000.0 * ticks.QuadPart / frequency.QuadPart;
}

int main(int argc, char** argv)
{
    int bench = argc == 3 && !strcmp(argv[2], "--bench");
    int arc = argc == 3 && !strcmp(argv[2], "--bench-arc");
    if (argc != 2 && !bench && !arc)
        return 1;
    for (instance = 1; instance <= (bench || arc ? 1 : 2); ++instance) {
        double start = now_ms();
        dvm_ctx* vm = dvm_vm_create(arc, 0);
        if (!vm) return 1;
        init_internal_ffi(vm);
        init_external_ffi((reg_u*)vm->mem->registers, vm->mem->mem_space);
        set_ffi((ffi_ptr)image_create, 34);
        if (dvm_interpret(vm, argv[1]) != 0) {
            dvm_vm_destroy(vm);
            return 1;
        }
        fprintf(stderr, "load %d %.9f\n", instance, now_ms() - start);
        for (run = 1; run <= 2; ++run) {
            start = now_ms();
            dvm_run(vm);
            fprintf(stderr, "run %d %d %.9f\n", instance, run, now_ms() - start);
        }
        putchar('\n');
        set_ffi(NULL, 34);
        dvm_vm_destroy(vm);
    }
    return 0;
}
