#include "dvm_embed.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* Advance only the embedded CPU clock between checks. */
static int fake_clock;
int __real_clock_gettime(clockid_t,struct timespec *);
int __wrap_clock_gettime(clockid_t id,struct timespec *ts) {
    static time_t elapsed;
    if (!fake_clock || id != CLOCK_THREAD_CPUTIME_ID) return __real_clock_gettime(id,ts);
    elapsed += 2;
    *ts = (struct timespec){elapsed,0};
    return 0;
}

typedef struct { int index, reject; } input;
static dvm_action frame(void *user,int slot,int index,int sum,int state,int *result) {
    input *in = user;
    int n = index%32;
    assert(slot == 55 && index == in->index++ && state == 1);
    assert(sum == 1984*index - (index/32)*496 - n*(n-1)/2);
    (void)result;
    return in->reject ? DVM_REJECT : DVM_SUSPEND;
}
static dvm_program *load(char *source, size_t bytes, int mode) {
    dvm_binding binding = {"frame",55};
    lj_options o = lj_defaults();
    o.mode = mode;
    o.backedges = 1;
    dvm_program *p = dvm_program_load_lightjit(source,bytes,&binding,1,&o);
    assert(p);
    return p;
}
static void compare(dvm_program *base, dvm_program *jit, unsigned budget, unsigned us, int reject) {
    input a = {0,reject}, b = {0,reject};
    dvm_instance *v = dvm_instance_create(base,frame,&a);
    dvm_instance *w = dvm_instance_create(jit,frame,&b);
    assert(v && w);
    for (int i = 0; i < 65; ++i) {
        unsigned limit = i ? budget : 100000;
        dvm_result first = dvm_resume(v,i,limit,us);
        char why[256];
        snprintf(why,sizeof why,"%s",dvm_last_error());
        assert(dvm_resume(w,i,limit,us) == first);
        assert(dvm_steps(v) == dvm_steps(w) && a.index == b.index);
        assert(!strcmp(dvm_output(v),dvm_output(w)));
        if (first == DVM_LIMIT || first == DVM_ERROR) {
            assert(!strcmp(why,dvm_last_error()));
            if (fake_clock) assert(first == DVM_LIMIT && dvm_steps(w) == 1025);
            assert(dvm_resume(w,0,100000,1000000) == DVM_ERROR);
            break;
        }
        if (i == 64) {
            assert(first == DVM_DONE && a.index == 64);
            assert(!strcmp(dvm_output(w),"125984"));
            assert(dvm_lightjit_stats(w).hits >= 64);
        } else assert(first == DVM_FRAME);
    }
    dvm_instance_destroy(v);
    dvm_instance_destroy(w);
}
/* On the third iteration the native load must retry in the interpreter.
   The pending load must count once even if it traps at the limit. */
static void check_guard_steps(void) {
    char code[] = ".text\n.globl main.i\nmain.i:\n\tpush %ebp\n\tmovi %esp, %ebp\n"
        "\tmovi $4, %edi\n.Ltop:\n\tmovi (%edi), %eax\n\tsubi $4, %edi\n"
        "\tjmp .Ltop\n\tleave\n\tret\n.section .end\n";
    dvm_program *p[] = {load(code,strlen(code),LJ_OFF),load(code,strlen(code),LJ_AUTO)};
    for (unsigned limit = 9; limit <= 11; ++limit) {
        char message[256];
        for (int mode = 0; mode < 2; ++mode) {
            dvm_instance *v = dvm_instance_create(p[mode],frame,NULL);
            assert(v);
            assert(dvm_resume(v,0,limit,1000000) == (limit == 9 ? DVM_LIMIT : DVM_ERROR));
            assert(dvm_steps(v) == 10);
            if (!mode) snprintf(message,sizeof message,"%s",dvm_last_error());
            else {
                assert(!strcmp(message,dvm_last_error()));
                if (limit > 9) assert(dvm_lightjit_stats(v).hits == 1);
            }
            dvm_instance_destroy(v);
        }
    }
    dvm_program_release(p[0]);
    dvm_program_release(p[1]);
}
int main(int argc, char **argv) {
    assert(argc == 2 || argc == 3);
    if (argc==3) {
        FILE *input_file=fopen(argv[2],"rb");
        char source[16384];
        assert(input_file);
        size_t bytes=fread(source,1,sizeof source,input_file);
        fclose(input_file);
        unsigned steps=0;
        for (int mode=0;mode<2;mode++) {
            dvm_program *p=load(source,bytes,mode ? LJ_AUTO : LJ_OFF);
            dvm_instance *instance=dvm_instance_create(p,frame,NULL);
            assert(instance && dvm_resume(instance,0,100000,1000000)==DVM_DONE);
            if (!mode) steps=dvm_steps(instance);
            assert(steps==dvm_steps(instance) && !dvm_lightjit_stats(instance).hits);
            dvm_instance_destroy(instance);
            dvm_program_release(p);
        }
    }
    check_guard_steps();
    FILE *f = fopen(argv[1],"rb");
    char src[16384];
    assert(f);
    size_t len = fread(src,1,sizeof src,f);
    fclose(f);
    dvm_program *base = load(src,len,LJ_OFF), *jit = load(src,len,LJ_AUTO);
    input a = {0}, b = {0};
    dvm_instance *v = dvm_instance_create(jit,frame,&a);
    dvm_instance *w = dvm_instance_create(jit,frame,&b);
    for (int i = 0; i < 65; ++i) {
        if (i < 8) assert(dvm_resume(v,i,100000,1000000) == DVM_FRAME);
        if (i == 8) dvm_instance_destroy(v);
        assert(dvm_resume(w,i,100000,1000000) == (i == 64 ? DVM_DONE : DVM_FRAME));
        if (i < 8) assert(dvm_steps(v) == dvm_steps(w));
    }
    assert(a.index == 8 && b.index == 64);
    dvm_instance_destroy(w);
    input c = {0};
    v = dvm_instance_create(base,frame,&c);
    assert(dvm_resume(v,0,100000,1000000) == DVM_FRAME);
    assert(dvm_resume(v,1,100000,1000000) == DVM_FRAME);
    unsigned n = dvm_steps(v);
    dvm_instance_destroy(v);
    unsigned limits[] = {1,2,127,1023,1024,1025,n-1,n,n+1,100000};
    for (size_t i = 0; i < sizeof limits / sizeof *limits; ++i)
        compare(base,jit,limits[i],1000000,0);
    fake_clock = 1;
    compare(base,jit,100000,1000000,0);
    fake_clock = 0;
    compare(base,jit,100000,0,0);
    compare(base,jit,100000,1000000,1);
    dvm_program_release(base);
    dvm_program_release(jit);
    puts("embedded: 65 resumes, 2 instances, exact steps and errors passed");
}
