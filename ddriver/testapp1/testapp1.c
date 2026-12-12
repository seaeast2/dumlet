#include <stdio.h>

int main(int argc, const char* argv[])
{
	int i = 0;
	printf("dumlet argv test ============\n");

	for (i = 0; i < argc; i++) {
		printf("argv %d : %s\n", i, argv[i]);
	}
	return 0;
}

