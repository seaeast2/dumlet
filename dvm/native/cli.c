/* Default C11 host for synchronous programs built with dl --native-exe. */
#include "dumlet_program.h"
#include <stdio.h>

#if DN_ABI_VERSION != 2
#error "dl requires the Dumlet Native C v2 runtime"
#endif

static void output(void *user, const char *text, size_t length) {
    if (length && fwrite(text, 1, length, stdout) != length) *(int *)user = 1;
}

int main(void) {
    dn_instance *instance = NULL;
    dn_error error = {0};
    dn_config config = {0};
    int32_t value = 0;
    int failed = 0;
    config.version = DN_ABI_VERSION;
    config.size = sizeof config;
    config.user = &failed;
    config.output = output;
    int status = dn_create(&config, &instance, &error);
    if (status == 1) {
        status = dn_run(instance, &value);
        if (status != 1) dn_last_error(instance, &error);
        dn_destroy(instance);
    }
    if (status != 1) {
        fprintf(stderr, "%s:%u:%u: Native C error %d: %s\n",
                error.file, (unsigned)error.line, (unsigned)error.column, error.code, error.message);
        return 1;
    }
    if (failed || fflush(stdout) != 0) {
        fputs("Native C output failed\n", stderr);
        return 1;
    }
    return (int)value;
}
