#include "Fault.h"
#include <stdlib.h>
#include <stdio.h>
void FaultHandler(const char* file, unsigned short line) {
    fprintf(stderr, "DVM assertion at %s:%u\n", file, (unsigned)line);
    abort();
}
