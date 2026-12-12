#include <stdio.h>
#include <string.h>

/* Driver-only argv probe. Never overwrite an existing script or artifact. */
int main(int argc, const char* argv[])
{
    const char* output = NULL;
    for (int i = 0; i < argc; ++i) {
        printf("argv %d : %s\n", i, argv[i]);
        if (!strcmp(argv[i], "-o") && i + 1 < argc)
            output = argv[i + 1];
    }
    if (!output || strlen(output) < 4 || strcmp(output + strlen(output) - 3, ".vm"))
        return 1;
    FILE* probe;
    if (fopen_s(&probe, output, "wbx") != 0)
        return 1;
    fputs("driver argv probe\n", probe);
    return fclose(probe) != 0;
}
