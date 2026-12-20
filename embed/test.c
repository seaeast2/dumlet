#include "dvm_embed.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static dvm_action frame(void *user, int slot, int a, int b, int c, int *out) {
    assert(slot == 55);
    *(int *)user = a;
    return DVM_SUSPEND;
}

static dvm_program *load(const char *text) {
    const dvm_binding binding = {"frame",55};
    return dvm_program_load(text, strlen(text), &binding, 1);
}

static dvm_instance *node(dvm_program *p, int *state) {
    if (!p) fprintf(stderr, "%s\n", dvm_last_error());
    assert(p);
    dvm_instance *i = dvm_instance_create(p, frame, state);
    assert(i);
    return i;
}

#define MAIN ".text\n.globl main.i\nmain.i:\n"
#define FRAME "call frame.iiii\n"
static void fail(dvm_instance *survivor, const char *text, dvm_result expected) {
    dvm_program *p = load(text);
    int state;
    dvm_instance *i = node(p, &state);
    dvm_program_release(p);
    assert(dvm_resume(i, 0, 500000, 50000) == expected);
    assert(dvm_resume(i, 0, 10, 1000) == DVM_ERROR);
    dvm_instance_destroy(i);
    assert(dvm_resume(survivor,0,1000,50000) == DVM_FRAME);
}

/* Exercise the real compiler's .file/.loc/.type directives, text arena,
 * fixed heap pools and global initializers with two live activations. */
static void compiled(void) {
    FILE *source = fopen("out/isolation.vm", "rb");
    assert(source);
    char code[65536];
    size_t size = fread(code, 1, sizeof code, source);
    assert(size < sizeof code && feof(source));
    fclose(source);
    code[size] = 0;
    dvm_program *p = load(code);
    int x, y;
    for (int cycle = 0; cycle < 100; ++cycle) {
        dvm_instance *a = node(p, &x), *b = node(p, &y);
        assert(dvm_resume(a,0,50000,50000) == DVM_FRAME && x == 1);
        assert(dvm_resume(b,0,50000,50000) == DVM_FRAME && y == 1);
        assert(dvm_resume(a,2,50000,50000) == DVM_FRAME && x == 3);
        assert(!strcmp(dvm_output(a), "value2"));
        assert(dvm_resume(b,7,50000,50000) == DVM_FRAME && y == 8);
        assert(!strcmp(dvm_output(b), "value7"));
        dvm_instance_destroy(a);
        assert(dvm_resume(b,1,50000,50000) == DVM_FRAME && y == 16);
        assert(!strcmp(dvm_output(b), "value71"));
        assert(dvm_resume(b,-1,50000,50000) == DVM_DONE);
        dvm_instance_destroy(b);
    }
    dvm_program_release(p);
}

int main(void) {
    compiled();
    /* A literal %% after five conversions consumes no register. */
    dvm_program *format = load(MAIN
        "lea ds1lit_0, %edi\nmovi $1, %esi\nmovi $2, %edx\n"
        "movi $3, %ecx\nmovi $4, %r8\nmovi $5, %r9\ncall printf.vsiiiii\nret\n"
        ".data\n.balign 1\nds1lit_0:\n.ascii \"%d%d%d%d%d%%\"\n.byte 0\n.section .end\n");
    int state;
    dvm_instance *printer = node(format, &state);
    assert(dvm_resume(printer, 0, 1000, 50000) == DVM_DONE);
    assert(!strcmp(dvm_output(printer), "12345%%"));
    dvm_instance_destroy(printer);
    dvm_program_release(format);
    assert(!load("bad program"));
    assert(!load(MAIN "bogus %eax\n"));
    assert(!load(MAIN "movi %bad, %eax\n"));
    dvm_program *p = load(MAIN "movi $2, %edi\n" FRAME
        "addi %eax, %edi\n" FRAME "ret\n.type main.i, @function\n");
    int x = 0, y = 0;
    dvm_instance *a = node(p,&x), *b = node(p,&y);
    dvm_program_release(p);
    assert(dvm_resume(a,0,1000,50000) == DVM_FRAME && x == 2);
    assert(dvm_resume(b,0,1000,50000) == DVM_FRAME && y == 2);
    assert(dvm_resume(a,3,1000,50000) == DVM_FRAME && x == 5 && y == 2);
    assert(dvm_resume(a,-1,1000,50000) == DVM_DONE);
    dvm_instance_destroy(a);
    p = load(MAIN FRAME "cmpi $0, %eax\nje main.i\nloop:\njmp loop\n");
    a = node(p,&x);
    dvm_instance *healthy = node(p,&y);
    dvm_instance *timed = node(p,&x);
    dvm_instance *expired = node(p,&x);
    dvm_program_release(p);
    assert(dvm_resume(expired,0,1000,0) == DVM_LIMIT);
    dvm_instance_destroy(expired);
    assert(dvm_resume(timed,0,1000,50000) == DVM_FRAME);
    assert(dvm_resume(timed,1,10000000,1) == DVM_LIMIT);
    assert(dvm_steps(timed) < 10000000);
    dvm_instance_destroy(timed);
    assert(dvm_resume(a,0,1000,50000) == DVM_FRAME);
    assert(dvm_resume(healthy,0,1000,50000) == DVM_FRAME);
    assert(dvm_resume(a,1,1000,50000) == DVM_LIMIT);
    dvm_instance_destroy(a);
    assert(dvm_resume(healthy,0,1000,50000) == DVM_FRAME);
    fail(healthy, MAIN "jmp main.i\n", DVM_LIMIT);
    fail(healthy, MAIN "call main.i\n", DVM_ERROR);
    fail(healthy, MAIN "movi $-1, %edi\ncall ds_length.ii\n", DVM_ERROR);
    fail(healthy, MAIN "movi $-1, %eax\nmovi (%eax), %edi\n", DVM_ERROR);
    fail(healthy, MAIN "movi $0, %esp\npush %eax\n", DVM_ERROR);
    fail(healthy, MAIN "divi $0, %eax\n", DVM_ERROR);
    fail(healthy, MAIN "movi $200, %edi\ncall vmalloc.iii\n", DVM_ERROR);
    dvm_instance_destroy(healthy);
    assert(dvm_resume(b,7,1000,50000) == DVM_FRAME && y == 9);
    assert(dvm_resume(b,-1,1000,50000) == DVM_DONE);
    dvm_instance_destroy(b);
    puts("DVM isolation, resume, limits, faults and teardown passed");
}
