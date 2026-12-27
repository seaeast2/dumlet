#include "dvm.h"
#include "dvm_ffi.h"
#include "dvm_external_ffi.h"

#include "dvm_task.h"
#include <inttypes.h>
#include <errno.h>
#include <ctype.h>
#include <time.h>
#ifdef _WIN32
#include <windows.h>
static uint64_t now(void) { return GetTickCount64(); }
static void rest(unsigned ms) { Sleep(ms); }
#else
static uint64_t now(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}
static void rest(unsigned ms) {
    struct timespec t = {ms / 1000, (long)(ms % 1000) * 1000000};
    nanosleep(&t, NULL);
}
#endif

static void trace(void *user, uint64_t frame, uint64_t ms, const char *action,
                  uint32_t handle, uint32_t kind, uint32_t pc) {
    (void)user;
    fprintf(stderr, "%" PRIu64 " %" PRIu64 " %s %u %u %u\n", frame, ms, action, handle, kind, pc);
}

static int read_clock(FILE *input, uint64_t *frame, uint64_t *ms) {
    char line[128], *end, *s = line;
    if (!fgets(line,sizeof line,input) || (!strchr(line,'\n') && !feof(input))) return 0;
    while (isspace((unsigned char)*s)) ++s;
    if (!isdigit((unsigned char)*s)) return 0;
    errno = 0;
    *frame = strtoull(s,&end,10);
    if (errno || !isspace((unsigned char)*end)) return 0;
    s=end;
    while (isspace((unsigned char)*s)) ++s;
    if (!isdigit((unsigned char)*s)) return 0;
    *ms = strtoull(s,&end,10);
    while (isspace((unsigned char)*end)) ++end;
    return !errno && !*end;
}

static int play(dvm_ctx *vm, const char *path, unsigned interval, int tracing) {
    FILE *clock = path ? fopen(path, "r") : NULL;
    uint64_t frame = 0, ms = 0, start = now();
    int status = 1;
    if (path && !clock) { perror(path); return 1; }
    if (tracing) da_set_trace(vm->tasks, trace, NULL);
    for (;;) {
        if (clock) {
            if (!read_clock(clock,&frame,&ms)) {
                fprintf(stderr, "invalid or exhausted async clock\n");
                break;
            }
        } else ms = now() - start;
        if (!da_begin(vm->tasks,frame,ms)) {
            fprintf(stderr, "invalid async time\n");
            break;
        }
        vm->remaining = 10000000;
        dvm_run(vm);
        if (!vm->remaining) { fprintf(stderr, "async instruction limit\n"); break; }
        int done = da_end(vm->tasks);
        if (done < 0) { fprintf(stderr, "async error: %s\n", da_error(vm->tasks)); break; }
        if (done) { status = 0; break; }
        if (da_has_events(vm->tasks)) {
            fprintf(stderr,"async error: event requires an embedded host\n");
            break;
        }
        if (!clock) { ++frame; rest(interval); }
    }
    if (clock) fclose(clock);
    return status;
}

#ifdef DVM_ENABLE_LIGHTJIT
#include "lightjit/cli.h"
#endif
int main(int argc, char **argv) {
#ifdef DVM_ENABLE_LIGHTJIT
    lj_cli cli = {lj_defaults(), NULL, 0, 1, 0};
#endif
    const char *path = NULL;
    unsigned interval = 16;
    int tracing = 0;
	int twice = 0, arc = 0, debug = 0;
	char *file = NULL;
	for (int i = 1; i < argc; i++) {
#ifdef DVM_ENABLE_LIGHTJIT
        int option = lj_option(&cli, argv[i]);
        if (option < 0) return 2;
        if (option) continue;
#endif
		if (!strcmp(argv[i], "-v")) verbose = 1;
		else if (!strcmp(argv[i], "-t")) twice = 1;
		else if (!strcmp(argv[i], "-r")) arc = 1;
		else if (!strcmp(argv[i], "-d")) debug = 1;
        else if (!strncmp(argv[i],"--async-clock=",14)) path = argv[i] + 14;
        else if (!strcmp(argv[i],"--async-trace")) tracing = 1;
        else if (!strncmp(argv[i],"--frame-ms=",11)) {
            char *end;
            unsigned long value = strtoul(argv[i]+11,&end,10);
            if (!value || value > 60000 || *end) return 2;
            interval = (unsigned)value;
        }
		else if (!file && argv[i][0] != '-') file = argv[i];
		else return 2;
	}
	if (!file) {
		fprintf(stderr, "Usage: dvm [-v] [-t] [-r] [-d] [--async-clock=file] [--frame-ms=16] [--async-trace] file.vm\n");
		return 2;
	}

	dvm_ctx *vm = dvm_vm_create(arc, debug);
	if (!vm) return 1;
#ifdef DVM_ENABLE_LIGHTJIT
    if ((twice && (cli.seen & 64)) || !lj_configure(vm, &cli.options)) {
        dvm_vm_destroy(vm);
        return 2;
    }
#endif
	init_internal_ffi(vm);
	init_external_ffi((reg_u*)vm->mem->registers, vm->mem->mem_space);
#ifdef DVM_ENABLE_LIGHTJIT
    cli.load_ns = lj_timestamp();
#endif
	int status = dvm_interpret(vm, file);
#ifdef DVM_ENABLE_LIGHTJIT
    cli.load_ns = lj_timestamp()-cli.load_ns;
#endif
    if (!status && vm->tasks) {
        status = play(vm,path,interval,tracing);
        if (twice && !status) {
            da_free(vm->tasks);
            vm->tasks = da_new(2,NULL);
            status = vm->tasks ? play(vm,path,interval,tracing) : 1;
        }
#ifdef DVM_ENABLE_LIGHTJIT
        if (cli.path) {
            FILE *log = fopen(cli.path,"w");
            if (!log) status = 1;
            else {
                fputs("{\"runs\":[],\"stats\":",log);
                lj_report(vm,log);
                fputs("}\n",log);
                if (fclose(log)) status = 1;
            }
        }
#endif
    } else if (!status) {
#ifdef DVM_ENABLE_LIGHTJIT
        status = lj_run_cli(vm, &cli, twice);
#else
		dvm_run(vm);
		if (twice) dvm_run(vm);
#endif
	}
	dvm_vm_destroy(vm);
	return status != 0;
}
