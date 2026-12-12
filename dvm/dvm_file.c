#include "dvm.h"
//#include "tvm_file.h"

FILE *dvm_fopen(const char *filename, const char *extension, const char *mode)
{
	FILE *filp = NULL;
	size_t fname_chars = strlen(filename) + strlen(extension) + 1;
	char *fname = calloc(fname_chars, sizeof(char));
	int i;

	if (!fname)
		return 0;

	strcpy(fname, filename);

	for (i = 0; i < 2 && !filp; i++) {
		if (i > 0)
			strcat(fname, extension);
		filp = fopen(fname, mode);
	}

	free(fname);
	return filp;
}

// source file 의 내용을 메모리로 복사 
int dvm_fcopy(char *dest, size_t size, FILE *filp)
{
	size_t i;
	long pos = ftell(filp);

	for (i = 0; i < size && !feof(filp); i++)
		dest[i] = fgetc(filp);
	dest[i - 1] = 0;

	fseek(filp, pos, SEEK_SET);

	return 0;
}

// file 의 크기를 반환
int dvm_flength(FILE *filp)
{
	int length;
	long pos = ftell(filp);

	for (length = 0; !feof(filp); length++)
		fgetc(filp);
	fseek(filp, pos, SEEK_SET);

	return length;
}
