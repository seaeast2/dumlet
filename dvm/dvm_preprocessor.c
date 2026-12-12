#include "dvm.h"

//#include "tvm_preprocessor.h"
//#include "tvm_file.h"
//#include "tvm_tokens.h"

//#include <unistd.h>
#include <string.h>

// %include 지시자를 읽어서 현재 파일과 병합한다.
static int process_includes(char **src, int *src_len, struct dvm_htab_ctx *defines)
{
	char *pp_directive_delimiter;
	char *begin, *end;
	char *temp_str;
	char *filename;
	char* addition_str;
	char* new_src;
	FILE* filp;
	int linelen;
	size_t addition_len;
	size_t first_block_len;
	size_t second_block_len;
	size_t new_src_len;

	// "%inlucde" 의 위치를 찾는다.
	pp_directive_delimiter = strstr(*src, TOK_INCLUDE);
	if (!pp_directive_delimiter)
		return 0;

	// 첫번째 new line 의 위치를 찾는다.
	begin = pp_directive_delimiter, end = strchr(begin, '\n');
	if (!end || !begin)
		return 0;

	linelen = end - begin;
	temp_str = calloc(linelen + 1, sizeof(char));
	if (!temp_str)
		return 0;

	memcpy(temp_str, begin, linelen);

	// %include filename 으로 지정된 파일을 open
	filename = (strchr(temp_str, ' ') + 1);
	filp = dvm_fopen(filename, ".vm", "r");

	if (!filp) {
		printf("Unable to open file \"%s\"\n", filename);
		free(temp_str);
		return -1;
	}

	free(temp_str);

	// include 를 통해 읽어들인 파일크기
	addition_len = dvm_flength(filp);
	addition_str = calloc(addition_len, sizeof(char));

	dvm_fcopy(addition_str, addition_len, filp);
	fclose(filp);

	// 읽어들인 src 에서 "%include filename" 부분을 지우고
	// 그 위치에 새로 읽어들인 file 을 붙여넣는다.
	// 그렇게 완성한 것이 new_src
	first_block_len = (begin - *src);
	second_block_len = ((*src + *src_len) - end);
	new_src_len = ( first_block_len + addition_len + second_block_len);

	new_src = (char *)calloc(sizeof(char), new_src_len);
	strncpy(new_src, (*src), first_block_len);
	strcat(new_src, addition_str);
	strcat(new_src, end+1);

	free(*src);
	*src = new_src;
	*src_len = strlen(*src);
	return 1;
}

// %define 을 읽고 정의를 define hashtable에 저장
static int process_defines(	char **src, int *src_len, struct dvm_htab_ctx *defines)
{
	char *pp_directive_delimiter;
	char* begin;
	char* end;
	int offset;
	int length;
	char* tempstr;
	char* keystr;
	char* valstr;
	size_t new_src_len;
	size_t first_block_len;
	size_t second_block_len;

	// "%define" 지시자 찾기
	pp_directive_delimiter = strstr(*src, TOK_DEFINE);
	if (!pp_directive_delimiter)
		return 0;

	begin = pp_directive_delimiter;
	end = strchr(begin, '\n');

	if (!end)
		return 0;

	offset = strlen(TOK_DEFINE) + 1;

	if (begin + offset >= end) {
		printf("Define missing arguments.\n");
		return -1;
	}

	length = (end - (begin + offset));
	//char tempstr[length + 1];
	tempstr = (char*)malloc(length + 1);
	if (!tempstr)
		return -1;

	memset(tempstr, 0, length + 1);
	memcpy(tempstr, begin + offset, length);

	keystr = tempstr;
	valstr = strchr(tempstr, ' ');

	/* If there is a value, seperate the key and value
	 * with a null character.
	 */
	if (valstr) {
		*valstr = 0;
		valstr += 1;
	}

	if (!keystr || !valstr) {
		printf("Define missing arguments.\n");
		return -1;
	}

  // source code 에 있는 define 을 define hash table 에 저장
	if (dvm_htab_find(defines, keystr) < 0)
		dvm_htab_add_ref(defines, keystr, valstr, strlen(valstr) + 1);
	else {
		printf("Multiple definitions for %s.\n", keystr);
		return -1;
	}

	/* Remove the define line so it is not processed again. */
	new_src_len = *src_len - (end - begin);
	first_block_len = begin - *src;
	second_block_len = (*src + *src_len) - end;

	memmove(&(*src)[first_block_len], end, second_block_len);

	free(tempstr);

	*src = realloc(*src, sizeof(char) * new_src_len);
	*src_len = new_src_len;

	return 1;
}

static int preprocess_pass(	char **src, int *src_len, struct dvm_htab_ctx *defines)
{
	int ret = 0;

	ret += process_includes(src, src_len, defines);
	ret += process_defines(src, src_len, defines);
	return ret;
}


// %include, %define 문을 처리
int dvm_preprocess(char **src, int *src_len, struct dvm_htab_ctx *defines)
{
	int ret = 1;

	while (ret > 0)
		ret = preprocess_pass(src, src_len, defines);

	return ret;
}
