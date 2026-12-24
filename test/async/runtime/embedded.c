#include "dvm_embed.h"
#include <assert.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define TICK(i,f,t) dvm_tick(i,f,t,1000000,200000)
static dvm_instance *callback_instance;
static dvm_action host(void *user, int slot, int a, int b, int c, int *result) {
    assert(slot == 32);
    assert(TICK(callback_instance,1,1) == DVM_ERROR);
    return DVM_SUSPEND;
}
static dvm_program *load(const char *path) {
    FILE *fp = fopen(path,"rb");
    assert(fp && !fseek(fp,0,SEEK_END));
    long size = ftell(fp);
    rewind(fp);
    char *data = malloc(size + 1);
    assert(data && fread(data,1,size,fp) == (size_t)size);
    fclose(fp);
    dvm_binding binding = {"callback",32};
    dvm_program *program = dvm_program_load(data,size,&binding,1);
    if (!program) fprintf(stderr,"load: %s\n",dvm_last_error());
    assert(program);
    free(data);
    return program;
}
int main(int argc, char **argv) {
    assert(argc == 4);
    if (!strcmp(argv[3],"mixed")) {
        for (int j=0;j<8;j++) {
            dvm_program *pair[2];
            int first=j%2;
            pair[first]=load(argv[1+first]);
            pair[1-first]=load(argv[2-first]);
            dvm_instance *x=dvm_instance_create(pair[0],host,NULL);
            dvm_instance *y=dvm_instance_create(pair[1],host,NULL);
            assert(x && y);
            dvm_program_release(pair[0]);
            dvm_program_release(pair[1]);
            assert(TICK(y,0,0)==DVM_FRAME);
            assert(dvm_resume(x,0,10000,100000)==DVM_DONE);
            if (j%2) assert(TICK(y,1,1)==DVM_DONE && !strcmp(dvm_output(y),"21"));
            dvm_instance_destroy(x);
            dvm_instance_destroy(y);
        }
        return 0;
    }
    dvm_program *p = load(argv[1]);
    dvm_instance *a = dvm_instance_create(p,host,NULL), *b = dvm_instance_create(p,host,NULL);
    callback_instance = a;
    assert(a && b);
    dvm_program_release(p);
    const char *mode = argv[3];
    if (!strcmp(mode,"sync")) {
        assert(TICK(a,0,0) == DVM_ERROR);
        assert(dvm_resume(a,0,10000,100000) == DVM_DONE);
    } else if (!strcmp(mode,"empty") || !strcmp(mode,"once")) {
        int once=!strcmp(mode,"once");
        if (once) assert(TICK(a,0,0)==DVM_FRAME);
        assert(TICK(a,once,0)==DVM_DONE && !*dvm_output(a));
    } else if (strstr(mode,"limit")) {
        assert(dvm_tick(a,0,0,3000,100000) == DVM_LIMIT);
        assert(TICK(a,0,1) == DVM_ERROR);
    } else if (!strcmp(mode,"callback")) {
        assert(TICK(a,0,0) == DVM_ERROR);
        assert(strstr(dvm_last_error(),"cannot suspend"));
        assert(strstr(dvm_last_error(),"task ") && strstr(dvm_last_error(),"function "));
        assert(strstr(dvm_last_error(),"state ") && strstr(dvm_last_error(),"callback.dum"));
    } else if (!strcmp(mode,"event")) {
        da_token ta, tb;
        assert(!dvm_request_token(a,42,&ta));
        assert(TICK(a,0,0) == DVM_FRAME && TICK(b,0,0) == DVM_FRAME);
        assert(dvm_request_token(a,42,&ta));
        assert(dvm_request_token(b,42,&tb));
        assert(!dvm_post_event(a,tb,1,3));
        assert(dvm_post_event(a,ta,1,123) == 1);
        assert(!dvm_post_event(a,ta,1,124));
        assert(TICK(a,0,1) == DVM_DONE && !strcmp(dvm_output(a),"123"));
        assert(dvm_post_event(b,tb,0,0) == -1 && TICK(b,0,1) == DVM_ERROR);
    } else if (!strcmp(mode,"instances")) {
        assert(TICK(a,0,0) == DVM_FRAME && TICK(b,20,42) == DVM_FRAME);
        assert(TICK(a,1,1) == DVM_DONE && !strcmp(dvm_output(a),"102212"));
        assert(!*dvm_output(b) && TICK(b,21,42) == DVM_DONE);
        assert(!strcmp(dvm_output(b),"102212"));
    } else if (!strcmp(mode,"events")) {
        da_token first, second, animation, stale;
        assert(TICK(a,0,0) == DVM_FRAME && TICK(b,0,0) == DVM_FRAME);
        assert(dvm_request_token(b,7,&stale));
        dvm_instance_destroy(b);
        b = NULL;
        assert(!dvm_post_event(a,stale,1,99));
        assert(dvm_request_token(a,UINT32_C(0x80000007),&animation));
        assert(dvm_post_event(a,animation,1,2));
        assert(dvm_request_token(a,7,&first) && dvm_post_event(a,first,1,1));
        assert(dvm_request_token(a,7,&second) && second.request > first.request);
        assert(dvm_post_event(a,second,1,3) && !dvm_post_event(a,first,1,9));
        assert(!dvm_request_token(a,7,&first));
        assert(TICK(a,0,1) == DVM_DONE && !strcmp(dvm_output(a),"123"));
    } else if (!strcmp(mode,"stress")) {
        for (int i = 0; i < 10000; ++i) assert(TICK(a,i,0) == DVM_FRAME);
        assert(TICK(a,10000,0) == DVM_DONE);
        assert(!strcmp(dvm_output(a),"10000"));
    } else {
        assert(dvm_resume(a,0,10000,100000) == DVM_ERROR);
        assert(dvm_tick(b,0,0,1,100000) == DVM_LIMIT);
        assert(TICK(b,0,0) == DVM_ERROR);
        FILE *clock = fopen(argv[2],"r");
        assert(clock);
        uint64_t frame, ms;
        dvm_result status = DVM_FRAME;
        while (status == DVM_FRAME && fscanf(clock,"%" SCNu64 " %" SCNu64,&frame,&ms) == 2) {
            status = TICK(a,frame,ms);
            if (status == DVM_ERROR || status == DVM_LIMIT)
                fprintf(stderr,"tick: %s\n",dvm_last_error());
            if (!strcmp(mode,"attack_pair")) {
                if (frame < 5) assert(status == DVM_FRAME && !*dvm_output(a));
                else assert(status == DVM_DONE && !strcmp(dvm_output(a),"220"));
                if (frame == 2) assert(TICK(a,1,999) == DVM_ERROR);
            }
            fputs(dvm_output(a),stdout);
        }
        assert(status == DVM_DONE && TICK(a,frame,ms) == DVM_ERROR);
        fclose(clock);
    }
    dvm_instance_destroy(a);
    dvm_instance_destroy(b);
    return 0;
}
