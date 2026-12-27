#include "dvm.h"
#ifdef DVM_ENABLE_LIGHTJIT
#include "lightjit/internal.h"
#define ORIGIN(kind) do { if (vm->lj) lj_origin(vm, oprcnt, kind); } while (0)
#else
#define ORIGIN(kind) ((void)0)
#endif
#ifdef DVM_ENABLE_JIT
#include "jit/internal.h"
#endif
#include "dvm_task.h"
#include "dvm_string.h"
#include "dvm_ffi.h"
#include "dvm_external_ffi.h"

/* 파싱 중간에 사용할 컨텍스트 데이터 */
typedef struct parse_ctx {
	/*
	.text	: 0
	.globl	: 1
	.type	: 2
	.size	: 3
	.data	: 4
	.section: 5
	.balign : 6
	*/
	int cur_section;
	int cur_opcode; /* 현재 명령어. dvm_opcode_map 참고 */
	int cur_inst; /* 현재 명령어 주소*/
	int cur_func;
} parse_ctx;
parse_ctx pctx;

int verbose;

const char* dvm_opcode_map[] = {
	"nop",		// 0
	"int",		// 1
	"movi",		// 2
	"push",		// 3
	"pop",		// 4
	"pushf",	// 5, push flag register
	"popf",		// 6, pop flag register
	"inc",		// 7, 
	"dec",		// 8, 
	"addi",		// 9
	"subi",		// 10, A
	"muli",		// 11, B
	"divi",		// 12, C
	"modi",		// 13, D, x86에 이런 명령어는 없음, 추후 삭제 요망
	"rem",		// 14, E, x86에 이런 명령어는 없음, 추후 삭제 요망
	"not",		// 15, F, 1의 보수
	"xor",		// 16, 10
	"or",		// 17, 11
	"and",		// 18, 12
	"shl",		// 19, 13
	"shr",		// 20, 14
	"cmpi",		// 21, 15
	"jmp",		// 22, 16
	"call",		// 23, 17
	"ret",		// 24, 18
	"je",		// 25, 19
	"jne",		// 26, 1A
	"jg",		// 27, 1B
	"jge",		// 28, 1C
	"jl",		// 29, 1D
	"jle",		// 30, 1E
	"leave",	// 31, 1F
	"lea",		// 32, 20
	"prn",		// 33, 21
	"jz",		// 34, 22
	"jnz",		// 35, 23

	"movf",		// 36, 24
	"addf",		// 37, 25
	"subf",		// 38, 26
	"mulf",		// 39, 27
	"divf",		// 40, 28
	"neg",		// 41, 29, 2의 보수 계산
	"cmpf",		// 42, 2A
	"jbe",		// 43, 2B, jle 와 동등
	"jb",		// 44, 2C, jl 와 동등
	"jae",		// 45, 2D, jge 와 동등
	"ja",		// 46, 2E, jg 와 동등
	"i2f",		// 47, 2F
	"f2i",		// 48, 30

	"loc",		// 49, 31, debug location
	0
};

const char* dvm_register_map[] = {
	"%eax", 
	"%ebx", 
	"%ecx", 
	"%edx",
	"%esi", 
	"%edi", 
	"%esp", 
	"%ebp",
	"%eip",
	"%r8", 
	"%r9", 
	"%r10", 
	"%r11",
	"%r12", 
	"%r13", 
	"%r14", 
	"%r15",
	"%xmm0",
	"%xmm1",
	"%xmm2",
	"%xmm3",
	"%xmm4",
	"%xmm5",
	"%xmm6",
	"%xmm7",
	"%xmm8",
	"%xmm9",
	"%xmm10",
	"%xmm11",
	"%xmm12",
	"%xmm13",
	"%xmm14",
	"%xmm15",	
	0 
};


static void dvm_free_operands(dvm_operand* oprs) {
	if (oprs)
		free(oprs);
}

//instruction 매치되는 index 를 리턴
static int instr_to_opcode(const char* instr) {
	for (int i = 0; dvm_opcode_map[i]; i++)
		if (strcmp(instr, dvm_opcode_map[i]) == 0)
			return i;

	return -1;
}

// token 에 해당하는 register 의 pointer 를 리턴
static int* get_regptr(const char* token, dvm_mem* mem) {
	for (int i = 0; dvm_register_map[i]; i++) {
		if (strcmp(token, dvm_register_map[i]) == 0)
			return &mem->registers[i].i32;
	}
	assert(0 && "invalid register");
	return NULL;
}

// 상수값 포인터를 반환
static int* get_const_val_ptr(dvm_prog* p, const int val) {
	/* check duplication */
	for (int i = 0; i < p->num_const; ++i) {
		if (*p->const_tab[i] == val)
			return p->const_tab[i];
	}

	/* extend constant table */
	p->const_tab = realloc(p->const_tab, sizeof(int*) * (p->num_const + 1));
	if (!p->const_tab) {
		assert(0 && "fail to alloc constant space");
		return 0;
	}

	/*마지막에 int 크기로 할당*/
	p->const_tab[p->num_const] = (int*)calloc(1, sizeof(int));

	/*value 저장*/
	*p->const_tab[p->num_const] = val;

	return p->const_tab[p->num_const++];
}

static int dvm_parse_global_section(dvm_ctx* vm) {
	gtoken token;
	token = dvm_lex_next();
	if (token != Tiden)
		assert(0 && "invalid token in .globl");

	/* 함수를 debug 정보에 등록하고, 해당 함수의 index 를 저장
	 .globl 섹션이 명령어 해석보다 먼저 실행되므로 첫번째 이후로는 1 을 더해 주어야 함.*/
#ifdef DVM_ENABLE_JIT
    if (vm->jit) dvm_jit_declare(vm, cur_tok->str);
#elif defined(DVM_ENABLE_LIGHTJIT)
    if (vm->lj) lj_declare(vm, cur_tok->str);
#endif
	pctx.cur_func = dvm_debug_add_func(vm->debug, pctx.cur_inst ? pctx.cur_inst + 1 : pctx.cur_inst, cur_tok->str);
	return pctx.cur_func;
}

static int dvm_parse_type_section() {
	// TODO : type section 처리
	return 0;
}

// type section
static int dvm_parse_size_section() {
	// 다른 섹션이 나올 때 까지 모든 토큰을 무시한다.
	gtoken token;
	int run = 1;

	token = dvm_lex_next();
	while (run) {
		switch (token) {
		case Tnl:
			run = 0;
			break;
		default:
			token = dvm_lex_next();
			break;
		}
	}

	return 0;
}

static void update_data_label(dvm_ctx* vm, const char* label, int value) {
	int* found = 0;
	// label value update
	found = dvm_htab_find_ptr(vm->prog->data_htab, label);
	if (!found) { // 없을 때
		dvm_htab_add(vm->prog->data_htab, label, value);
		found = dvm_htab_find_ptr(vm->prog->data_htab, label);
		if (!found)
			assert(0 && "data hash table failed.");
	}
	else
		*found = value;

	found = dvm_htab_find_ptr(vm->prog->data_htab, label);
	if (*found != value)
		assert(0 && "fail to store value in data table");

}

// 반환 heap offset
static void check_data_room(dvm_mem* m, int bytes)
{
    if (bytes < 0 || m->heap_offset > m->mem_space_size - bytes -
        dvm_mem_get_fheap_size(HEAP_KIND_32) - dvm_mem_get_fheap_size(HEAP_KIND_128) - 4096)
        die("program data exceeds VM capacity");
}

static int dvm_parse_directive(dvm_ctx* vm, const char* label) {
#ifdef DVM_ENABLE_LIGHTJIT
    int scalar = 0;
#endif
    int run = 1, start_offset, data_type = -1, str_len = 0, label_val = 0, negative = 1;
	dvm_mem* m = vm->mem;
	char bk_label[128], strbuf[512];
	gtoken token;

	strcpy(bk_label, label); // backup label name
	start_offset = m->heap_offset;

	// mem_space 에 데이터를 저장하고, 그 시작 pointer 를 반환
	token = dvm_lex_next();
	while (run) {
		// 하나의 label 아래에 여러개의 directive 가 올 수 있는데,
		// 이럴 경우 앞서 
		switch (token) {
		case Tdir: // data type
			if (!strcmp(".byte", cur_tok->str)) 
				data_type = 1;
			else if (!strcmp(".int", cur_tok->str))
				data_type = 2;
			else if (!strcmp(".quad", cur_tok->str))
				data_type = 3;
			else if (!strcmp(".ascii", cur_tok->str))
				data_type = 4;
			else
				data_type = -1;
			token = dvm_lex_next();
			break;
		case Tnum:
#ifdef DVM_ENABLE_LIGHTJIT
            if (data_type == 2 && m->heap_offset == start_offset) scalar = 1;
#endif
            check_data_room(m, data_type == 3 ? 8 : 4);
			if (data_type == 1 || data_type == 2) { 
				// .byte, .int
				// 1. heap 을 4byte 확장
				// 2. heap 에 값을 기록한다.
				// n byte 정렬 공식 size = (size + n-1) & -n
				// ex) 4 byte 정렬 : size = (size + 3) & -4
				*(int*)((uint8_t*)m->mem_space + m->heap_offset) = cur_tok->num * negative;
				m->heap_offset += 4;
			}
			else if (data_type == 3) {
				// .ascii
				*(int64_t*)((uint8_t*)m->mem_space + m->heap_offset) = cur_tok->num;
				m->heap_offset += 8;
			}
			update_data_label(vm, label, start_offset);
			token = dvm_lex_next();
			break;

		// .data section string 저장
		case Tstr:
			if (data_type != 4)
				assert(0 && "invalid data type");
			str_len = strlen(cur_tok->str);
            check_data_room(m, (str_len + 3) & -4);
			if (str_len >= sizeof strbuf) die("literal too long");
			strcpy(strbuf, cur_tok->str);
			dvm_trim_double_quote(strbuf);
			//replace_char(strbuf, '"', ' ');
			dvm_convert_strnr_to_nr(strbuf);
			//strcpy((char*)m->mem_space + m->heap_offset, cur_tok->str);
			//strcpy((char*)m->mem_space + m->heap_offset, trim(strbuf));
			strcpy((char*)m->mem_space + m->heap_offset, strbuf);
			m->heap_offset += (str_len + 3) & -4;

			update_data_label(vm, label, start_offset);
			token = dvm_lex_next();
			break;

		case Tiden:
            check_data_room(m, data_type == 3 ? 8 : 4);
			/*
			* 이곳에서 식별자로 들어오는 경우는 아래와 같이 label 이 지정된 경우이다.
			* label 주소를 저장하도록 한다.
			.data
			.balign 8
			AA.vtable:
				.int main+0
				.int AA.hello+0
			*/
			label_val = dvm_htab_find(vm->prog->data_htab, cur_tok->str);
			if (data_type == 1 || data_type == 2) { 
				// .byte, .int
				// 1. heap 을 4byte 확장
				// 2. heap 에 값을 기록한다.
				// n byte 정렬 공식 size = (size + n-1) & -n
				// ex) 4 byte 정렬 : size = (size + 3) & -4
				*(int*)((uint8_t*)m->mem_space + m->heap_offset) = label_val;
				m->heap_offset += 4;
			}
			else if (data_type == 3) {
				*(int64_t*)((uint8_t*)m->mem_space + m->heap_offset) = label_val;
				m->heap_offset += 8;
			}

			update_data_label(vm, label, start_offset);
			token = dvm_lex_next();
			break;

		case Tplus: // Tiden 처리후에 +0 처리
			/*
			AA.vtable:
				.int main+0       # 여기서 main 뒤에 +0 을 처리
				.int AA.hello+0
			*/
			token = dvm_lex_next();
			token = dvm_lex_next();
			break;
		case Tminus: // Tiden 처리후에 -0 처리
			/*
			.Lfp0:
				.int -1082130432
			*/
			negative = -1;
			token = dvm_lex_next();
			break;

		case Tnl:
			token = dvm_lex_next();
			break;
		case Tlbl:
		case Tsec:
			dvm_lex_set_thaed(Tsec);
			run = 0;
			break;
		default:
			run = 0;
			break;
		}
	}

	/* Versioned literal labels preserve old .ascii input, including address
     * zero. The writer pads every literal with at least one spare word. */
    if (!strncmp(bk_label, "ds1lit_", 7)) {
        if (!start_offset) {
            if (m->heap_offset < 8) die("missing literal padding");
            memmove((char*)m->mem_space + 4, m->mem_space, m->heap_offset - 4);
            memset(m->mem_space, 0, 4);
            start_offset = 4;
            update_data_label(vm, bk_label, start_offset);
        }
        dvm_text_literal(m, start_offset, m->heap_offset);
    }
#ifdef DVM_ENABLE_LIGHTJIT
    /* Only a single numeric .int defines a writable word. No relocations,
       string literals (including packed ones), or vtables. */
    if (vm->lj && scalar && !(start_offset & 3) && m->heap_offset == start_offset + 4 &&
        strncmp(bk_label,"ds1lit_",7) && !strstr(bk_label,".vtable") &&
        vm->lj->global_count < LJ_GLOBALS) {
        unsigned id = vm->lj->global_count++;
        vm->lj->globals[id].symbol = dvm_htab_find_ptr(vm->prog->data_htab,bk_label);
        vm->lj->globals[id].offset = start_offset;
    }
#endif
    return start_offset;
}

// .data section 처리
static int dvm_parse_data_section(dvm_ctx* vm) {
	int run = 1;
	int data_start_offset;
	gtoken token;
	char buf_label[NString];

	token = dvm_lex_next();
	while(run) { 
		switch (token) {
		case Tdir: // directive
		case Tnl: // newline
		case Tnum: // number
			/*
			label 이전에 오는 directive 는 무시.
			대표적으로 '.balign 8' 같은 것들.
			원래 label 이 없으면 메모리에 접근 할 수가 없다...
			*/
			token = dvm_lex_next();
			break;

		case Tlbl: // label
			strcpy(buf_label, cur_tok->str);
			data_start_offset = dvm_parse_directive(vm, buf_label);
			token = dvm_lex_peek();
			break;

		default:
			run = 0;
			break;
		}
	}

	return token;
}

// .section 처리
static int dvm_parse_section(dvm_ctx* vm) {
	int run = 1;
	int data_start_offset;
	gtoken token;
	char buf_label[NString];

	token = dvm_lex_next();
	while (run) {
		switch (token) {
		case Tdir: // directive
			if (!strcmp(cur_tok->str, ".end")) {
				run = 0;
				token = dvm_lex_next();
			}
			else
				token = dvm_lex_next();
			break;

		case Tnl: // newline
		case Tnum: // number
			/*
			label 이전에 오는 directive 는 무시.
			대표적으로 '.balign 8' 같은 것들.
			원래 label 이 없으면 메모리에 접근 할 수가 없다...
			*/
			
			token = dvm_lex_next();
			break;

		case Tlbl: // label
			strcpy(buf_label, cur_tok->str);
			data_start_offset = dvm_parse_directive(vm, buf_label);
			token = dvm_lex_peek();
			break;

		default:
			run = 0;
			break;
		}
	}

	return token;
}

static int dvm_ignore_line()
{
	// EOF 가 나올 때까지 무시한다.
	gtoken token;
	int run = 1;

	token = dvm_lex_next();
	while (run) {
		switch (token) {
		case Teof:
			run = 0;
			break;
		case Tnl:
			run = 0;
			break;
		default:
			token = dvm_lex_next();
			break;
		}
	}
	return 0;
}


static int dvm_parse_sections(dvm_ctx* vm) {
	if (strcmp(cur_tok->str, ".text") == 0) {
		pctx.cur_section = 0;
	}
	else if (strcmp(cur_tok->str, ".globl") == 0) {
		pctx.cur_section = 1;
		dvm_parse_global_section(vm);
		return 0;
	}
	else if (strcmp(cur_tok->str, ".type") == 0) {
		pctx.cur_section = 2;
#ifdef DVM_EMBEDDED
        return dvm_ignore_line();
#else
        return dvm_parse_type_section();
#endif
	}
	else if (strcmp(cur_tok->str, ".size") == 0) {
		pctx.cur_section = 3;
		return dvm_parse_size_section();
	}
	else if (strcmp(cur_tok->str, ".data") == 0) {
		pctx.cur_section = 4;
		return dvm_parse_data_section(vm);
	}
	else if (strcmp(cur_tok->str, ".section") == 0) {
		pctx.cur_section = 5;
		return dvm_parse_section(vm);
	}
	else if (strcmp(cur_tok->str, ".balign") == 0) {
		pctx.cur_section = 6;
		return dvm_ignore_line();
	}
	else
		assert(0 && "invalid section");

	return 0;
}

// printf.vsif 같이 mangled 된 이름의 경우 앞부분만 취한다.
static int extract_original_func_name(char* out_orign_funcname, char* in_mangled_funcname) {
	char delimiter = '.'; // 기준이 되는 문자

	// 문자열에서 '.'의 위치 검색
	char* dotPosition = strchr(in_mangled_funcname, delimiter);

	// '.'을 찾았을 때
	if (dotPosition != NULL) {
		// '.' 이전의 문자열 길이 계산
		size_t length = dotPosition - in_mangled_funcname;

		// 추출된 부분 문자열 생성
		if (length >= 256) die("function name too long");
		strncpy(out_orign_funcname, in_mangled_funcname, length);
		out_orign_funcname[length] = '\0'; // 문자열 끝을 나타내는 널 문자 추가
		return 0;
	}

	return 1;
}

// 입력된 문자열이 외부 함수명인지 체크하고, 외부 함수명이면 index 를 반환
static int check_ext_func(char* funcname) {
	char origin_funcname[256];

	//for (int i = 0; dvm_ext_func_map[i]; i++) {
	for (int i = 0; i < MAX_FFI; i++) {
		if (!dvm_ext_func_map[i])
			continue;

		if (extract_original_func_name(origin_funcname, funcname) == 0) {
			// 입력된 문자열이 mangled 된 형식일 때
			if (!strcmp(origin_funcname, dvm_ext_func_map[i]))
				return i;
		}
		else {
			// '.' 으로 분리되지 않는 일반 문자열 일때
			if (!strcmp(funcname, dvm_ext_func_map[i]))
				return i;
		}
	}
	return -1;
}

/*
* return 
*  -1 : 오류
*  0 : reg => reg
*  1 : reg => mem
*  2 : mem => reg
*  4 : mem => mem
* 
*  명령어가 call 일 때
*  internal func : 0 (reg) 반환
*  external func : 2 (mem) 반환
*/
static int dvm_parse_operand(dvm_ctx* vm) {
	int oprcnt = 0, is_memref = 0, last_lex_pos = 0, 
		ext_func_idx, // external function index
		run = 1,
		sign = 1;
	int* found = 0;

	gtoken token;
	tok_val last_tokval, iden_tokval;

	dvm_prog* p = vm->prog;
	dvm_operand* tmp_opr = calloc(MAX_ARGS, sizeof(dvm_operand));
	if (!tmp_opr)
		return -1;

	memset(&last_tokval, 0, sizeof(tok_val));
	memset(&iden_tokval, 0, sizeof(tok_val));
	token = dvm_lex_next();

	/* TODO : while 문을 사용하지 않고, if문 으로 종류대로 생성하도록 변경 */
	while (run) {
		switch (token) {
		case Tlparen: // ( : 메모리 참조 시작
			is_memref = 1;
			tmp_opr[oprcnt].is_memref_or_dbgcol = 1;
			token = dvm_lex_next();
			break;
		case Trparen: // ) : 메모리 참조 끝
			is_memref = 0;
			token = dvm_lex_next();
			break;

		case Tnum: 
			// operand 처리 할 때 나오는 숫자 처리
			// -4(%eax, %ecx, 8) 에서 나오는 숫자 처리
			last_tokval = *cur_tok;
			// 선견 토큰을 얻는다.
			token = dvm_lex_next(); 
			if (token == Tlparen) // (
				tmp_opr[oprcnt].disp_or_dbgline = last_tokval.num * sign;
			else if (token == Trparen) // )
				tmp_opr[oprcnt].scale_or_dbgfid = last_tokval.num * sign;
			else
				assert(0 && "invalid number");
			sign = 1;
			break;

		case Tconst:
			/*6. Constant 일 경우, constant table 의 포인터 연결*/
			ORIGIN(IMM);
            tmp_opr[oprcnt].base = get_const_val_ptr(p, cur_tok->num);
			token = dvm_lex_next();
			break;

		case Treg:
            if (!tmp_opr[oprcnt].base) ORIGIN(REG);
			if (is_memref) {	
				// mem 참조일 경우, base, index 을 설정
				if (!tmp_opr[oprcnt].base) {
					tmp_opr[oprcnt].base = get_regptr(cur_tok->str, vm->mem);
				}
				else if (!tmp_opr[oprcnt].index) {
					tmp_opr[oprcnt].index = get_regptr(cur_tok->str, vm->mem);
				}
			}
			else // 단순 reg 일 경우
				tmp_opr[oprcnt].base = get_regptr(cur_tok->str, vm->mem);
			token = dvm_lex_next();
			break;

		case Tcomma:
			/* ',' 일 경우 mem ref 문장안일 경우와 operand 처리일 경우로 나눌 수
			있는데, operand 처리일 경우에믄 oprcnt 를 증가 시켜 준다. */
			if (!is_memref) {
				if (++oprcnt >= MAX_ARGS) die("too many operands");
			}
			token = dvm_lex_next();
			break;

		case Tiden: 
			// operand 에서 identifier 가 나오는 것은 .data 전역 변수/상수 참조로 간주한다.
			// operand.base 에 data htable 의 value ptr 연결
			// gval 은 (gval) 과 동일한 표현으로 간주. 나중에 문제 생기면 그 때 생각해 보자.
			found = dvm_htab_find_ptr(p->data_htab, cur_tok->str);
			if (!found) {
				/*나중에 .data section parsing 에서 제대로 된 값을 채우도록 한다.*/
				dvm_htab_add(p->data_htab, cur_tok->str, 0); /* set place holder */
				found = dvm_htab_find_ptr(p->data_htab, cur_tok->str);
				if (!found)
					assert(0 && "data hash table failed.");
			}
			ORIGIN(SYMBOL);
            tmp_opr[oprcnt].base = found;

			// TODO : call 명령어에서 vtable 을 간접 호출하는 조건이 엉성하다. 고민해서 더 엄격한 방법으로 변경 할 것.
			if (strstr(cur_tok->str, ".vtable") != 0 &&
				pctx.cur_opcode == 23) // call 명령어에 .vtable 일 경우만
				tmp_opr[oprcnt].is_memref_or_dbgcol = 1;
			// TODO : 명령어에 따라서 label 이 regster or memory 를 의미하는바가 다를 때가 있다.
			// 일관된 규칙을 찾아서 아래의 지저분한 코드를 없애도록 하자.
			else if (
				pctx.cur_opcode == 22 || // jmp
				pctx.cur_opcode == 23 || // call
				pctx.cur_opcode == 25 || // je
				pctx.cur_opcode == 26 || // jne
				pctx.cur_opcode == 27 || // jg
				pctx.cur_opcode == 28 || // jge
				pctx.cur_opcode == 29 || // jl
				pctx.cur_opcode == 30 || // jle
				pctx.cur_opcode == 34 || // jz
				pctx.cur_opcode == 35 || // jnz
				pctx.cur_opcode == 43 || // jbe
				pctx.cur_opcode == 44 || // jb
				pctx.cur_opcode == 45 || // jae
				pctx.cur_opcode == 46    // ja
				) 
				tmp_opr[oprcnt].is_memref_or_dbgcol = 0;
			else
				tmp_opr[oprcnt].is_memref_or_dbgcol = 1;

			// 'call AA.vtable+4' 형태의 operand 처리
			iden_tokval = *cur_tok;

			// 만약 identifier 가 외부 함수명인 경우, 외부함수 index 를 연결한다.
			ext_func_idx = vm->async_program && !strcmp(cur_tok->str, "da_v1")
                ? DA_FFI_SLOT : check_ext_func(cur_tok->str);
			if (pctx.cur_opcode == 23 && ext_func_idx >= 0) {
				ORIGIN(EXTERNAL);
                tmp_opr[oprcnt].base = get_const_val_ptr(p, ext_func_idx);
				// 외부함수 호출 설정 0x417
				tmp_opr[oprcnt].is_memref_or_dbgcol = 1;
				tmp_opr[1].is_memref_or_dbgcol = 1;
			}
			
			token = dvm_lex_next();
			break;

		case Tplus:
			token = dvm_lex_next();
			if (token == Tnum && iden_tokval.str) {
				// 'call AA.vtable+4' 형태의 operand 처리
				tmp_opr[oprcnt].disp_or_dbgline = cur_tok->num;
				token = dvm_lex_next();
			}
			else
				sign = 1;
			break;

		case Tminus:
			token = dvm_lex_next();
			sign = -1;
			break;

		default:
			run = 0;
			break;
		}
	}

	// dvm_run() 에서 null 참조를 피하기 위하여 빈 포인터에 null reg를 등록해 준다.
	for (int i = 0; i < 2; i++)	{
		if (!tmp_opr[i].base)
			tmp_opr[i].base = &vm->mem->nullreg.i32;
		if (!tmp_opr[i].index)
			tmp_opr[i].index = &vm->mem->nullreg.i32;
	}

	// operand memory 할당
	void* newptr = realloc(vm->prog->operands, sizeof(dvm_operand*)*(vm->prog->num_instr));
	if (newptr != 0) {
		vm->prog->operands = (dvm_operand**)newptr;
		vm->prog->operands[vm->prog->num_instr - 1] = tmp_opr;
	}
	else { // 메모리 할당 실패
		dvm_free_operands(tmp_opr);
		assert(0 && "fail to allocate operand");
		return -1;
	}

	/*
	* return 값
	-1 : 오류
	 0 : reg => reg
	 1 : reg => mem
	 2 : mem => reg
	 3 : mem => mem
	 */
	if (tmp_opr[0].is_memref_or_dbgcol == 0 && tmp_opr[1].is_memref_or_dbgcol == 0)
		return 0;
	else if (tmp_opr[0].is_memref_or_dbgcol == 0 && tmp_opr[1].is_memref_or_dbgcol == 1)
		return 1;
	else if (tmp_opr[0].is_memref_or_dbgcol == 1 && tmp_opr[1].is_memref_or_dbgcol == 0)
		return 2;
	else if (tmp_opr[0].is_memref_or_dbgcol == 1 && tmp_opr[1].is_memref_or_dbgcol == 1)
		return 4;

	return -1;
}

static int dvm_parse_debug(dvm_ctx* vm) {
	gtoken token = Txxx;
	int run = 1;
	if (strcmp(cur_tok->str, ".file") == 0) {
		/* .file 디렉티브에서 파일 디버그 정보 추출
			ex) .file 1 "hello.dum" */
		int debug_file_index = 0;

		/* debug file index 수집 */
		token = dvm_lex_next();
		if (token != Tnum)
			assert(0 && "invalid .file index");
		debug_file_index = cur_tok->num;
		
		/* debug file name 수집 */
		token = dvm_lex_next();
		if (token != Tstr)
			assert(0 && "invalid .file file name");
		dvm_debug_add_file(vm->debug, debug_file_index, cur_tok->str);
		return 0;
	}
	else if (strcmp(cur_tok->str, ".loc") == 0) {
		/* .loc 디렉티브에서 위치 디버그 정보 추출
			ex) .loc 2 21 13 */
		int opcode = 0;
		dvm_prog* p = vm->prog;
		void* newinst = 0;
		dvm_operand* tmp_opr = 0;

		int debug_file_index = 0;
		int debug_line = 0;
		int debug_col = 0;

		// file index
		token = dvm_lex_next();
		if (token != Tnum)
			assert(0 && "invalid .loc file index");
		debug_file_index = cur_tok->num;

		// line
		token = dvm_lex_next();
		if (token != Tnum)
			assert(0 && "invalid .loc line");
		debug_line = cur_tok->num;

		// col
		token = dvm_lex_next();
		if (token != Tnum)
			assert(0 && "invalid .loc column");
		debug_col = cur_tok->num;

		// TODO : dvm_parse_operand() 과의 중복코드 리팩토링 하기
		// opcode 생성
		opcode = instr_to_opcode("loc");
		if (opcode < 0)
			assert(0 && "invalid opcode");
		p->num_instr++;
		newinst = realloc(p->instr, sizeof(int) * (p->num_instr));
		if (!newinst)
			assert(0 && "fail to alloc inst space");
		p->instr = newinst;
		p->instr[p->num_instr - 1] = opcode;

		/*operand 생성 및 값 할당*/
		tmp_opr = calloc(MAX_ARGS, sizeof(dvm_operand));
		if (!tmp_opr)
			assert(0 && "fail to alloc loc operand");
		tmp_opr[0].scale_or_dbgfid = debug_file_index; /*debug file index */
		tmp_opr[0].disp_or_dbgline = debug_line; /*debug line*/
		tmp_opr[0].is_memref_or_dbgcol = debug_col; /*debug col*/
		tmp_opr[1].scale_or_dbgfid = pctx.cur_func; /* 현재 함수 index */

		/*dvm_run() 에서 null 참조를 피하기 위하여 빈 포인터에 null reg를 등록해 준다.*/
		for (int i = 0; i < 2; i++) {
			if (!tmp_opr[i].base)
				tmp_opr[i].base = &vm->mem->nullreg.i32;
			if (!tmp_opr[i].index)
				tmp_opr[i].index = &vm->mem->nullreg.i32;
		}

		/*operand memory 할당*/
		void* newptr = realloc(vm->prog->operands, sizeof(dvm_operand*) * (vm->prog->num_instr));
		if (newptr != 0) {
			vm->prog->operands = (dvm_operand**)newptr;
			vm->prog->operands[vm->prog->num_instr - 1] = tmp_opr;
		}
		else { // 메모리 할당 실패
			dvm_free_operands(tmp_opr);
			assert(0 && "fail to allocate operand");
			return -1;
		}

		return 1;
	}
	else
		assert(0 && "invalid debug directive");

	
	return -1;
}


int dvm_parse_program(dvm_ctx* vm)
{
	gtoken token = Txxx;
	dvm_prog* p = vm->prog;
	int label_found = -1, opcode, opcode_mem_option;
	char buf[128];
	void* newinst = 0;

	/*initialize*/
	p->num_instr = 0;
#if defined(DVM_EMBEDDED) || defined(DVM_ENABLE_JIT)
    memset(&pctx, 0, sizeof pctx);
#endif

	token = dvm_lex_next();
	while(token != Txxx && token != Teof)
	{
		switch (token)
		{
		case Tinst:
			/*parse instruction*/
			opcode = instr_to_opcode(cur_tok->str);
			if ( opcode < 0)
				assert(0 && "invalid opcode");
			p->num_instr++;
			newinst = realloc(p->instr, sizeof(int) * (p->num_instr));
			if (!newinst)
				assert(0 && "fail to alloc inst space");
			p->instr = newinst;
			p->instr[p->num_instr - 1] = opcode;
			
			/* parser_context 에 값 저장 */
			pctx.cur_opcode = opcode;
			pctx.cur_inst = p->num_instr - 1;

			/* parse operand */
			opcode_mem_option = dvm_parse_operand(vm);
			if (opcode_mem_option >= 0) {
				opcode |= opcode_mem_option << 8;
				p->instr[p->num_instr - 1] = opcode;
			}

			token = dvm_lex_next(); /*operand parsing 후 다음 토큰*/
			break;

		case Tsec: /*section*/
			if (dvm_parse_sections(vm) != Teof)
				token = dvm_lex_peek();
			dvm_lex_set_thaed(Txxx); /*Bug #1479 첫번째 이후의 전역 변수를 제대로 parsing 하지 못하는 버그 수정*/
			break;

		case Tlbl: /*label*/
#ifdef DVM_ENABLE_JIT
            if (vm->jit) dvm_jit_label(vm, cur_tok->str, p->num_instr);
#endif
			strcpy(buf, cur_tok->str);
			label_found = dvm_htab_find(p->data_htab, buf);
			// label 이 이미 존재하는지 검사
			if (label_found < 0) {
				// new label
				/* key : label, value : ip */
				dvm_htab_add(p->data_htab, cur_tok->str, p->num_instr);
			}
			else {
				// exists label 
				int* vptr = dvm_htab_find_ptr(p->data_htab, buf);
				*vptr = p->num_instr;
			}
#ifdef DVM_ENABLE_LIGHTJIT
            if (vm->lj) lj_label(vm, buf);
#endif

			/*
			if (strcmp(buf, "main") == 0)
				p->start = p->num_instr;
			*/
			/* main. 으로 시작하는 함수명은 main 함수로 인식한다. */
			if (strncmp(buf, "main.", strlen("main.")) == 0)
				p->start = p->num_instr;

			token = dvm_lex_next();
			break;

		case Tdbg: // debug .file .loc 처리
			dvm_parse_debug(vm);
			token = dvm_lex_next();
			break;
		
		case Tiden:
#ifdef DVM_EMBEDDED
            dvm_trap("unknown instruction");
#endif
            if (verbose)
				printf("id : %s \n", cur_tok->str);
			token = dvm_lex_next();
			break;

		default:
			token = dvm_lex_next();
			break;
		}
	}

	// 마지막에 도달하면 자동으로 종료하도록 마지막 명령어는 halt 로 설정
	p->num_instr++;
	newinst = realloc(p->instr, sizeof(int) * (p->num_instr));
	if (!newinst)
		assert(0 && "fail to alloc instruction space");
	p->instr = newinst;
	p->instr[p->num_instr-1] = -0x1;
#ifdef DVM_ENABLE_LIGHTJIT
    if (vm->lj) lj_finish(vm);
#endif

	return 0;
}
