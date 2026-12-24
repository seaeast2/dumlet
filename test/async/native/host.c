#include "dumlet_native.h"
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <assert.h>
#include <string.h>

void dumlet_output(int32_t value) { printf("%" PRId32,value); }
void dumlet_trace(uint64_t frame,uint64_t ms,uint32_t event,uint32_t h,uint32_t kind,uint32_t pc) {
    static const char *events[] = {"","create","resume","wait","finish"};
    fprintf(stderr,"%" PRIu64 " %" PRIu64 " %s %u %u %u\n",frame,ms,events[event],h,kind,pc);
}
int main(int argc, char **argv) {
    FILE *clock = argc == 3 ? fopen(argv[1],"r") : NULL;
    if (!clock || !dumlet_init()) return 2;
    if (!strcmp(argv[2],"event")) {
        assert(!dumlet_tick(0,0));
        uint64_t old = dumlet_request(42);
        assert(old && dumlet_post_event(old,0,0)==-1);
        assert(dumlet_tick(1,1)==-1 && strstr(dumlet_error(),"external operation failed"));
        dumlet_destroy();
        assert(dumlet_init() && !dumlet_tick(0,0));
        assert(!dumlet_post_event(old,1,1));
        uint64_t token = dumlet_request(42);
        assert(token && dumlet_post_event(token,1,123)==1);
        assert(!dumlet_post_event(token,1,124));
        assert(dumlet_tick(1,UINT64_C(1)<<40)==1);
        dumlet_destroy();
        fclose(clock);
        return 0;
    }
    uint64_t frame, ms;
    int status = 0;
    while (!status && fscanf(clock,"%" SCNu64 " %" SCNu64,&frame,&ms)==2)
        status=dumlet_tick(frame,ms);
    fclose(clock);
    if (strcmp(argv[2],"ok")) {
        assert(status == -1 && strstr(dumlet_error(),argv[2]));
        dumlet_destroy();
        return 0;
    }
    da_stats stats=dumlet_stats();
    dumlet_destroy();
    return status != 1 || stats.tasks || stats.frames || stats.bytes || stats.pending || stats.waiters;
}
