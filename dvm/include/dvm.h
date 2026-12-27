#ifndef DVM_H_
#define DVM_H_

#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <stdint.h>
#include <stddef.h>
#include <assert.h>
#include <stdarg.h>
#ifdef DVM_EMBEDDED
#include "guard.h"
#endif

/* dvm_htab.h */
#define KEY_LENGTH 64
#define HTAB_SIZE 4096

/* dvm_lexer.h */
// MAX_ARGS 는 Operand 의 최대 개수
#define MAX_ARGS 2
#define MAX_TOKENS 4

/* dvm_memory.h */
#define MAX_MEMORY_SIZE (1 * 512 * 1024) /* 256k */

/* dvm_stack.h */
//#define MAX_STACK_SIZE (1 * 16 * 1024) /* 16k */

/* dvm_parser.h */
#define TOK_INCLUDE "%include"
#define TOK_DEFINE "%define"

#define die(...) dvm_die_(__FILE__, __VA_ARGS__)

/* 주소 크기 32BIT : 4, 64BIT : 8 */
#define ADDR_SIZE			4

/* 환형큐 크기 */
#define CQUEUE_SIZE			512

/* 꽉찬 배열 크기*/
#define DENSE_ARRAY			512

/* int 스택 크기 */
#define INT_STACK			512

/* 디버그 관련 */
#define MAX_BREAK_POINT		128

#define DEBUG_RUN_NORMAL	0
#define DEBUG_RUN_STEP_INTO 1
#define DEBUG_RUN_STEP_OVER 2

typedef unsigned long ulong;
typedef unsigned int uint;

typedef struct	tok_val				tok_val;
/* 자료구조들 */
typedef struct	cqueue				cqueue;
typedef struct	istack				istack;
typedef struct	darray				darray;
/* dvm 운영 데이터 객체 */
typedef struct	dvm_htab_node		dvm_htab_node;
typedef struct	dvm_htab_ctx		dvm_htab_ctx;
typedef struct	dvm_operand		dvm_operand;
typedef struct	dvm_lexer_ctx		dvm_lexer_ctx;
typedef union	dvm_reg_u			dvm_reg_u;
typedef struct	dvm_mem			dvm_mem;
typedef struct	dvm_prog			dvm_prog;
typedef struct	dvm_debug_func_info dvm_debug_func_info;
typedef struct	dvm_debug_loc_info dvm_debug_loc_info;
typedef struct	dvm_debug			dvm_debug;
typedef struct	dvm_ctx			dvm_ctx;

extern int verbose;
extern const char* dvm_opcode_map[];
extern const char* dvm_register_map[];

extern tok_val* cur_tok;

enum {
	NString = 72,
	TMask = 16383,	/* for temps hash */
	BMask = 8191,	/* for blocks hash */
	K = 9583425,	/* found using tools/lexh.c */
	M = 20,
	NInst = 49, // 명령어 개수
	NReg = 33, // 레지스터 개수
};

enum REG
{
	EAX,	// 0
	EBX,	// 1
	ECX,	// 2
	EDX,	// 3
	ESI,	// 4
	EDI,	// 5
	ESP,	// 6
	EBP,	// 7
	EIP,	// 8
	R08,	// 9
	R09,	// 10
	R10,	// 11
	R11,	// 12
	R12,	// 13
	R13,	// 14
	R14,	// 15
	R15,	// 16
	XMM0,	// 17 /* sse */
	XMM1,	// 18
	XMM2,	// 19
	XMM3,	// 20
	XMM4,	// 21
	XMM5,	// 22
	XMM6,	// 23
	XMM7,	// 24
	XMM8,	// 25
	XMM9,	// 26
	XMM10,	// 27
	XMM11,	// 28
	XMM12,	// 29
	XMM13,	// 30
	XMM14,	// 31
	XMM15,	// 32
};

typedef enum gtoken {
	Txxx = 0,
	/* aliases */
	Tstart = NInst + NReg + 1,
	Tlparen,	// (
	Trparen,	// )
	Tplus,		// +
	Tminus,		// -
	Tcomma,		// ,
	Tocomm,		// # : one line comment
	Tlcomm,		// /* multi line comment open
	Trcomm,		// */ multi line comment close
	Tinst,		// instruction
	Tsec,		// ex) .text, .globl, .type, .size, .data : section
	Tdir,		// ex) .byte, .int, .quad, .ascii : directive
	Tdbg,		// ex) .file, .loc
	Tlbl,		// ex) 'xxx:' label
	Tconst,		// ex) $1, $99
	Tstr,		// ex) "hello world\n" : string
	Treg,		// ex) %eax, %ebx : register
	Ttype,		// ex) @function
	Tnum,		// ex) 1, 2, -99, +5
	Tiden,		// ex) glo1 : identifier
	Tnl,		// \n : new line
	Teof,		// file 끝
	Ntok
} gtoken;

struct tok_val {
	char		chr;
	double		fltd;
	float		flts;
	int64_t		num;
	char*		str;
};

/* 환형큐  */
struct cqueue {
	int32_t items[CQUEUE_SIZE];
	int32_t front, rear;
};

/* int 스택 */
struct istack {
	int items[INT_STACK];
	int top;
};

/* 꽉찬 배열(dense array)  */
/*  배열인데, 중간에 빈틈이 생기면 맨 뒤의 값을 빈틈으로 이동시켜서 채우는 배열.
	배열 인덱스가 고정되지 않기 때문에, 배열 인덱스를 저장하여 참조하면 안됨. */
struct darray {
	int32_t items[DENSE_ARRAY];
	int32_t size;
};

/* hash table node */ 
struct dvm_htab_node {
	char*		key;
	int			value;
	void*		valptr; // value 로 int 이외의 값을 저장 할 때
	dvm_htab_node*	next;
};

/* hash table context */
struct dvm_htab_ctx {
	unsigned int	num_nodes;
	unsigned int	size;
	dvm_htab_node** nodes;
};

/*
 * operand 표현
ex) -4(%eax, %ecx, 8) => %eax + %ecx*8 + (-4)
	-4 : displacement
	%eax : base
	%ecx : index
	8 : scale

	참고: 디버그 명령어 loc 의 operand 로 쓰일 때는 아래와 같은 의미로 쓰인다.
		- scale : .file id or function id
		- disp : line num
		- is_memref : col num
*/
struct dvm_operand {
	int*		base;
	int*		index;
	int			scale_or_dbgfid;
	int			disp_or_dbgline;
	int			is_memref_or_dbgcol;
};

struct dvm_prog {
	int			start; /* main: location */
	int			data; /* .data section location */

	int			num_instr;
	int*		instr;
	dvm_operand** operands;

	int**		const_tab; /* constant table */
	int			num_const;

	// key : define name, value : define value
	dvm_htab_ctx* defines;
	// key : label,       value : inst position
	//dvm_htab_ctx* label_htab; // label_htab 은 삭제해야 할듯...
	// 
	// key : global name, value : label offset
	//dvm_htab_ctx* globl_htab; // TODO : globl_htab 은 삭제해야 할듯...
	// key : data name,   value : offset
	dvm_htab_ctx* data_htab;
};

// 32bit 자료형
union dvm_reg_u {
	int32_t		i32;
	int32_t*	i32_ptr;
	float		f32;

	union {
		int16_t h;
		int16_t l;
	} i16;
};

typedef struct {
    unsigned long long alloc, released, live, peak, copied, invalid;
} dvm_string_stats;

struct dvm_mem {
	/*
	 *	Similar to x86 FLAGS register
	 *
	 *	0x1	EQUAL
	 *	0x2	GREATER
	 *
	 */
	int			FLAGS;
	int			remainder;

	/*
	* mem_space
	+-------------------+ 0x0
	| .data section     |
	|      ...          |
	+-------------------+
	| heap              |
	|      ...          |
	+-------------------+
	|					|
	| stack top         |
	|      ...          |
	| stack bottom      |
	+-------------------+  0x100000000
	heap 은 메모리 주소가 커지는 방향으로 할당되고,
	stack 은 주소가 작아지는 방향으로 할당된다.
	*/
	// stack, heap memory 
	int			heap_offset; // heap 시작 offset. 1byte 단위. 정렬은 4byte
	void*		mem_space;
	// total memory size
	int			mem_space_size;
	// arc 적용 여부
	int			arc;

	dvm_reg_u*	registers; // 물리 레지스터
	dvm_reg_u	nullreg;
	struct dvm_arc_state* arc_state;
    struct dvm_strings* strings;
    struct dvm_types* types;
};

/* 함수 정보 */
struct dvm_debug_func_info {
	int			func_start_inst_ptr; /* 함수의 시작 명령어 위치 */
	char*		func_name;
};

/* loc 명령어 저장 정보 */
struct dvm_debug_loc_info {
	int			file_id;
	int			line;
	int			col;
	int			func_id;
};

/* 디버그 정보 관리 */
struct dvm_debug {
	int			num_file;
	char**		filenames; /* file id 가 1 부터 시작하기 때문에 filenames[0] 은 NULL 로 비워둠*/

	int			num_func;
	dvm_debug_func_info* funcs;

	int			num_break_point;
	dvm_debug_loc_info* break_points[MAX_BREAK_POINT];

	istack*		call_stack; /* 함수의 시작 명령어 주소 */
};

/* vm context */
#if defined(DVM_ENABLE_LIGHTJIT) && defined(DVM_ENABLE_JIT)
#error Select only one DVM JIT
#endif
struct dvm_ctx {
#ifdef DVM_ENABLE_LIGHTJIT
    struct lj_state *lj;
    const char *lj_disabled;
    int lj_arc;
#endif
#ifdef DVM_ENABLE_JIT
    struct dvm_jit_runtime *jit;
#endif
    struct da_pool *tasks;
    int async_program;
    uint64_t remaining;
    uint32_t step_task;
	dvm_prog*	prog;
	dvm_mem*	mem;
	dvm_debug*	debug;
};

/* tvm_file.c */
FILE*	dvm_fopen(const char* filename, const char* extension, const char* mode);
int		dvm_fcopy(char* dest, size_t size, FILE* src);/* Copy the contents of a file from file handle "src" to char array "dest" */
int		dvm_flength(FILE* f);/* Get the length of a file in bytes (including EOF character) */

/* tvm_htab.c : 해시 테이블 */
dvm_htab_ctx* dvm_htab_create();
void	dvm_htab_destroy(dvm_htab_ctx* htab);
int		dvm_htab_add(dvm_htab_ctx* htab, const char* key, int value);
int		dvm_htab_add_ref(dvm_htab_ctx* htab, const char* key, const void* valptr, int len);
int		dvm_htab_find(dvm_htab_ctx* htab, const char* key);
int*	dvm_htab_find_ptr(dvm_htab_ctx* htab, const char* key); 
char*	dvm_htab_find_ref(dvm_htab_ctx* htab, const char* key);

/* tvm_memory.c */
/* Data is borrowed. Copy returns one owned reference in this VM. */
int dvm_read_header(dvm_ctx*, char*, int*);
void dvm_load_types(dvm_mem* mem, char* source, int* length);
void dvm_set_type(dvm_mem* mem, int addr, int id);
int dvm_actual_type(dvm_mem* mem, int addr, int site);
int dvm_type_name(dvm_mem* mem, int id);
int dvm_is_type(dvm_mem* mem, int addr, int target);
const char* dvm_string_data(dvm_mem* mem, int addr);
int dvm_string_copy(dvm_mem* mem, const char* bytes, size_t count);
void dvm_string_retain(dvm_mem* mem, int addr);
void dvm_string_release(dvm_mem* mem, int addr);
dvm_mem* dvm_mem_create(size_t size);
void	dvm_mem_destroy(dvm_mem* mem);
void	dvm_stack_create(dvm_mem* mem);

void	dvm_mem_set_inst_ptr(dvm_mem* mem, int inst_ptr);
int		dvm_mem_get_inst_ptr(dvm_mem* mem);
/* vm intrinsic functions */
#define HEAP_KIND_32 0
#define HEAP_KIND_128 1
void	dvm_mem_init_fheap();
void	dvm_mem_set_fheap(int heap_kind, uint8_t* heap_start);
int		dvm_mem_get_fheap_size(int heap_kind);
int		dvm_mem_vmalloc(dvm_ctx* vm, int data_size, int vt_num);/* data_size: 할당 크기, vt_num : vtable 의 개수 */
void	dvm_mem_vmfree(dvm_ctx* vm, int offset);

/* ARC references use the canonical object header, including interface views. */
uint32_t dvm_arc_header(dvm_mem* mem, int offset);
void	dvm_arc_setref(dvm_mem* mem, int offset);
void	dvm_arc_incref(dvm_mem* mem, int offset);
void	dvm_arc_decref(dvm_mem* mem, int offset);
void	dvm_arc_pin(dvm_mem* mem, int offset);
void	dvm_arc_unpin(dvm_mem* mem, int offset);
int		dvm_arc_delete(dvm_mem* mem, int offset);
void	dvm_arc_array(dvm_mem* mem, int offset, int slots);
void	dvm_arc_reg_deadmem(dvm_mem* mem);
int		dvm_arc_deadmem(dvm_mem* mem);


/* tvm_preprocessor.c */
int		dvm_preprocess(char** src, int* src_len, struct dvm_htab_ctx* defines);

/* dvm_lexer.c */
void	dvm_lex_init(char* src, char* path);
int		dvm_lex_peek();
int		dvm_lex_next();
int		dvm_lex_nextnl();
void	dvm_lex_set_thaed(int t);
int		dvm_lex_lookahead(); // token consume 없이 다음 토큰 반환
void	dvm_lex_expect(int t);
void	dvm_lex_test();


/* dvm_parser.c */
int		dvm_parse_program(dvm_ctx* vm);

/* tvm_program.c */
/* Create and initialize an empty program object */
dvm_prog* dvm_prog_create();
void	dvm_prog_destroy(dvm_prog* p);

/* dvm_ffi.c */
void	call_external_func(dvm_ctx* vm, int idx);

/* dvm_debug.c */
dvm_debug* dvm_debug_create();
void	dvm_debug_init(dvm_debug* gd);
void	dvm_debug_add_file(dvm_debug* gd, int file_id, const char* filename);
const char* dvm_debug_get_file(dvm_debug* gd, int file_id); /* id 로 파일 이름 검색 */
int		dvm_debug_get_file_id(dvm_debug* gd, const char* filename); /* 파일 이름으로 id 검색 */
int		dvm_debug_add_func(dvm_debug* gd, int inst_ptr, const char* funcname); /* 디버그 함수 정보 추가. 할당된 함수의 id 반환 */
dvm_debug_func_info* dvm_debug_get_func_info(dvm_debug* gd, int func_id); /* 함수 id 로 함수 정보 반환 */
int		dvm_debug_get_func_id(dvm_debug* gd, int func_start_inst); /* 함수 시작 명령어 주소로 함수 id 반환 */
void	dvm_debug_add_break_point(dvm_debug* gd, int file_id, int line);
int		dvm_debug_remove_break_point(dvm_debug* gd, int file_id, int line);
int		dvm_debug_is_break_point(dvm_debug* gd, int file_id, int line); /* break point 가 존재 하는지 검사*/
void	dvm_debug_destroy(dvm_debug* gd);

/*tvm.c*/
//#ifdef DVM
//extern "C"	void	dvm_stack_reset(dvm_mem* mem);
///* Initialize our stack by setting the base pointer and stack pointer */
//extern "C"	dvm_ctx* dvm_vm_create(int arc);
//extern "C"	void	dvm_vm_destroy(dvm_ctx* vm);
////int dvm_vm_interpret(dvm_ctx* vm, char* filename);
//extern "C"	int		dvm_interpret(dvm_ctx* vm, char* filename);
//extern "C"	void	dvm_run(dvm_ctx* vm);
//extern "C"	int		dvm_debug_run(dvm_ctx * vm, dvm_debug_loc_info * out_loc_info);
//#else
/* Initialize our stack by setting the base pointer and stack pointer */

dvm_ctx* dvm_vm_create(int arc, int debug);
void	dvm_reset_stack(dvm_ctx* vm);
void	dvm_vm_destroy(dvm_ctx* vm);
//int	dvm_vm_interpret(dvm_ctx* vm, char* filename);
int		dvm_interpret(dvm_ctx* vm, char* filename);
void	dvm_run(dvm_ctx* vm);
/*
run_option 에 따라서 실행 멈춤 조건이 달라진다.
	- DEBUG_RUN_NORMAL : break point 에서 멈춤
	- DEBUG_RUN_STEP_INTO : 무조건 다음 loc 를 만나면 멈춤
	- DEBUG_RUN_STEP_OVER : break point 를 만나거나, 이전 loc_info 와 call_depth 값을 참조하여 멈춤 결정
*/
int		dvm_debug_run(dvm_ctx* vm, dvm_debug_loc_info* loc_info, int run_option, int call_depth);
//#endif


/* util.c */
typedef enum {
	PHeap, /* free() necessary */
	PFn, /* discarded after processing the function */
} Pool;

/* qbe 에서 가져온 유틸리티 함수들임 */
uint32_t dvm_hash(const char*);
//void die_(char*, char*, ...) __attribute__((noreturn));
void	dvm_die_(char*, char*, ...);
void*	dvm_emalloc(size_t);
void*	dvm_alloc(size_t);
void	dvm_freeall(void);
void*	dvm_vnew(ulong, size_t, Pool);
void	dvm_vfree(void*);
void	dvm_vgrow(void*, ulong);
void	dvm_strf(char[NString], char*, ...);

/* 환형큐 함수 인터페이스 ========================== */
void	cque_init(cqueue* cq);
int		cque_is_full(cqueue* cq);
int		cque_is_empty(cqueue* cq);
void	cque_enqueue(cqueue* cq, int element);
int		cque_dequeue(cqueue* cq);
void	cque_display(cqueue* cq);


/* 꽉찬 배열(dense array) 인터페이스 ========================== */
/*  배열인데, 중간에 빈틈이 생기면 맨 뒤의 값을 빈틈으로 이동시켜서 채우는 배열.
	배열 인덱스가 고정되지 않기 때문에, 배열 인덱스를 저장하여 참조하면 안됨. */
void	darray_init(darray* da);
int		darray_empty(darray* da);
void	darray_push_back(darray* da, int element);
void	darray_remove(darray* da, int element);

/* int 스택 인터페이스 ========================== */
void	istack_init(istack* is);
int		istack_is_empty(istack* is);
int		istack_is_full(istack* is);
void	istack_push(istack* is, int value);
void	istack_pop(istack* is);
int		istack_top(istack* is);

/* 텍스트 조작 함수들 ========================== */
/* 특정 문자 from 를 to 로 변경 */
void	dvm_replace_char(char* str, char from, char to);
/* "hello" 처럼 양 끝단의 " 마크를 삭제하고 hello 로 변경 */
void	dvm_trim_double_quote(char* str);
/* 문자열 "\n", "\r"을 특수문자 \n, \r 으로 치환  */
void	dvm_convert_strnr_to_nr(char* str);
/* 양끝단 공백 삭제*/
char*	dvm_trim(char* str);

#endif
