#include "include/dumlet_jit.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(expr) do { if (!(expr)) { fprintf(stderr,"%s:%d %s failed (%s)\n", \
    __FILE__, __LINE__, #expr, dj_error(s)); exit(1); } } while(0)

int main(void) {
    dj_session *s=dj_create();
    CHECK(s && !dj_create());
    int32_t answer=987;
    dj_stats before={0}, after={0};
    const char *files[]={"test/backend/perf/integer.dum","test/backend/perf/primes.dum"};
    const char *args[]={"--jit=eager", NULL};
    const int expected[]={15354269,3908641};
    CHECK(!dj_run(s,&answer) && answer==987);
    for (int i=0;i<1000;i++) {
        args[1]=files[i&1];
        CHECK(dj_load(s,2,args));
        CHECK(dj_get_stats(s,&before) && before.generation>after.generation);
        CHECK(before.live_modules==1 && before.hits==0 && before.compiled==1);
        CHECK(dj_run(s,&answer) && answer==expected[i&1]);
        CHECK(dj_finish(s,NULL));
        CHECK(dj_get_stats(s,&after) && after.live_modules==0 && after.hits==1);
        CHECK(after.allocations==after.frees);
        CHECK(!dj_run(s,&answer) && answer==expected[i&1]);
    }
    const char *bg[]={"--jit=background",files[0]};
    CHECK(dj_load(s,2,bg) && dj_run(s,&answer) && dj_run(s,&answer));
    CHECK(dj_get_stats(s,&before) && before.attempts==1);
    CHECK(dj_load(s,2,args) && dj_run(s,&answer) && answer==expected[1]);
    const char *bad[]={"--jit=eager","--jit-budget=10",files[0]};
    answer=-998;
    CHECK(dj_load(s,3,bad) && !dj_run(s,&answer));
    CHECK(answer==-998 && strstr(dj_error(s),"JIT_LIMIT"));
    CHECK(!dj_run(s,&answer) && !dj_finish(s,NULL));
    CHECK(dj_get_stats(s,&after) && !after.live_modules);
    CHECK(!dj_load(s,0,NULL) && !dj_run(s,&answer));
    dj_destroy(s);
    s=dj_create();
    CHECK(s && dj_load(s,2,args) && dj_run(s,&answer) && answer==expected[1]);
    dj_destroy(s);
    puts("JIT API: 1000 releases, reload, background retirement, result and session guards passed");
    return 0;
}
