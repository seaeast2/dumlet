#define _POSIX_C_SOURCE 200809L
#include "dumlet_native.h"
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <pthread.h>
#include <string.h>

#define CHECK(expr) do { if (!(expr)) { fprintf(stderr, "%d: %s failed\n", __LINE__, #expr); exit(1); } } while (0)

static uintptr_t base, peak;
void dumlet_output(int32_t value) { (void)value; }
void dumlet_trace(uint64_t frame,uint64_t ms,uint32_t event,uint32_t h,uint32_t kind,uint32_t pc) {
    (void)frame; (void)ms; (void)event; (void)h; (void)kind; (void)pc;
    uintptr_t sample=(uintptr_t)&sample;
    uintptr_t distance=base>sample?base-sample:sample-base;
    if(distance>peak) peak=distance;
}
static uint64_t nanos(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC,&t);
    return (uint64_t)t.tv_sec*1000000000+t.tv_nsec;
}
static int compare(const void *a,const void *b) {
    uint64_t x=*(const uint64_t*)a,y=*(const uint64_t*)b;
    return (x>y)-(x<y);
}
// ru_maxrss can include the parent after a fork. VmHWM starts at exec.
// Under QEMU this is the emulator process, not the guest board's RSS.
static long peak_rss_kib(void) {
    long kib=0;
    char line[160];
    FILE *f=fopen("/proc/self/status","r");
    if(!f) return 0;
    while(fgets(line,sizeof line,f))
        if(sscanf(line,"VmHWM: %ld",&kib)==1) break;
    fclose(f);
    return kib;
}
// Only the benchmark warmup uses a worker with a known stack. Scan after
// joining. This high-water estimate includes libc and pthread startup.
static void *warmup(void *result) {
    int status=0;
    CHECK(dumlet_init());
    for(unsigned f=0; f<40 && !status; ++f) status=dumlet_tick(f,f==32?5000:f);
    dumlet_destroy();
    *(int*)result=status;
    return NULL;
}
static size_t stack_watermark(int expected) {
    const size_t size=1u<<20;
    void *storage=NULL;
    pthread_attr_t attr;
    pthread_t worker;
    int status=0;
    CHECK(!posix_memalign(&storage,4096,size));
    memset(storage,0xa5,size);
    CHECK(!pthread_attr_init(&attr));
    CHECK(!pthread_attr_setstack(&attr,storage,size));
    CHECK(!pthread_create(&worker,&attr,warmup,&status));
    CHECK(!pthread_join(worker,NULL));
    CHECK(!pthread_attr_destroy(&attr) && status==expected);
    size_t i=0;
    while (i<size && ((unsigned char*)storage)[i]==0xa5) ++i;
    free(storage);
    peak=0;
    return size-i;
}
int main(int argc,char **argv) {
    uint64_t samples[1024];
    uint64_t total_ns=0;
    unsigned peak_waiters=0, peak_pending=0, peak_frames=0;
    size_t n=0;
    da_stats stats={0};
    int status=0;
    base=(uintptr_t)&status;
    CHECK(argc==2);
    int expected=atoi(argv[1]);
    size_t watermark=stack_watermark(expected);
    for(unsigned trial=0;trial<21;trial++) {
        CHECK(dumlet_init());
        status=0;
        for(unsigned f=0;f<40 && !status;f++) {
            uint64_t start=nanos();
            status=dumlet_tick(f,f==32?5000:f);
            uint64_t elapsed=nanos()-start;
            CHECK(n < sizeof(samples)/sizeof(samples[0]));
            samples[n++]=elapsed;
            total_ns += elapsed;
            da_stats current=dumlet_stats();
            if(current.waiters>peak_waiters) peak_waiters=current.waiters;
            if(current.pending>peak_pending) peak_pending=current.pending;
            if(current.frames>peak_frames) peak_frames=current.frames;
        }
        stats=dumlet_stats();
        CHECK(status==expected);
        if(status==1) CHECK(!stats.tasks && !stats.bytes && !stats.frames && !stats.pending &&
                            !stats.waiters && !stats.ready && stats.created==stats.completed);
        else CHECK(strstr(dumlet_error(),"task slot limit"));
        dumlet_destroy();
        CHECK(!dumlet_stats().tasks);
    }
    qsort(samples,n,sizeof(*samples),compare);
    printf("{\"ticks\":%zu,\"median_ns\":%" PRIu64 ",\"p95_ns\":%" PRIu64
           ",\"max_ns\":%" PRIu64 ",\"records\":%u,\"frame_bytes\":%u,\"pool_bytes\":%u,"
           "\"ready\":%u,\"created\":%u,\"completed\":%u,\"sampled_stack\":%" PRIuPTR ",\"stack_watermark\":%zu,"
           "\"total_ns\":%" PRIu64 ",\"peak_rss_kib\":%ld,\"sampled_waiters\":%u,\"sampled_pending\":%u,"
           "\"sampled_frames\":%u,\"live_tasks\":%u,\"live_bytes\":%u,\"result\":%d}\n",
           n,samples[n/2],samples[n*95/100],samples[n-1],stats.peak_tasks,stats.peak_bytes,
           stats.reserved_bytes,stats.peak_ready,stats.created,stats.completed,peak,watermark,
           total_ns,peak_rss_kib(),peak_waiters,peak_pending,peak_frames,stats.tasks,stats.bytes,status);
}
