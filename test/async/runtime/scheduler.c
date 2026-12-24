#include "dvm_task.h"
#include <assert.h>
#include <stdio.h>
#include <stdint.h>

#define OP(op,a,b,c) da_invoke(p,DA_##op,a,b,c)
#define START() assert(da_begin(p,0,0))
#define TAKE() OP(TAKE,0,0,0)
#define DROP(h) assert(OP(RELEASE,h,0,0))
#define FINISH(h,v) assert(OP(FINISH,h,v,0))
static uint32_t spawn(da_pool *p) {
    uint32_t h = OP(CREATE,1,2,0);
    assert(h && OP(WRITE,h,1,73) == 73 && OP(PUBLISH,h,0,0) == h);
    return h;
}
static void empty(da_pool *p) {
    da_stats s = da_inspect(p);
    assert(!s.tasks && !s.frames && !s.bytes && !s.pending && !s.waiters);
    assert(!da_error(p));
    da_free(p);
}
int main(void) {
    da_pool *p = da_new(1,NULL);
    START();
    uint32_t a = spawn(p), b = spawn(p), c = spawn(p);
    assert(TAKE() == a && OP(READ,a,1,0) == 73 && !OP(AWAIT,a,c,1));
    assert(TAKE() == b && !OP(AWAIT,b,c,1));
    assert(TAKE() == c && da_inspect(p).waiters == 2);
    FINISH(c,7);
    assert(TAKE() == a && OP(RESULT,a,0,0) == 7);
    assert(OP(AWAIT,a,c,2) && OP(RESULT,a,0,0) == 7);
    DROP(c);
    FINISH(a,0);
    DROP(a);
    assert(TAKE() == b && OP(RESULT,b,0,0) == 7);
    FINISH(b,0);
    DROP(b);
    assert(da_end(p) == 1);
    empty(p);

    p = da_new(2,NULL);
    START();
    uint32_t waits[5];
    for (int i=0; i<5; ++i) {
        uint32_t h = spawn(p), d = OP(DELAY,i == 3 ? 0 : i == 4 ? 1 : 5,0,0);
        waits[i] = h;
        assert(TAKE() == h && !OP(AWAIT,h,d,1));
        DROP(d);
        DROP(h);
    }
    assert(!da_end(p) && da_begin(p,0,0) && !TAKE() && !da_end(p));
    assert(da_begin(p,1,UINT64_C(1)<<40));
    for (int i = 0; i<5; ++i) {
        uint32_t h = TAKE();
        assert(h == waits[(i+3)%5] && OP(PC,h,0,0) == 1);
        assert(!OP(RESULT,h,0,0));
        FINISH(h,0);
    }
    assert(da_end(p) == 1 && !da_begin(p,0,0));
    empty(p);

    p = da_new(3,NULL);
    START();
    a = spawn(p);
    b = spawn(p);
    assert(TAKE() == a && !OP(AWAIT,a,b,1) && TAKE() == b);
    assert(!OP(AWAIT,b,a,1) && da_error(p));
    da_free(p);

    da_limits limits = {1,16,1,1};
    p = da_new(4,&limits);
    START();
    a = spawn(p);
    assert(!OP(CREATE,1,0,0) && da_error(p));
    da_free(p);
    p = da_new(5,&limits);
    START();
    assert(!OP(CREATE,1,UINT32_MAX,0) && da_error(p));
    da_free(p);
    p = da_new(6,NULL);
    START();
    a = spawn(p);
    assert(TAKE() == a);
    FINISH(a,7);
    assert(!OP(FINISH,a,7,0) && da_error(p));
    da_free(p);
    p = da_new(7,NULL);
    START();
    a = spawn(p);
    assert(TAKE() == a);
    FINISH(a,7);
    DROP(a);
    b = spawn(p);
    assert(a != b && (a & 65535) == (b & 65535));
    assert(!OP(RETAIN,a,0,0) && da_error(p));
    da_free(p);
    p = da_new(8,NULL);
    START();
    a = OP(EVENT,23,0,0);
    DROP(a);
    assert(!da_end(p));
    da_token token;
    assert(da_request(p,23,&token));
    assert(da_post(p,token,1,42) && !da_post(p,token,1,43));
    assert(da_begin(p,0,1) && da_end(p)==1);
    empty(p);
    p = da_new(9,NULL);
    assert(!da_post(p,token,1,1));
    assert(da_begin(p,0,UINT64_MAX) && !OP(DELAY,1,0,0) && da_error(p));
    da_free(p);
    p = da_new(10,&limits);
    START();
    for (int i=0; i<65535; ++i) {
        a = spawn(p);
        assert(TAKE() == a);
        DROP(a);
        FINISH(a,0);
    }
    assert(!OP(CREATE,1,0,0) && da_error(p) && !da_inspect(p).tasks);
    da_free(p);
    limits = (da_limits){4,64,1,1};
    p = da_new(11,&limits);
    START();
    a = spawn(p);
    b = spawn(p);
    c = spawn(p);
    assert(TAKE() == a && !OP(AWAIT,a,c,1));
    assert(TAKE() == b && !OP(AWAIT,b,c,1) && da_error(p));
    da_free(p);

    p = da_new(12,&limits);
    START();
    a = OP(EVENT,5,0,0);
    b = OP(EVENT,6,0,0);
    DROP(a);
    DROP(b);
    assert(!da_end(p));
    assert(da_request(p,5,&token) && da_post(p,token,1,10)==1);
    assert(da_request(p,6,&token) && da_post(p,token,1,20)==-1);
    assert(da_error(p));
    da_free(p);

    p = da_new(13,&limits);
    assert(!da_reserve(p,3) && da_reserve(p,2));
    START();
    assert(!da_begin(p,0,0));
    a=spawn(p);
    assert(TAKE()==a);
    assert(!OP(AWAIT,a,a,1) && da_error(p));
    da_free(p);

    p=da_new(14,NULL);
    START();
    a=spawn(p);
    assert(TAKE()==a && !OP(READ,a,2,0) && da_error(p));
    da_free(p);

    p=da_new(15,NULL);
    START();
    a=spawn(p);
    assert(TAKE()==a);
    b=OP(DELAY,0,0,0);
    assert(!OP(AWAIT,a,b,1));
    DROP(b);
    assert(!da_end(p));
    assert(da_begin(p,1,0));
    assert(OP(CANCEL,a,0,0) && !OP(CANCEL,a,0,0));
    DROP(a);
    assert(da_end(p)==1);
    empty(p);
    puts("scheduler passed");
    return 0;
}
