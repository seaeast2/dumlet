/* Linux test executable. Measure only this thread in user mode. Separate
   passes avoid requiring four simultaneous hardware counters. */
#include "dvm.h"
#include "dvm_ffi.h"
#include "dvm_external_ffi.h"
#include "lightjit/internal.h"
#include <assert.h>
#include <inttypes.h>
#include <linux/perf_event.h>
#include <sys/ioctl.h>
#include <sys/syscall.h>
#include <unistd.h>

int main(int argc, char **argv) {
    assert(argc==2);
    dvm_ctx *vm=dvm_vm_create(0,0);
    lj_options opt=lj_defaults();
    opt.mode=LJ_AUTO;
    assert(vm && lj_configure(vm,&opt));
    init_internal_ffi(vm);
    init_external_ffi((reg_u *)vm->mem->registers,vm->mem->mem_space);
    assert(!dvm_interpret(vm,argv[1]));
    for (int i=0;i<7;i++) dvm_run(vm);
    assert(lj_read(vm).hits);
    const int events[]={PERF_COUNT_HW_CPU_CYCLES,PERF_COUNT_HW_INSTRUCTIONS,
                        PERF_COUNT_HW_BRANCH_INSTRUCTIONS,PERF_COUNT_HW_BRANCH_MISSES};
    for (int i=0;i<4;i++) {
        struct perf_event_attr attr={
            .type=PERF_TYPE_HARDWARE,.size=sizeof attr,.config=events[i],
            .disabled=1,.exclude_kernel=1,.exclude_hv=1,
            .read_format=PERF_FORMAT_TOTAL_TIME_ENABLED|PERF_FORMAT_TOTAL_TIME_RUNNING
        };
        int fd=syscall(SYS_perf_event_open,&attr,0,-1,-1,0);
        if (fd<0) { perror("perf_event_open"); return 77; }
        for (int rep=0;rep<5;rep++) {
            assert(!ioctl(fd,PERF_EVENT_IOC_RESET,0));
            assert(!ioctl(fd,PERF_EVENT_IOC_ENABLE,0));
            for (int j=0;j<32;j++) {
                dvm_run(vm);
                assert(vm->mem->registers[EAX].i32==46368);
            }
            assert(!ioctl(fd,PERF_EVENT_IOC_DISABLE,0));
            uint64_t data[3];
            if (read(fd,data,sizeof data)!=sizeof data || !data[0] ||
                !data[2] || data[1]!=data[2]) {
                fprintf(stderr,"invalid or multiplexed event %d\n",events[i]);
                return 77;
            }
            printf("%d %" PRIu64 "\n",i,data[0]);
        }
        close(fd);
    }
    dvm_vm_destroy(vm);
    return 0;
}
