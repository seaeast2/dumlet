#include "dvm.h"

dvm_debug* dvm_debug_create() {
	dvm_debug* gd = (dvm_debug*)malloc(sizeof(dvm_debug));
	if (!gd)
		return 0;

	dvm_debug_init(gd);

	return gd;
}

void dvm_debug_init(dvm_debug* gd) {
	if (!gd)
		return;
	/* 디버그 file 초기화 */
	gd->num_file = 0;
	gd->filenames = 0;
	gd->filenames = realloc(gd->filenames, (gd->num_file + 1) * sizeof(char*));
	if (gd->filenames == 0) {
		assert(0 && "fail to alloc memory in dvm_debug_init()."); 
	}
	gd->filenames[0] = 0; // 첫번째는 항상 NULL 로 설정

	/* 함수명 초기화 */
	gd->num_func = 0;
	gd->funcs = 0;

	/* break point 초기화 */
	gd->num_break_point = 0;
	memset(gd->break_points, 0, sizeof(gd->break_points));

	/* 호출스택 초기화 */
	gd->call_stack = (istack*)malloc(sizeof(istack));
	istack_init(gd->call_stack);
}

// 파일 추가
void dvm_debug_add_file(dvm_debug* gd, int file_id, const char* filename) {
	if (!gd)
		return;
	if (file_id > gd->num_file + 1)
		assert(0 && "invalid debug file index.");

	gd->num_file++;
	gd->filenames = realloc(gd->filenames, (gd->num_file + 1) * sizeof(char*));
	if (gd->filenames == NULL) {
		assert(0 && "fail to add new debug file.");
	}

	gd->filenames[file_id] = malloc((strlen(filename) + 1) * sizeof(char));
	if (gd->filenames[file_id] == NULL) {
		assert(0 && "fail to alloc debug filename");
	}
	strcpy(gd->filenames[file_id], filename);
	dvm_trim_double_quote(gd->filenames[file_id]); // 양끝단의 " 삭제
}

const char* dvm_debug_get_file(dvm_debug* gd, int file_id)
{
	if (file_id > gd->num_file)
		return 0;

	return gd->filenames[file_id];
}

int dvm_debug_get_file_id(dvm_debug* gd, const char* filename)
{
	for (int i = 1; i < gd->num_file+1; i++) {
		if (strcmp(gd->filenames[i], filename) == 0)
			return i;
	}
	return -1;
}

int dvm_debug_add_func(dvm_debug* gd, int inst_ptr, const char* funcname) {
	if (!gd)
		return -1;

	if (strlen(funcname) == 0)
		assert(0 && "invalid function name");

	gd->num_func++;
	gd->funcs = realloc(gd->funcs, (gd->num_func + 1) * sizeof(dvm_debug_func_info));
	if (gd->funcs == NULL)
		assert(0 && "fail to add new function info.");

	/* function 시작 instruction 주소 */
	gd->funcs[gd->num_func - 1].func_start_inst_ptr = inst_ptr;
	 
	/* function name 문자열 할당 및 복사 */
	gd->funcs[gd->num_func-1].func_name = (char*)malloc((strlen(funcname) + 1) * sizeof(char));
	if (gd->funcs[gd->num_func - 1].func_name == NULL)
		assert(0 && "fail to alloc debug function name.");
	strcpy(gd->funcs[gd->num_func - 1].func_name, funcname);
	return gd->num_func - 1;
}

dvm_debug_func_info* dvm_debug_get_func_info(dvm_debug* gd, int func_id) {
	if (func_id + 1 > gd->num_func)
		return 0;

	return gd->funcs + func_id;
}

/* 함수 시작 명령어 주소로 함수 id 반환 */
int dvm_debug_get_func_id(dvm_debug* gd, int func_start_inst)
{
	for (int i = 0; i < gd->num_func; i++) {
		if (gd->funcs[i].func_start_inst_ptr == func_start_inst)
			return i;
	}
	return -1;
}

void dvm_debug_add_break_point(dvm_debug* gd, int file_id, int line) {
	dvm_debug_loc_info* break_point = 0;
	
	if (gd->num_break_point >= MAX_BREAK_POINT)
		return;
	
	break_point = (dvm_debug_loc_info*)malloc(sizeof(dvm_debug_loc_info));
	if (!break_point)
		assert(0 && "fail to alloc break point info");
	break_point->file_id = file_id;
	break_point->line = line;

	gd->num_break_point++;
	gd->break_points[gd->num_break_point - 1] = break_point;
}

int dvm_debug_remove_break_point(dvm_debug* gd, int file_id, int line) {
	/*
	* 동일한 break point 가 발견되면 배열에서 삭제하고, 
	가장 뒷부분에 있는 break point로 빈 구멍을 메움.
	*/
	for (int i = 0; i < gd->num_break_point; i++) {
		if (gd->break_points[i]->file_id == file_id &&
			gd->break_points[i]->line == line) {
			free(gd->break_points[i]);
			if (i == gd->num_break_point-1)
				gd->break_points[i] = 0;
			else {
				gd->break_points[i] = gd->break_points[gd->num_break_point - 1];
				gd->break_points[gd->num_break_point - 1] = 0;
				--gd->num_break_point;
			}
			return 1;
		}
	}

	return 0;
}

int dvm_debug_is_break_point(dvm_debug* gd, int file_id, int line)
{
	for (int i = 0; i < gd->num_break_point; i++) {
		if (gd->break_points[i]->file_id == file_id &&
			gd->break_points[i]->line == line) {
			return 1;
		}
	}

	return 0;
}

void dvm_debug_destroy(dvm_debug* gd) {
	int i = 0;
	if (!gd)
		return;

	for (i = 1; i < gd->num_file + 1; i++) {
		if (gd->filenames[i])
			free(gd->filenames[i]);
	}
	free(gd->filenames);
	free(gd->funcs);

	for (i = 0; i < gd->num_break_point; i++) {
		free(gd->break_points[i]);
	}
	if (gd->num_break_point)
		free(gd->break_points);

	free(gd->call_stack); /* 호출 스택 해제*/

	free(gd);
}

