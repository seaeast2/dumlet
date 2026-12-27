#include "dvm.h"
#ifdef DVM_ENABLE_LIGHTJIT
#include "lightjit/internal.h"
#if !defined(DVM_TEST_STEP) && !defined(VM_DEBUG_PRINT)
#define LJ_HOOKS
#endif
#endif
#include "dvm_task.h"
#ifdef DVM_ENABLE_JIT
#include "jit/internal.h"
#if !defined(DVM_EMBEDDED) && !defined(DVM_TEST_STEP) && !defined(VM_DEBUG_PRINT)
#define DVM_JIT_HOOKS
#endif
#endif




// 가상머신을 생성
dvm_ctx *dvm_vm_create(int arc, int debug)
{
	dvm_ctx *vm =
		(dvm_ctx *)calloc(1, sizeof(dvm_ctx));

	if (!vm)
		return NULL;
	// vm 의 register와 memory 를 할당한다.
	vm->mem = dvm_mem_create(MAX_MEMORY_SIZE);
	// vm->prog 에는 label, define 들의 hash table 이 설정된다.	
	vm->prog = dvm_prog_create();
	if (debug)
		vm->debug = dvm_debug_create();// debug 정보 할당
		

	if (!vm->mem || !vm->prog) {
		dvm_vm_destroy(vm);
		return NULL;
	}

#ifdef DVM_ENABLE_LIGHTJIT
    vm->lj_arc = arc;
#endif
	vm->mem->arc = arc; // arc 설정
	dvm_stack_create(vm->mem);
	return vm;
}

void dvm_reset_stack(dvm_ctx* vm) {
	vm->mem->registers[EBP].i32 = MAX_MEMORY_SIZE / sizeof(int32_t) - 1; /*instr_idx 의 종료코드 -0x01 를 넣기 위해 마지막 영역 예약*/
	vm->mem->registers[ESP].i32 = vm->mem->registers[EBP].i32;

	/*
	마지막 ret 시에 프로그램이 종료할 수 있도록 설정
		*vm->mem->registers[ESP].i32_ptr = vm->prog->num_instr-2;
	*/
	*((int32_t*)vm->mem->mem_space + vm->mem->registers[ESP].i32) = vm->prog->num_instr - 2;
}

int dvm_read_header(dvm_ctx *vm, char *source, int *length) {
    static const char version[] = "!async_v1\n";
    int bytes = (int)sizeof(version) - 1;
    if (strncmp(source, "!async", 6)) return 1;
    if (*length <= bytes || memcmp(source, version, bytes)) return 0;
    memmove(source, source + bytes, *length - bytes);
    *length -= bytes;
    if (!strncmp(source, "!arc_v2\n", 8)) {
        vm->mem->arc = 1;
        source += 8;
    }
    if (*source == '!' || !*source) return 0;
    vm->async_program = 1;
    return 1;
}

#if !defined(DVM_EMBEDDED) && !defined(DVM_TEST_STEP) && !defined(VM_DEBUG_PRINT) && !defined(DVM_DISABLE_PAIRS)
#define DVM_COMPARE_PAIRS

/* Cache a direct conditional jump in the preceding register compare.
 * A register operand has no scale or displacement, so these two fields
 * are available without growing dvm_operand or modifying the opcodes.
 * The second PC remains valid as a standalone jump. */
static void prepare_compare_pairs(dvm_ctx *vm) {
    dvm_prog *p = vm->prog;
    if (vm->tasks || vm->debug) return;
    unsigned char *boundary = calloc(p->num_instr, 1);
    if (!boundary) return;
    for (int i = 0; i < p->num_instr - 1; ++i) {
        int opcode = p->instr[i], op = opcode & 255;
        if (op == 0x31) goto done;  /* source locations */
        for (int j = 0; j < MAX_ARGS; ++j) {
            dvm_operand *a = &p->operands[i][j];
            if (a->base == &vm->mem->registers[EIP].i32 ||
                a->index == &vm->mem->registers[EIP].i32) goto done;
        }
        if (opcode == 0x417) continue;  /* external call */
        if (op == 0x16 || op == 0x17 || (op >= 0x19 && op <= 0x1e) ||
            op == 0x22 || op == 0x23 || (op >= 0x2b && op <= 0x2e)) {
            /* Reject indirect or register targets whose destinations
             * cannot be proven at load time. */
            uintptr_t target = (uintptr_t)p->operands[i][0].base;
            if (op != opcode || target - (uintptr_t)vm->mem->registers <
                sizeof(dvm_reg_u) * NReg) goto done;
            int dest = *p->operands[i][0].base;
            if ((unsigned)dest >= (unsigned)p->num_instr) goto done;
            boundary[dest] = 1;
        }
    }
    for (unsigned i = 0; i < p->data_htab->size; ++i)
        for (dvm_htab_node *n = p->data_htab->nodes[i]; n; n = n->next)
            if ((unsigned)n->value < (unsigned)p->num_instr)
                boundary[n->value] = 1;

    /* Flags 0, 1 and 2 denote neither equal nor greater, equal, and
     * greater, respectively. Use the VM's flags even for unordered floats. */
    static const unsigned char mask[] = {2, 5, 4, 6, 1, 3}; /* je, jne, jg, jge, jl, jle */
    for (int i = 0; i + 2 < p->num_instr; ++i) {
        if (p->instr[i] != 0x15 && p->instr[i] != 0x2a) continue;
        int jump = p->instr[i+1];
        if (jump < 0x19 || jump > 0x1e || boundary[i+1]) continue;
        dvm_operand *a = &p->operands[i][1];
        a->scale_or_dbgfid = mask[jump - 0x19];
        a->disp_or_dbgline = *p->operands[i+1][0].base;
    }
done:
    free(boundary);
}

static inline void compare_jump(int *pc, const dvm_operand *operand, int flags) {
    if (operand->scale_or_dbgfid) {
        ++*pc;
        if ((1 << flags) & operand->scale_or_dbgfid)
            *pc = operand->disp_or_dbgline - 1;
    }
}
#endif

#ifndef DVM_ENABLE_JIT
static int dvm_load_owned(dvm_ctx *, char *, int, char *);
#endif

int dvm_interpret(dvm_ctx* vm, char* filename)
{
	FILE *fp = NULL;
	int source_length = 0;
	int i;
	char* source;
	

	/* Attempt to open the file.
	 * If the file cannot be opened, try once more.
	 */
	if (filename) {
		for (i = 0; i < 2; i++) {
			if (!fp)
				fp = dvm_fopen(filename, ".vm", "r");
		}
	}

	if (!fp) {
		printf("File was not found, or does not exist. Unable to interpret.\n");
		return 1;
	}

	/*source file 을 읽어서 메모리 source 에 적재*/
	source_length = dvm_flength(fp);
	source = calloc(source_length, sizeof(char));
	dvm_fcopy(source, source_length, fp);
	fclose(fp);
    return dvm_load_owned(vm, source, source_length, filename);
}

/* The lexer reads a mutable, NUL-terminated copy. The preprocessor can
 * replace the allocation; always discard its final pointer. */
#ifndef DVM_ENABLE_JIT
static
#endif
int dvm_load_owned(dvm_ctx *vm, char *source, int source_length, char *filename)
{
#ifdef DVM_ENABLE_LIGHTJIT
    if (vm->lj) lj_reset(vm);
    if (vm->prog->num_instr) {
        dvm_prog *fresh = dvm_prog_create();
        if (!fresh) { free(source); return 1; }
        dvm_prog_destroy(vm->prog);
        vm->prog = fresh;
        lj_clear_memory(vm);
        da_free(vm->tasks);
        vm->tasks = NULL;
        vm->async_program = 0;
        if (vm->debug) {
            dvm_debug_destroy(vm->debug);
            vm->debug = dvm_debug_create();
        }
    }
#endif
    if (!dvm_read_header(vm,source,&source_length)) {
        fprintf(stderr, "invalid async header\n");
        free(source);
        return 1;
    }
    if (vm->async_program && strstr(source, "\tcall da_submit_increment\n")) {
        fprintf(stderr, "submitIncrement requires an embedded GPU provider\n");
        free(source);
        return 1;
    }
    if (vm->async_program && !(vm->tasks = da_new(1, NULL))) { free(source); return 1; }
	dvm_load_types(vm->mem, source, &source_length);
	int err = dvm_preprocess(&source, &source_length, vm->prog->defines);

	/* The preprocessor encountered a problem. */
	if (err < 0) { free(source); return 1; }

	/*lexer context 생성.*/
	//lexer_ctx = dvm_lexer_create();
	/*source 에서 token 생성*/
	//dvm_lex(lexer_ctx, source);
	

	dvm_lex_init(source, filename);
	//dvm_lex_test();
	dvm_parse_program(vm);
#ifdef DVM_COMPARE_PAIRS
    prepare_compare_pairs(vm);
#endif

	// fixed heap memory 설정
	dvm_mem_init_fheap();
	dvm_mem_set_fheap(HEAP_KIND_32, (uint8_t*)vm->mem->mem_space + vm->mem->heap_offset);
	dvm_mem_set_fheap(HEAP_KIND_128, (uint8_t*)vm->mem->mem_space + vm->mem->heap_offset + dvm_mem_get_fheap_size(HEAP_KIND_32));

	dvm_freeall();
    free(source);

	return 0;
}

//#define VM_DEBUG_PRINT

// register : reg 에 들어 있는 value 참조
#define OPRREG(x) (*opr[(x)].base)
// register : reg 에 들어 있는 float value 참조
#define OPRSSEREG(x) (*(float*)opr[(x)].base)

// memory : mem 에 들어 있는 value 참조
/* VM offsets are byte-addressed. GCC 4.2 for ARM926 still emits LDR/STR
 * for aligned(1) scalar typedefs. Packed fields force safe unaligned access
 * for both integer and floating-point operands, including read-modify-write. */
#ifdef __GNUC__
typedef union __attribute__((packed, may_alias)) {
    int i;
    float f;
} vm_word;
#else
typedef union { int i; float f; } vm_word;
#endif
#ifdef DVM_EMBEDDED
#define VM_OPERAND_PTR(x) dvm_address(vm->mem->mem_space, OPRMEMREF(x))
#else
#define VM_OPERAND_PTR(x) ((int8_t*)vm->mem->mem_space + OPRMEMREF(x))
#endif
#define OPRMEM(x) (((vm_word*)VM_OPERAND_PTR(x))->i)
#define OPRSSEMEM(x) (((vm_word*)VM_OPERAND_PTR(x))->f)

// memory reference : 주소 참조
#define OPRMEMREF(x) (*opr[(x)].base + *opr[(x)].index * opr[(x)].scale_or_dbgfid + opr[(x)].disp_or_dbgline)

//#define VM_STACK_PUSH(x) vm->mem->registers[ESP].i32_ptr -= 1; *vm->mem->registers[ESP].i32_ptr = (x); 
//#define VM_STACK_POP(x) (x) = *vm->mem->registers[ESP].i32_ptr; vm->mem->registers[ESP].i32_ptr += 1;
 
#define VM_STACK_PUSH(x) vm->mem->registers[ESP].i32 -= 1; *((int32_t*)vm->mem->mem_space + vm->mem->registers[ESP].i32) = (x); 
#define VM_STACK_POP(x) (x) = *((int32_t*)vm->mem->mem_space + vm->mem->registers[ESP].i32); vm->mem->registers[ESP].i32 += 1;

/* 실행 루프 
	instr_idx : 명령어 인덱스*/
#ifdef DVM_EMBEDDED
#undef VM_STACK_PUSH
#undef VM_STACK_POP
#define VM_STACK_PUSH(x) do { --vm->mem->registers[ESP].i32; *dvm_stack_slot(vm->mem->mem_space, vm->mem->registers[ESP].i32) = (x); } while (0)
#define VM_STACK_POP(x) do { (x) = *dvm_stack_slot(vm->mem->mem_space, vm->mem->registers[ESP].i32); ++vm->mem->registers[ESP].i32; } while (0)
#define CHECK_DIV(a,b) dvm_divisor((a),(b))
#define SHIFT_BITS(n) ((unsigned)(n) & 31)
#define LEFT_SHIFT(dst,n) ((dst) = (int)((unsigned)(dst) << SHIFT_BITS(n)))
#elif defined(DVM_JIT_HOOKS)
#define CHECK_DIV(a,b) (b)
#define SHIFT_BITS(n) (n)
#define LEFT_SHIFT(dst,n) ((dst) = (int32_t)((uint32_t)(dst) << (n)))
#else
#define CHECK_DIV(a,b) (b)
#define SHIFT_BITS(n) (n)
#define LEFT_SHIFT(dst,n) ((dst) <<= (n))
#endif
#ifdef DVM_JIT_HOOKS
#define CHECK_NUMBER(condition) do { \
    if (!(condition)) { dvm_jit_fail(vm, DVM_JIT_NUMERIC, *inst_idx); return; } \
} while (0)
#define CHECK_DIVISOR(a,b) CHECK_NUMBER((b) && !((a) == INT32_MIN && (b) == -1))
#define CHECK_SHIFT(n) CHECK_NUMBER((uint32_t)(n) < 32)
#define CHECK_FLOAT(x) CHECK_NUMBER((x) >= -2147483648.0f && (x) < 2147483648.0f)
#define TAKEN_BRANCH() do { \
    if (observe && *inst_idx < pc && !dvm_jit_edge(vm, pc, *inst_idx + 1)) return; \
} while (0)
#else
#define CHECK_DIVISOR(a,b) ((void)0)
#define CHECK_SHIFT(n) ((void)0)
#define CHECK_FLOAT(x) ((void)0)
#ifdef LJ_HOOKS
#define TAKEN_BRANCH() do { \
    if (observe && *inst_idx < pc) { \
        int paired = (opcode == 21 || opcode == 42) && opr[1].scale_or_dbgfid; \
        if (observe == LJ_PROFILE) lj_profile_edge(vm->lj, pc + paired, *inst_idx + 1); \
        else lj_edge(vm, pc + paired, *inst_idx + 1); \
    } \
} while (0)
#else
#define TAKEN_BRANCH() ((void)0)
#endif
#endif

#ifdef DVM_JIT_HOOKS
/* Produce a plain checked loop as well as the instrumented loop. Keep
 * counters out of the off path even when a depth limit is configured. */
#ifdef __GNUC__
__attribute__((always_inline))
#endif
static inline void dvm_run_loop_impl(dvm_ctx *vm, int observe) {
    const uint32_t limit = vm->jit && vm->jit->options.depth ? vm->jit->options.depth : UINT32_MAX;
    uint32_t depth = 0;
#elif defined(LJ_HOOKS)
static inline __attribute__((always_inline)) void dvm_run_loop_impl(dvm_ctx *vm, int observe, int local_pc) {
#else
static void dvm_run_loop(dvm_ctx* vm) {
#endif
	int* inst_idx = &vm->mem->registers[EIP].i32; // eip
#ifdef LJ_HOOKS
    /* A profile run with no explicit EIP operands can keep the cursor
       local between host boundaries. Callbacks may still change EIP. */
    int cursor = *inst_idx;
    if (local_pc) inst_idx = &cursor;
#endif
	//*inst_idx = vm->prog->start;

	// 상황 1 : 레지스터 => 레지스터
	// 상황 2 : 레지스터 => 메모리
	// 상황 3 : 메모리 => 레지스터
	// 상황 4 : 메모리 => 메모리
	dvm_operand* opr;
    /* These pointers stay fixed from entry to return, including across
     * foreign calls. Check task errors and budget on every async step. */
    const int *const instr = vm->prog->instr;
    dvm_operand **const operands = vm->prog->operands;
#ifndef DVM_EMBEDDED
    da_pool *const tasks = vm->tasks;
#endif

	// inst operand[0], operand[1]
	for (;; ++(*inst_idx))
    {
#ifdef DVM_EMBEDDED
        dvm_check_pc(*inst_idx, vm->prog->num_instr, vm->mem->registers[ESP].i32);
#else
        if (tasks && (da_error(tasks) || !vm->remaining || !--vm->remaining)) return;
#endif
        const int opcode = instr[*inst_idx];
        if (opcode == -1) {
#ifdef LJ_HOOKS
            if (local_pc) vm->mem->registers[EIP].i32 = cursor;
#endif
            break;
        }
#if defined(LJ_TRACE_EXPERIMENT) && defined(LJ_HOOKS)
        if (observe == LJ_AUTO && vm->lj->recording) lj_record(vm, *inst_idx);
#endif
#if defined(DVM_TEST_STEP) || defined(DVM_JIT_HOOKS) || defined(LJ_HOOKS)
		const int pc = *inst_idx;
#endif
		opr = operands[*inst_idx];
#if !defined(DVM_EMBEDDED) && !defined(DVM_TEST_STEP) && !defined(VM_DEBUG_PRINT)
        /* Route common register moves around the sparse opcode switch. */
        switch (opcode) {
        case 0x2:
            OPRREG(1) = OPRREG(0);
            continue;
        case 0x24:
            OPRSSEREG(1) = OPRSSEREG(0);
            continue;
#ifdef DVM_FAST_MOV
        /* ARM9 needs packed access for word operands at unaligned offsets. */
        case 0x102: {
            void *addr = VM_OPERAND_PTR(1);
            if ((uintptr_t)addr & 3) ((vm_word*)addr)->i = OPRREG(0);
            else *(int32_t*)addr = OPRREG(0);
            continue;
        }
        case 0x202: {
            void *addr = VM_OPERAND_PTR(0);
            OPRREG(1) = ((uintptr_t)addr & 3) ? ((vm_word*)addr)->i : *(int32_t*)addr;
            continue;
        }
#endif
        }
#endif
		switch (opcode) {
		case 0x0:/* nop */
			break;
		case 0x1:/* int : interupt (unimplemented) */
			break;

			/* movi */
		case 0x2:	/* register => register*/
#ifdef VM_DEBUG_PRINT
			printf("movirr %d, %d\n", OPRREG(0), OPRREG(1));
#endif
			OPRREG(1) = OPRREG(0);
			break;
		case 0x102:	/* register => memory*/
#ifdef VM_DEBUG_PRINT
			printf("movirm %d, %d\n", OPRREG(0), OPRMEM(1));
#endif
			OPRMEM(1) = OPRREG(0);
			break;
		case 0x202:	/* memory => register */
#ifdef VM_DEBUG_PRINT
			printf("movimr %d, %d\n", OPRMEM(0), OPRREG(1));
#endif
			OPRREG(1) = OPRMEM(0);
			break;
		case 0x402:	/* memory => memory */
#ifdef VM_DEBUG_PRINT
			printf("movimm %d, %d\n", OPRMEM(0), OPRMEM(1));
#endif
			OPRMEM(1) = OPRMEM(0);
			break;

			/* push  */
		case 0x3:	/*register*/
#ifdef VM_DEBUG_PRINT
			printf("pushr %d\n", OPRREG(0));
#endif
			VM_STACK_PUSH(OPRREG(0));
			break;
		case 0x203:	/*memory*/
#ifdef VM_DEBUG_PRINT
			printf("pushm %d\n", OPRMEM(0));
#endif
			VM_STACK_PUSH(OPRMEM(0));
			break;


			/* pop   */
		case 0x4:/*register*/
			VM_STACK_POP(OPRREG(0));
#ifdef VM_DEBUG_PRINT
			printf("popr %d\n", OPRREG(0));
#endif
			break;
		case 0x204:/*memory*/
			VM_STACK_POP(OPRMEM(0));
#ifdef VM_DEBUG_PRINT
			printf("popm %d\n", OPRMEM(0));
#endif
			break;


			/* pushf */
		case 0x5:/*register*/
#ifdef VM_DEBUG_PRINT
			printf("pushfr %d\n", vm->mem->FLAGS);
#endif
			VM_STACK_PUSH(vm->mem->FLAGS);
			break;

			/* popf  */
		case 0x6:/*register*/
			VM_STACK_POP(OPRREG(0));
#ifdef VM_DEBUG_PRINT
			printf("popfr %d\n", OPRREG(0));
#endif
			break;
		case 0x206:/*memory*/
			VM_STACK_POP(OPRMEM(0));
#ifdef VM_DEBUG_PRINT
			printf("popfm %d\n", OPRMEM(0));
#endif
			break;

			/* inc   */
		case 0x7:
			++(OPRREG(0));
#ifdef VM_DEBUG_PRINT
			printf("incr %d\n", OPRREG(0));
#endif
			break;
		case 0x207:
			++(OPRMEM(0));
#ifdef VM_DEBUG_PRINT
			printf("incm %d\n", OPRMEM(0));
#endif
			break;

			/* dec   */
		case 0x8:
			--(OPRREG(0));
#ifdef VM_DEBUG_PRINT
			printf("decr %d\n", OPRREG(0));
#endif
			break;
		case 0x208:
			--(OPRMEM(0));
#ifdef VM_DEBUG_PRINT
			printf("decm %d\n", OPRMEM(0));
#endif
			break;

			/* addi   */
		case 0x9: // reg => reg
#ifdef VM_DEBUG_PRINT
			printf("addirr %d, %d\n", OPRREG(0), OPRREG(1));
#endif
			OPRREG(1) += OPRREG(0);
			break;
		case 0x109: // reg => mem
#ifdef VM_DEBUG_PRINT
			printf("addirm %d, %d\n", OPRREG(0), OPRMEM(1));
#endif
			OPRMEM(1) += OPRREG(0);
			break;
		case 0x209: // mem => reg
#ifdef VM_DEBUG_PRINT
			printf("addimr %d, %d\n", OPRMEM(0), OPRREG(1));
#endif
			OPRREG(1) += OPRMEM(0);
			break;
		case 0x409:// mem => mem
#ifdef VM_DEBUG_PRINT
			printf("addimm %d, %d\n", OPRMEM(0), OPRMEM(1));
#endif
			OPRMEM(1) += OPRMEM(0);
			break;

			/* subi   */
		case 0xA: // reg => reg
#ifdef VM_DEBUG_PRINT
			printf("subirr %d, %d\n", OPRREG(0), OPRREG(1));
#endif
			OPRREG(1) -= OPRREG(0);
			break;
		case 0x10A: // reg => mem
#ifdef VM_DEBUG_PRINT
			printf("subirm %d, %d\n", OPRREG(0), OPRMEM(1));
#endif
			OPRMEM(1) -= OPRREG(0);
			break;
		case 0x20A: // mem => reg
#ifdef VM_DEBUG_PRINT
			printf("subimr %d, %d\n", OPRMEM(0), OPRREG(1));
#endif
			OPRREG(1) -= OPRMEM(0);
			break;
		case 0x40A: // mem => mem
#ifdef VM_DEBUG_PRINT
			printf("subimm %d, %d\n", OPRMEM(0), OPRMEM(1));
#endif
			OPRMEM(1) -= OPRMEM(0);
			break;

			/* muli   */
		case 0xB: // reg => reg
#ifdef VM_DEBUG_PRINT
			printf("mulirr %d, %d\n", OPRREG(0), OPRREG(1));
#endif
			OPRREG(1) *= OPRREG(0);
			break;
		case 0x10B: // reg => mem
#ifdef VM_DEBUG_PRINT
			printf("mulirm %d, %d\n", OPRREG(0), OPRMEM(1));
#endif
			OPRMEM(1) *= OPRREG(0);
			break;
		case 0x20B: // mem => reg
#ifdef VM_DEBUG_PRINT
			printf("mulimr %d, %d\n", OPRMEM(0), OPRREG(1));
#endif
			OPRREG(1) *= OPRMEM(0);
			break;
		case 0x40B: // mem => mem
#ifdef VM_DEBUG_PRINT
			printf("mulimm %d, %d\n", OPRMEM(0), OPRMEM(1));
#endif
			OPRMEM(1) *= OPRMEM(0);
			break;

			/* divi   */
		case 0xC: // reg => reg
#ifdef VM_DEBUG_PRINT
			printf("divirr %d, %d\n", OPRREG(0), OPRREG(1));
#endif
			CHECK_DIVISOR(OPRREG(1), OPRREG(0));
			OPRREG(1) /= CHECK_DIV(OPRREG(1), OPRREG(0));
			break;
		case 0x10C: // reg => mem
#ifdef VM_DEBUG_PRINT
			printf("divirm %d, %d\n", OPRREG(0), OPRMEM(1));
#endif
			CHECK_DIVISOR(OPRMEM(1), OPRREG(0));
			OPRMEM(1) /= CHECK_DIV(OPRMEM(1), OPRREG(0));
			break;
		case 0x20C: // mem => reg
#ifdef VM_DEBUG_PRINT
			printf("divimr %d, %d\n", OPRMEM(0), OPRREG(1));
#endif
			CHECK_DIVISOR(OPRREG(1), OPRMEM(0));
			OPRREG(1) /= CHECK_DIV(OPRREG(1), OPRMEM(0));
			break;
		case 0x40C: // mem => mem
#ifdef VM_DEBUG_PRINT
			printf("divimm %d, %d\n", OPRMEM(0), OPRMEM(1));
#endif
			CHECK_DIVISOR(OPRMEM(1), OPRMEM(0));
			OPRMEM(1) /= CHECK_DIV(OPRMEM(1), OPRMEM(0));
			break;

			/* mod   */
		case 0xD: // reg => reg
#ifdef VM_DEBUG_PRINT
			printf("modirr %d, %d\n", OPRREG(0), OPRREG(1));
#endif
			CHECK_DIVISOR(OPRREG(1), OPRREG(0));
			vm->mem->remainder = OPRREG(1) % CHECK_DIV(OPRREG(1), OPRREG(0));
			break;
		case 0x10D: // reg => mem
#ifdef VM_DEBUG_PRINT
			printf("modirm %d, %d\n", OPRREG(0), OPRMEM(1));
#endif
			CHECK_DIVISOR(OPRMEM(1), OPRREG(0));
			vm->mem->remainder = OPRMEM(1) % CHECK_DIV(OPRMEM(1), OPRREG(0));
			break;
		case 0x20D: // mem => reg
#ifdef VM_DEBUG_PRINT
			printf("modimr %d, %d\n", OPRMEM(0), OPRREG(1));
#endif
			CHECK_DIVISOR(OPRREG(1), OPRMEM(0));
			vm->mem->remainder = OPRREG(1) % CHECK_DIV(OPRREG(1), OPRMEM(0));
			break;
		case 0x40D: // mem => mem
#ifdef VM_DEBUG_PRINT
			printf("modimm %d, %d\n", OPRMEM(0), OPRMEM(1));
#endif
			CHECK_DIVISOR(OPRMEM(1), OPRMEM(0));
			vm->mem->remainder = OPRMEM(1) % CHECK_DIV(OPRMEM(1), OPRMEM(0));
			break;

			/* rem   */
		case 0xE: // reg
			OPRREG(0) = vm->mem->remainder;
#ifdef VM_DEBUG_PRINT
			printf("remr %d\n", OPRREG(0));
#endif
			break;
		case 0x20E: // mem
			OPRMEM(0) = vm->mem->remainder;
#ifdef VM_DEBUG_PRINT
			printf("remm %d\n", OPRMEM(0));
#endif
			break;

			/* not   */
		case 0xF: // reg
			OPRREG(0) = ~OPRREG(0);
#ifdef VM_DEBUG_PRINT
			printf("notr %d\n", OPRREG(0));
#endif
			break;
		case 0x20F: // mem
			OPRMEM(0) = ~OPRMEM(0);
#ifdef VM_DEBUG_PRINT
			printf("notm %d\n", OPRMEM(0));
#endif
			break;

			/* xor   */
		case 0x10: // reg => reg
			OPRREG(1) ^= OPRREG(0);
#ifdef VM_DEBUG_PRINT
			printf("xorrr %d, %d\n", OPRREG(0), OPRREG(1));
#endif
			break;
		case 0x110: // reg => mem
			OPRMEM(1) ^= OPRREG(0);
#ifdef VM_DEBUG_PRINT
			printf("xorrm %d, %d\n", OPRREG(0), OPRMEM(1));
#endif
			break;
		case 0x210: // mem => reg
			OPRREG(1) ^= OPRMEM(0);
#ifdef VM_DEBUG_PRINT
			printf("xormr %d, %d\n", OPRMEM(0), OPRREG(1));
#endif
			break;
		case 0x410: // mem => mem
			OPRMEM(1) ^= OPRMEM(0);
#ifdef VM_DEBUG_PRINT
			printf("xormm %d, %d\n", OPRMEM(0), OPRMEM(1));
#endif
			break;

			/* or    */
		case 0x11: // reg => reg
			OPRREG(1) |= OPRREG(0);
#ifdef VM_DEBUG_PRINT
			printf("orrr %d, %d\n", OPRREG(0), OPRREG(1));
#endif
			break;
		case 0x111: // reg => mem
			OPRMEM(1) |= OPRREG(0);
#ifdef VM_DEBUG_PRINT
			printf("orrm %d, %d\n", OPRREG(0), OPRMEM(1));
#endif
			break;
		case 0x211: // mem => reg
			OPRREG(1) |= OPRMEM(0);
#ifdef VM_DEBUG_PRINT
			printf("ormr %d, %d\n", OPRMEM(0), OPRREG(1));
#endif
			break;
		case 0x411: // mem => mem
			OPRMEM(1) |= OPRMEM(0);
#ifdef VM_DEBUG_PRINT
			printf("ormm %d, %d\n", OPRMEM(0), OPRMEM(1));
#endif
			break;

			/* and   */
		case 0x12: // reg => reg
			OPRREG(1) &= OPRREG(0);
#ifdef VM_DEBUG_PRINT
			printf("andrr %d, %d\n", OPRREG(0), OPRREG(1));
#endif
			break;
		case 0x112: // reg => mem
			OPRMEM(1) &= OPRREG(0);
#ifdef VM_DEBUG_PRINT
			printf("andrm %d, %d\n", OPRREG(0), OPRMEM(1));
#endif
			break;
		case 0x212: // mem => reg
			OPRREG(1) &= OPRMEM(0);
#ifdef VM_DEBUG_PRINT
			printf("andmr %d, %d\n", OPRMEM(0), OPRREG(1));
#endif
			break;
		case 0x412: // mem => mem
			OPRMEM(1) &= OPRMEM(0);
#ifdef VM_DEBUG_PRINT
			printf("andmm %d, %d\n", OPRMEM(0), OPRMEM(1));
#endif
			break;

			/* shl   */
		case 0x13: // reg => reg
			CHECK_SHIFT(OPRREG(0));
			LEFT_SHIFT(OPRREG(1), OPRREG(0));
#ifdef VM_DEBUG_PRINT
			printf("shlrr %d, %d\n", OPRREG(0), OPRREG(1));
#endif
			break;
		case 0x113: // reg => mem
			CHECK_SHIFT(OPRREG(0));
			LEFT_SHIFT(OPRMEM(1), OPRREG(0));
#ifdef VM_DEBUG_PRINT
			printf("shlrm %d, %d\n", OPRREG(0), OPRMEM(1));
#endif
			break;
		case 0x213: // mem => reg
			CHECK_SHIFT(OPRMEM(0));
			LEFT_SHIFT(OPRREG(1), OPRMEM(0));
#ifdef VM_DEBUG_PRINT
			printf("shlmr %d, %d\n", OPRMEM(0), OPRREG(1));
#endif
			break;
		case 0x413: // mem => mem
			CHECK_SHIFT(OPRMEM(0));
			LEFT_SHIFT(OPRMEM(1), OPRMEM(0));
#ifdef VM_DEBUG_PRINT
			printf("shlmm %d, %d\n", OPRMEM(0), OPRMEM(1));
#endif
			break;

			/* shr   */
		case 0x14: // reg => reg
			CHECK_SHIFT(OPRREG(0));
			OPRREG(1) >>= SHIFT_BITS(OPRREG(0));
#ifdef VM_DEBUG_PRINT
			printf("shrrr %d, %d\n", OPRREG(0), OPRREG(1));
#endif
			break;
		case 0x114: // reg => mem
			CHECK_SHIFT(OPRREG(0));
			OPRMEM(1) >>= SHIFT_BITS(OPRREG(0));
#ifdef VM_DEBUG_PRINT
			printf("shrrm %d, %d\n", OPRREG(0), OPRMEM(1));
#endif
			break;
		case 0x214: // mem => reg
			CHECK_SHIFT(OPRMEM(0));
			OPRREG(1) >>= SHIFT_BITS(OPRMEM(0));
#ifdef VM_DEBUG_PRINT
			printf("shrmr %d, %d\n", OPRMEM(0), OPRREG(1));
#endif
			break;
		case 0x414: // mem => mem
			CHECK_SHIFT(OPRMEM(0));
			OPRMEM(1) >>= SHIFT_BITS(OPRMEM(0));
#ifdef VM_DEBUG_PRINT
			printf("shrmm %d, %d\n", OPRMEM(0), OPRMEM(1));
#endif
			break;

			/* cmpi   */
		case 0x15: // reg, reg
			vm->mem->FLAGS = ((OPRREG(1) == OPRREG(0)) | (OPRREG(1) > OPRREG(0)) << 1);
#ifdef DVM_COMPARE_PAIRS
            compare_jump(inst_idx, &opr[1], vm->mem->FLAGS);
            TAKEN_BRANCH();
#endif
#ifdef VM_DEBUG_PRINT
			printf("cmpirr %d, %d : flags %d\n", OPRREG(0), OPRREG(1), vm->mem->FLAGS);
#endif
			break;
		case 0x115: // reg, mem
			vm->mem->FLAGS = ((OPRMEM(1) == OPRREG(0)) | (OPRMEM(1) > OPRREG(0)) << 1);
#ifdef VM_DEBUG_PRINT
			printf("cmpirm %d, %d : flags %d\n", OPRREG(0), OPRMEM(1), vm->mem->FLAGS);
#endif
			break;
		case 0x215: // mem, reg
			vm->mem->FLAGS = ((OPRREG(1) == OPRMEM(0)) | (OPRREG(1) > OPRMEM(0)) << 1);
#ifdef VM_DEBUG_PRINT
			printf("cmpimr %d, %d : flags %d\n", OPRMEM(0), OPRREG(1), vm->mem->FLAGS);
#endif
			break;
		case 0x415: // mem, mem
			vm->mem->FLAGS = ((OPRMEM(1) == OPRMEM(0)) | (OPRMEM(1) > OPRMEM(0)) << 1);
#ifdef VM_DEBUG_PRINT
			printf("cmpimm %d, %d : flags %d\n", OPRMEM(0), OPRMEM(1), vm->mem->FLAGS);
#endif
			break;

			/* call	 */
		case 0x417: // external function call
			/*
			* 외부 함수
			* ex) call printf
			*/
#ifdef VM_DEBUG_PRINT
			printf("call_ex eip %d\n", *inst_idx);
#endif
#ifdef DVM_EMBEDDED
        if (dvm_external(OPRREG(0))) { ++*inst_idx; return; }
#else
#ifdef LJ_HOOKS
        if (local_pc) vm->mem->registers[EIP].i32 = cursor;
#endif
        call_external_func(vm, OPRREG(0));
#ifdef LJ_HOOKS
        if (local_pc) cursor = vm->mem->registers[EIP].i32;
#endif
#endif
			break;
		case 0x17: // internal function call
			/*
			* 내부 함수 직접 호출
			* ex) call sum
			*/
#ifdef DVM_JIT_HOOKS
            if (observe) {
                int result = dvm_jit_call(vm, pc, OPRREG(0), 1);
                if (result < 0) return;
                if (result == DVM_JIT_HIT) break;
            } else if (++depth > limit) {
                dvm_jit_fail(vm, DVM_JIT_LIMIT, pc);
                return;
            }
#endif
            VM_STACK_PUSH(*inst_idx);
#ifdef LJ_HOOKS
            if (observe == LJ_PROFILE) lj_profile_call(vm->lj, pc, OPRREG(0));
            else if (observe && lj_call(vm, pc, OPRREG(0))) break;
#endif
#ifdef VM_DEBUG_PRINT
			printf("call_in eip %d\n", *inst_idx);
#endif
			/* jmp	 */
		case 0x16: // label 로 jump
#ifdef VM_DEBUG_PRINT
			printf("jmpr %d\n", OPRREG(0));
#endif
            *inst_idx = OPRREG(0) - 1;
            if (opcode == 0x16) TAKEN_BRANCH();
            break;

		case 0x217: // indirect function call
			/*
			* 내부 함수 간접 호출. vtable 함수 호출시 사용
			* ex) call (%eax)  #
			*/
#ifdef DVM_JIT_HOOKS
            if (observe) {
                if (dvm_jit_call(vm, pc, OPRMEM(0), 0) < 0) return;
            } else if (++depth > limit) {
                dvm_jit_fail(vm, DVM_JIT_LIMIT, pc);
                return;
            }
#endif
            VM_STACK_PUSH(*inst_idx);
            *inst_idx = OPRMEM(0) - 1;

#ifdef VM_DEBUG_PRINT
			printf("call_ind eip %d\n", *inst_idx);
#endif
			break;

		case 0x216: // mem
#ifdef VM_DEBUG_PRINT
			printf("jmpm %d\n", OPRMEM(0));
#endif
            *inst_idx = OPRMEM(0) - 1;
            TAKEN_BRANCH();
            break;

			/* ret   */
		case 0x18: // 
#ifdef VM_DEBUG_PRINT
			printf("ret eip : %d\n", *inst_idx);
#endif
			VM_STACK_POP(*inst_idx);
#ifdef DVM_JIT_HOOKS
            if (observe) dvm_jit_return(vm, pc, *inst_idx);
            else --depth;
#endif
            break;

			/* je    */
		case 0x19: // reg
			*inst_idx = (vm->mem->FLAGS & 0x1) ? OPRREG(0) - 1 : *inst_idx;
			TAKEN_BRANCH();
#ifdef VM_DEBUG_PRINT
			printf("jer label : %d, eip : %d, flags : %d \n", OPRREG(0), *inst_idx, vm->mem->FLAGS);
#endif
			break;
		case 0x219: // mem
			*inst_idx = (vm->mem->FLAGS & 0x1) ? OPRMEM(0) - 1 : *inst_idx;
			TAKEN_BRANCH();
#ifdef VM_DEBUG_PRINT
			printf("jem label : %d, eip : %d, flags : %d \n", OPRMEM(0), *inst_idx, vm->mem->FLAGS);
#endif
			break;

			/* jz    */
		case 0x22: // jz
			*inst_idx = (vm->mem->FLAGS & 0x1) ? OPRREG(0) - 1 : *inst_idx;
			TAKEN_BRANCH();
#ifdef VM_DEBUG_PRINT
			printf("jzr label : %d, eip : %d, flags : %d \n", OPRREG(0), *inst_idx, vm->mem->FLAGS);
#endif
			break;
		case 0x222: // jz
			*inst_idx = (vm->mem->FLAGS & 0x1) ? OPRMEM(0) - 1 : *inst_idx;
			TAKEN_BRANCH();
#ifdef VM_DEBUG_PRINT
			printf("jzm label : %d, eip : %d, flags : %d \n", OPRMEM(0), *inst_idx, vm->mem->FLAGS);
#endif
			break;

			/* jne   */
		case 0x1A: // reg
			*inst_idx = (!(vm->mem->FLAGS & 0x1)) ? OPRREG(0) - 1 : *inst_idx;
			TAKEN_BRANCH();
#ifdef VM_DEBUG_PRINT
			printf("jner label : %d, eip : %d, flags : %d \n", OPRREG(0), *inst_idx, vm->mem->FLAGS);
#endif
			break;
		case 0x21A: // mem
			*inst_idx = (!(vm->mem->FLAGS & 0x1)) ? OPRMEM(0) - 1 : *inst_idx;
			TAKEN_BRANCH();
#ifdef VM_DEBUG_PRINT
			printf("jnem label : %d, eip : %d, flags : %d \n", OPRMEM(0), *inst_idx, vm->mem->FLAGS);
#endif
			break;

			/* jnz   */
		case 0x23: // jnz
			*inst_idx = (!(vm->mem->FLAGS & 0x1)) ? OPRREG(0) - 1 : *inst_idx;
			TAKEN_BRANCH();
#ifdef VM_DEBUG_PRINT
			printf("jnzr label : %d, eip : %d, flags : %d \n", OPRREG(0), *inst_idx, vm->mem->FLAGS);
#endif
			break;
		case 0x223: // jnz
			*inst_idx = (!(vm->mem->FLAGS & 0x1)) ? OPRMEM(0) - 1 : *inst_idx;
			TAKEN_BRANCH();
#ifdef VM_DEBUG_PRINT
			printf("jnzm label : %d, eip : %d, flags : %d \n", OPRMEM(0), *inst_idx, vm->mem->FLAGS);
#endif
			break;

			/* jg, ja */
		case 0x2E: // ja reg
		case 0x1B: // reg
			*inst_idx = (vm->mem->FLAGS & 0x2) ? OPRREG(0) - 1 : *inst_idx;
			TAKEN_BRANCH();
#ifdef VM_DEBUG_PRINT
			printf("jgr label : %d, eip : %d, flags : %d \n", OPRREG(0), *inst_idx, vm->mem->FLAGS);
#endif
			break;
		case 0x22E: // ja mem
		case 0x21B: // mem
			*inst_idx = (vm->mem->FLAGS & 0x2) ? OPRMEM(0) - 1 : *inst_idx;
			TAKEN_BRANCH();
#ifdef VM_DEBUG_PRINT
			printf("jgm label : %d, eip : %d, flags : %d \n", OPRMEM(0), *inst_idx, vm->mem->FLAGS);
#endif
			break;

			/* jge, jae   */
		case 0x2D: // jae reg
		case 0x1C: // reg
			*inst_idx = (vm->mem->FLAGS & 0x3) ? OPRREG(0) - 1 : *inst_idx;
			TAKEN_BRANCH();
#ifdef VM_DEBUG_PRINT
			printf("jger label : %d, eip : %d, flags : %d \n", OPRREG(0), *inst_idx, vm->mem->FLAGS);
#endif
			break;
		case 0x22D: // jae mem
		case 0x21C: // mem
			*inst_idx = (vm->mem->FLAGS & 0x3) ? OPRMEM(0) - 1 : *inst_idx;
			TAKEN_BRANCH();
#ifdef VM_DEBUG_PRINT
			printf("jgem label : %d, eip : %d, flags : %d \n", OPRMEM(0), *inst_idx, vm->mem->FLAGS);
#endif
			break;

			/* jl, jb */
		case 0x2C: // jb reg
		case 0x1D: // reg
			*inst_idx = (!(vm->mem->FLAGS & 0x3)) ? OPRREG(0) - 1 : *inst_idx;
			TAKEN_BRANCH();
#ifdef VM_DEBUG_PRINT
			printf("jlr label : %d, eip : %d, flags : %d \n", OPRREG(0), *inst_idx, vm->mem->FLAGS);
#endif
			break;
		case 0x22C: // jb mem
		case 0x21D: // mem
			*inst_idx = (!(vm->mem->FLAGS & 0x3)) ? OPRMEM(0) - 1 : *inst_idx;
			TAKEN_BRANCH();
#ifdef VM_DEBUG_PRINT
			printf("jlm label : %d, eip : %d, flags : %d \n", OPRMEM(0), *inst_idx, vm->mem->FLAGS);
#endif
			break;

			/* jle, jbe */
		case 0x2B: // jbe reg
		case 0x1E: // reg
			*inst_idx = (!(vm->mem->FLAGS & 0x2)) ? OPRREG(0) - 1 : *inst_idx;
			TAKEN_BRANCH();
#ifdef VM_DEBUG_PRINT
			printf("jler labe1l : %d, eip : %d, flags : %d \n", OPRREG(0), *inst_idx, vm->mem->FLAGS);
#endif
			break;
		case 0x22B: // jbe mem
		case 0x21E: // mem
			*inst_idx = (!(vm->mem->FLAGS & 0x2)) ? OPRMEM(0) - 1 : *inst_idx;
			TAKEN_BRANCH();
#ifdef VM_DEBUG_PRINT
			printf("jlem label : %d, eip : %d, flags : %d \n", OPRMEM(0), *inst_idx, vm->mem->FLAGS);
#endif
			break;

			/* leave */
		case 0x1F:
#ifdef VM_DEBUG_PRINT
			printf("laeve esp : %d, ebp : %d\n", vm->mem->registers[ESP].i32, vm->mem->registers[EBP].i32);
#endif
			// mov %ebp, %esp
			vm->mem->registers[ESP].i32 = vm->mem->registers[EBP].i32;
			// pop %ebp
			VM_STACK_POP(vm->mem->registers[EBP].i32);
			break;

			/* lea */
		case 0x20: // 주소를 reg 에 넣음
#ifdef VM_DEBUG_PRINT
			printf("lear %d, %d\n", OPRMEMREF(0), OPRREG(1));
#endif
			OPRREG(1) = OPRMEMREF(0);
			break;

		case 0x220: // 주소를 reg 에 넣음
#ifdef VM_DEBUG_PRINT
			printf("leam %d, %d\n", OPRMEMREF(0), OPRREG(1));
#endif
			OPRREG(1) = OPRMEMREF(0);
			break;

			/* prn   */
		case 0x21:
#ifdef VM_DEBUG_PRINT
			printf("prn %d\n", OPRREG(0));
#endif
#ifdef DVM_EMBEDDED
            dvm_print("%c", OPRREG(0));
#else
            putchar(OPRREG(0));
#endif
			break;

			/* movf */
		case 0x24:	/* register => register*/
#ifdef VM_DEBUG_PRINT
			printf("movfrr %f, %f\n", OPRSSEREG(0), OPRSSEREG(1));
#endif
			OPRSSEREG(1) = OPRSSEREG(0);
			break;
		case 0x124:	/* register => memory*/
#ifdef VM_DEBUG_PRINT
			printf("movfrm %f, %f\n", OPRSSEREG(0), OPRSSEMEM(1));
#endif
			OPRSSEMEM(1) = OPRSSEREG(0);
			break;
		case 0x224:	/* memory => register */
#ifdef VM_DEBUG_PRINT
			printf("movfmr %f, %f\n", OPRSSEMEM(0), OPRSSEREG(1));
#endif
			OPRSSEREG(1) = OPRSSEMEM(0);
			break;
		case 0x424:	/* memory => memory */
#ifdef VM_DEBUG_PRINT
			printf("movfmm %f, %f\n", OPRSSEMEM(0), OPRSSEMEM(1));
#endif
			OPRSSEMEM(1) = OPRSSEMEM(0);
			break;


			/* addf   */
		case 0x25: // reg => reg
#ifdef VM_DEBUG_PRINT
			printf("addfrr %f, %f\n", OPRSSEREG(0), OPRSSEREG(1));
#endif
			OPRSSEREG(1) += OPRSSEREG(0);
			break;
		case 0x125: // reg => mem
#ifdef VM_DEBUG_PRINT
			printf("addfrm %f, %f\n", OPRSSEREG(0), OPRSSEMEM(1));
#endif
			OPRSSEMEM(1) += OPRSSEREG(0);
			break;
		case 0x225: // mem => reg
#ifdef VM_DEBUG_PRINT
			printf("addfmr %f, %f\n", OPRSSEMEM(0), OPRSSEREG(1));
#endif
			OPRSSEREG(1) += OPRSSEMEM(0);
			break;
		case 0x425:// mem => mem
#ifdef VM_DEBUG_PRINT
			printf("addfmm %f, %f\n", OPRSSEMEM(0), OPRSSEMEM(1));
#endif
			OPRSSEMEM(1) += OPRSSEMEM(0);
			break;


			/* subf   */
		case 0x26: // reg => reg
#ifdef VM_DEBUG_PRINT
			printf("subfrr %f, %f\n", OPRSSEREG(0), OPRSSEREG(1));
#endif
			OPRSSEREG(1) -= OPRSSEREG(0);
			break;
		case 0x126: // reg => mem
#ifdef VM_DEBUG_PRINT
			printf("subfrm %f, %f\n", OPRSSEREG(0), OPRSSEMEM(1));
#endif
			OPRSSEMEM(1) -= OPRSSEREG(0);
			break;
		case 0x226: // mem => reg
#ifdef VM_DEBUG_PRINT
			printf("subfmr %f, %f\n", OPRSSEMEM(0), OPRSSEREG(1));
#endif
			OPRSSEREG(1) -= OPRSSEMEM(0);
			break;
		case 0x426: // mem => mem
#ifdef VM_DEBUG_PRINT
			printf("subfmm %f, %f\n", OPRSSEMEM(0), OPRSSEMEM(1));
#endif
			OPRSSEMEM(1) -= OPRSSEMEM(0);
			break;


			/* mulf   */
		case 0x27: // reg => reg
#ifdef VM_DEBUG_PRINT
			printf("mulfrr %f, %f\n", OPRSSEREG(0), OPRSSEREG(1));
#endif
			OPRSSEREG(1) *= OPRSSEREG(0);
			break;
		case 0x127: // reg => mem
#ifdef VM_DEBUG_PRINT
			printf("mulfrm %f, %f\n", OPRSSEREG(0), OPRSSEMEM(1));
#endif
			OPRSSEMEM(1) *= OPRSSEREG(0);
			break;
		case 0x227: // mem => reg
#ifdef VM_DEBUG_PRINT
			printf("mulfmr %f, %f\n", OPRSSEMEM(0), OPRSSEREG(1));
#endif
			OPRSSEREG(1) *= OPRSSEMEM(0);
			break;
		case 0x427: // mem => mem
#ifdef VM_DEBUG_PRINT
			printf("mulfmm %f, %f\n", OPRSSEMEM(0), OPRSSEMEM(1));
#endif
			OPRSSEMEM(1) *= OPRSSEMEM(0);
			break;


			/* divf   */
		case 0x28: // reg => reg
#ifdef VM_DEBUG_PRINT
			printf("divfrr %f, %f\n", OPRSSEREG(0), OPRSSEREG(1));
#endif
			OPRSSEREG(1) /= OPRSSEREG(0);
			break;
		case 0x128: // reg => mem
#ifdef VM_DEBUG_PRINT
			printf("divfrm %f, %f\n", OPRSSEREG(0), OPRSSEMEM(1));
#endif
			OPRSSEMEM(1) /= OPRSSEREG(0);
			break;
		case 0x228: // mem => reg
#ifdef VM_DEBUG_PRINT
			printf("divfmr %f, %f\n", OPRSSEMEM(0), OPRSSEREG(1));
#endif
			OPRSSEREG(1) /= OPRSSEMEM(0);
			break;
		case 0x428: // mem => mem
#ifdef VM_DEBUG_PRINT
			printf("divfmm %f, %f\n", OPRSSEMEM(0), OPRSSEMEM(1));
#endif
			OPRSSEMEM(1) /= OPRSSEMEM(0);
			break;


			/* neg   */
		case 0x29: // reg
			OPRREG(0) = ~OPRREG(0) + 1;
#ifdef VM_DEBUG_PRINT
			printf("negr %d\n", OPRREG(0));
#endif
			break;
		case 0x229: // mem
			OPRMEM(0) = ~OPRMEM(0) + 1;
#ifdef VM_DEBUG_PRINT
			printf("negm %d\n", OPRMEM(0));
#endif
			break;

			/* cmpf   */
		case 0x2A: // reg, reg
			vm->mem->FLAGS = ((OPRSSEREG(1) == OPRSSEREG(0)) | (OPRSSEREG(1) > OPRSSEREG(0)) << 1);
#ifdef DVM_COMPARE_PAIRS
            compare_jump(inst_idx, &opr[1], vm->mem->FLAGS);
            TAKEN_BRANCH();
#endif
#ifdef VM_DEBUG_PRINT
			printf("cmpfrr %f, %f : flags %d\n", OPRSSEREG(0), OPRSSEREG(1), vm->mem->FLAGS);
#endif
			break;
		case 0x12A: // reg, mem
			vm->mem->FLAGS = ((OPRSSEMEM(1) == OPRSSEREG(0)) | (OPRSSEMEM(1) > OPRSSEREG(0)) << 1);
#ifdef VM_DEBUG_PRINT
			printf("cmpfrm %f, %f : flags %d\n", OPRSSEREG(0), OPRSSEMEM(1), vm->mem->FLAGS);
#endif
			break;
		case 0x22A: // mem, reg
			vm->mem->FLAGS = ((OPRSSEREG(1) == OPRSSEMEM(0)) | (OPRSSEREG(1) > OPRSSEMEM(0)) << 1);
#ifdef VM_DEBUG_PRINT
			printf("cmpfmr %f, %f : flags %d\n", OPRSSEMEM(0), OPRSSEREG(1), vm->mem->FLAGS);
#endif
			break;
		case 0x42A: // mem, mem
			vm->mem->FLAGS = ((OPRSSEMEM(1) == OPRSSEMEM(0)) | (OPRSSEMEM(1) > OPRSSEMEM(0)) << 1);
#ifdef VM_DEBUG_PRINT
			printf("cmpfmm %f, %f : flags %d\n", OPRSSEMEM(0), OPRSSEMEM(1), vm->mem->FLAGS);
#endif
			break;

			/* i2f */
		case 0x2F:	/* register => register*/
#ifdef VM_DEBUG_PRINT
			printf("i2frr %d, %f\n", OPRREG(0), OPRSSEREG(1));
#endif
			OPRSSEREG(1) = (float)OPRREG(0);
			break;
		case 0x12F:	/* register => memory*/
#ifdef VM_DEBUG_PRINT
			printf("i2frm %d, %f\n", OPRREG(0), OPRSSEMEM(1));
#endif
			OPRSSEMEM(1) = (float)OPRREG(0);
			break;
		case 0x22F:	/* memory => register */
#ifdef VM_DEBUG_PRINT
			printf("i2fmr %d, %f\n", OPRMEM(0), OPRSSEREG(1));
#endif
			OPRSSEREG(1) = (float)OPRMEM(0);
			break;
		case 0x42F:	/* memory => memory */
#ifdef VM_DEBUG_PRINT
			printf("i2fmm %d, %f\n", OPRMEM(0), OPRSSEMEM(1));
#endif
			OPRSSEMEM(1) = (float)OPRMEM(0);
			break;

			/* f2i */
		case 0x30:	/* register => register*/
#ifdef VM_DEBUG_PRINT
			printf("f2irr %f, %d\n", OPRSSEREG(0), OPRREG(1));
#endif
			CHECK_FLOAT(OPRSSEREG(0));
			OPRREG(1) = (int)OPRSSEREG(0);
			break;
		case 0x130:	/* register => memory*/
#ifdef VM_DEBUG_PRINT
			printf("f2irm %f, %d\n", OPRSSEREG(0), OPRMEM(1));
#endif
			CHECK_FLOAT(OPRSSEREG(0));
			OPRMEM(1) = (int)OPRSSEREG(0);
			break;
		case 0x230:	/* memory => register */
#ifdef VM_DEBUG_PRINT
			printf("f2imr %f, %d\n", OPRSSEMEM(0), OPRREG(1));
#endif
			CHECK_FLOAT(OPRSSEMEM(0));
			OPRREG(1) = (int)OPRSSEMEM(0);
			break;
		case 0x430:	/* memory => memory */
#ifdef VM_DEBUG_PRINT
			printf("f2imm %f, %d\n", OPRSSEMEM(0), OPRMEM(1));
#endif
			CHECK_FLOAT(OPRSSEMEM(0));
			OPRMEM(1) = (int)OPRSSEMEM(0);
			break;

			/* loc */
		case 0x31:
#ifdef VM_DEBUG_PRINT
			printf("loc %d, %d, %d, %d\n", opr[0].scale_or_dbgfid, opr[0].disp_or_dbgline, opr[0].is_memref_or_dbgcol, opr[1].scale_or_dbgfid);
#endif
			break;

		default:
#ifdef DVM_EMBEDDED
            dvm_trap("invalid opcode");
#endif
#ifdef VM_DEBUG_PRINT
			assert(0 && "invalid opcode");
			printf("invalid opcode %d at PC %d\n", opcode, *inst_idx);
#endif
			break;
		};
#ifdef DVM_TEST_STEP
		DVM_TEST_STEP(opcode, pc, *inst_idx + 1);
#endif

#ifdef VM_DEBUG_PRINT
		printf("eax : %d, ebx : %d, ecx : %d, edx : %d\n",
			vm->mem->registers[EAX].i32,
			vm->mem->registers[EBX].i32,
			vm->mem->registers[ECX].i32,
			vm->mem->registers[EDX].i32);
		printf("esi : %d, edi : %d, esp : %d, ebp : %d\n",
			vm->mem->registers[ESI].i32,
			vm->mem->registers[EDI].i32,
			vm->mem->registers[ESP].i32,
			vm->mem->registers[EBP].i32);
		printf("eip : %d, r08 : %d, r09 : %d, r10 : %d\n",
			vm->mem->registers[EIP].i32,
			vm->mem->registers[R08].i32,
			vm->mem->registers[R09].i32,
			vm->mem->registers[R10].i32);
		printf("r11 : %d, r12 : %d, r13 : %d, r14 : %d\n",
			vm->mem->registers[R11].i32,
			vm->mem->registers[R12].i32,
			vm->mem->registers[R13].i32,
			vm->mem->registers[R14].i32);
		printf("flg : %d\n", vm->mem->FLAGS);
		printf("=======================================\n");
#endif
	}
}

/* 디버그용 실행 loop */
#ifdef DVM_JIT_HOOKS
static void dvm_run_loop(dvm_ctx *vm) {
    if (vm->jit && !vm->tasks && (vm->jit->map || vm->jit->options.budget))
        dvm_run_loop_impl(vm, 1);
    else
        dvm_run_loop_impl(vm, 0);
}
#elif defined(LJ_HOOKS)
static void dvm_run_loop(dvm_ctx *vm) {
    if (!vm->lj || vm->lj->stats.disabled || vm->tasks || vm->debug)
        dvm_run_loop_impl(vm, LJ_OFF, 0);
    else if (vm->lj->opt.mode == LJ_PROFILE) {
#ifndef DVM_EMBEDDED
        if (!vm->lj->explicit_pc) dvm_run_loop_impl(vm, LJ_PROFILE, 1);
        else
#endif
            dvm_run_loop_impl(vm, LJ_PROFILE, 0);
        lj_profile_finish(vm);
    } else dvm_run_loop_impl(vm, LJ_AUTO, 0);
}
#endif

static void dvm_debug_run_loop(dvm_ctx* vm, dvm_debug_loc_info* loc_info, int debug_option, int call_depth) {
	int* inst_idx = &vm->mem->registers[EIP].i32; // eip
	//*inst_idx = vm->prog->start;

	/*
	상황 1 : 레지스터 => 레지스터
	상황 2 : 레지스터 => 메모리
	상황 3 : 메모리 => 레지스터
	상황 4 : 메모리 => 메모리
	*/
	dvm_operand* opr;

	int debug_exit = 0; /* 디버그 exit 여부 */
	/*inst operand[0], operand[1]*/
	for (; vm->prog->instr[*inst_idx] != -0x1; ++(*inst_idx)) {
        if (vm->tasks && (da_error(vm->tasks) || !vm->remaining || !--vm->remaining)) return;
		debug_exit = 0;
		opr = vm->prog->operands[*inst_idx];
		switch (vm->prog->instr[*inst_idx]) {
		case 0x0:/* nop */
			break;
		case 0x1:/* int : interupt (unimplemented) */
			break;

			/* movi */
		case 0x2:	/* register => register*/
#ifdef VM_DEBUG_PRINT
			printf("movirr %d, %d\n", OPRREG(0), OPRREG(1));
#endif
			OPRREG(1) = OPRREG(0);
			break;
		case 0x102:	/* register => memory*/
#ifdef VM_DEBUG_PRINT
			printf("movirm %d, %d\n", OPRREG(0), OPRMEM(1));
#endif
			OPRMEM(1) = OPRREG(0);
			break;
		case 0x202:	/* memory => register */
#ifdef VM_DEBUG_PRINT
			printf("movimr %d, %d\n", OPRMEM(0), OPRREG(1));
#endif
			OPRREG(1) = OPRMEM(0);
			break;
		case 0x402:	/* memory => memory */
#ifdef VM_DEBUG_PRINT
			printf("movimm %d, %d\n", OPRMEM(0), OPRMEM(1));
#endif
			OPRMEM(1) = OPRMEM(0);
			break;

			/* push  */
		case 0x3:	/*register*/
#ifdef VM_DEBUG_PRINT
			printf("pushr %d\n", OPRREG(0));
#endif
			VM_STACK_PUSH(OPRREG(0));
			break;
		case 0x203:	/*memory*/
#ifdef VM_DEBUG_PRINT
			printf("pushm %d\n", OPRMEM(0));
#endif
			VM_STACK_PUSH(OPRMEM(0));
			break;


			/* pop   */
		case 0x4:/*register*/
			VM_STACK_POP(OPRREG(0));
#ifdef VM_DEBUG_PRINT
			printf("popr %d\n", OPRREG(0));
#endif
			break;
		case 0x204:/*memory*/
			VM_STACK_POP(OPRMEM(0));
#ifdef VM_DEBUG_PRINT
			printf("popm %d\n", OPRMEM(0));
#endif
			break;


			/* pushf */
		case 0x5:/*register*/
#ifdef VM_DEBUG_PRINT
			printf("pushfr %d\n", vm->mem->FLAGS);
#endif
			VM_STACK_PUSH(vm->mem->FLAGS);
			break;

			/* popf  */
		case 0x6:/*register*/
			VM_STACK_POP(OPRREG(0));
#ifdef VM_DEBUG_PRINT
			printf("popfr %d\n", OPRREG(0));
#endif
			break;
		case 0x206:/*memory*/
			VM_STACK_POP(OPRMEM(0));
#ifdef VM_DEBUG_PRINT
			printf("popfm %d\n", OPRMEM(0));
#endif
			break;

			/* inc   */
		case 0x7:
			++(OPRREG(0));
#ifdef VM_DEBUG_PRINT
			printf("incr %d\n", OPRREG(0));
#endif
			break;
		case 0x207:
			++(OPRMEM(0));
#ifdef VM_DEBUG_PRINT
			printf("incm %d\n", OPRMEM(0));
#endif
			break;

			/* dec   */
		case 0x8:
			--(OPRREG(0));
#ifdef VM_DEBUG_PRINT
			printf("decr %d\n", OPRREG(0));
#endif
			break;
		case 0x208:
			--(OPRMEM(0));
#ifdef VM_DEBUG_PRINT
			printf("decm %d\n", OPRMEM(0));
#endif
			break;

			/* addi   */
		case 0x9: // reg => reg
#ifdef VM_DEBUG_PRINT
			printf("addirr %d, %d\n", OPRREG(0), OPRREG(1));
#endif
			OPRREG(1) += OPRREG(0);
			break;
		case 0x109: // reg => mem
#ifdef VM_DEBUG_PRINT
			printf("addirm %d, %d\n", OPRREG(0), OPRMEM(1));
#endif
			OPRMEM(1) += OPRREG(0);
			break;
		case 0x209: // mem => reg
#ifdef VM_DEBUG_PRINT
			printf("addimr %d, %d\n", OPRMEM(0), OPRREG(1));
#endif
			OPRREG(1) += OPRMEM(0);
			break;
		case 0x409:// mem => mem
#ifdef VM_DEBUG_PRINT
			printf("addimm %d, %d\n", OPRMEM(0), OPRMEM(1));
#endif
			OPRMEM(1) += OPRMEM(0);
			break;

			/* subi   */
		case 0xA: // reg => reg
#ifdef VM_DEBUG_PRINT
			printf("subirr %d, %d\n", OPRREG(0), OPRREG(1));
#endif
			OPRREG(1) -= OPRREG(0);
			break;
		case 0x10A: // reg => mem
#ifdef VM_DEBUG_PRINT
			printf("subirm %d, %d\n", OPRREG(0), OPRMEM(1));
#endif
			OPRMEM(1) -= OPRREG(0);
			break;
		case 0x20A: // mem => reg
#ifdef VM_DEBUG_PRINT
			printf("subimr %d, %d\n", OPRMEM(0), OPRREG(1));
#endif
			OPRREG(1) -= OPRMEM(0);
			break;
		case 0x40A: // mem => mem
#ifdef VM_DEBUG_PRINT
			printf("subimm %d, %d\n", OPRMEM(0), OPRMEM(1));
#endif
			OPRMEM(1) -= OPRMEM(0);
			break;

			/* muli   */
		case 0xB: // reg => reg
#ifdef VM_DEBUG_PRINT
			printf("mulirr %d, %d\n", OPRREG(0), OPRREG(1));
#endif
			OPRREG(1) *= OPRREG(0);
			break;
		case 0x10B: // reg => mem
#ifdef VM_DEBUG_PRINT
			printf("mulirm %d, %d\n", OPRREG(0), OPRMEM(1));
#endif
			OPRMEM(1) *= OPRREG(0);
			break;
		case 0x20B: // mem => reg
#ifdef VM_DEBUG_PRINT
			printf("mulimr %d, %d\n", OPRMEM(0), OPRREG(1));
#endif
			OPRREG(1) *= OPRMEM(0);
			break;
		case 0x40B: // mem => mem
#ifdef VM_DEBUG_PRINT
			printf("mulimm %d, %d\n", OPRMEM(0), OPRMEM(1));
#endif
			OPRMEM(1) *= OPRMEM(0);
			break;

			/* divi   */
		case 0xC: // reg => reg
#ifdef VM_DEBUG_PRINT
			printf("divirr %d, %d\n", OPRREG(0), OPRREG(1));
#endif
			OPRREG(1) /= OPRREG(0);
			break;
		case 0x10C: // reg => mem
#ifdef VM_DEBUG_PRINT
			printf("divirm %d, %d\n", OPRREG(0), OPRMEM(1));
#endif
			OPRMEM(1) /= OPRREG(0);
			break;
		case 0x20C: // mem => reg
#ifdef VM_DEBUG_PRINT
			printf("divimr %d, %d\n", OPRMEM(0), OPRREG(1));
#endif
			OPRREG(1) /= OPRMEM(0);
			break;
		case 0x40C: // mem => mem
#ifdef VM_DEBUG_PRINT
			printf("divimm %d, %d\n", OPRMEM(0), OPRMEM(1));
#endif
			OPRMEM(1) /= OPRMEM(0);
			break;

			/* mod   */
		case 0xD: // reg => reg
#ifdef VM_DEBUG_PRINT
			printf("modirr %d, %d\n", OPRREG(0), OPRREG(1));
#endif
			vm->mem->remainder = OPRREG(1) % OPRREG(0);
			break;
		case 0x10D: // reg => mem
#ifdef VM_DEBUG_PRINT
			printf("modirm %d, %d\n", OPRREG(0), OPRMEM(1));
#endif
			vm->mem->remainder = OPRMEM(1) % OPRREG(0);
			break;
		case 0x20D: // mem => reg
#ifdef VM_DEBUG_PRINT
			printf("modimr %d, %d\n", OPRMEM(0), OPRREG(1));
#endif
			vm->mem->remainder = OPRREG(1) % OPRMEM(0);
			break;
		case 0x40D: // mem => mem
#ifdef VM_DEBUG_PRINT
			printf("modimm %d, %d\n", OPRMEM(0), OPRMEM(1));
#endif
			vm->mem->remainder = OPRMEM(1) % OPRMEM(0);
			break;

			/* rem   */
		case 0xE: // reg
			OPRREG(0) = vm->mem->remainder;
#ifdef VM_DEBUG_PRINT
			printf("remr %d\n", OPRREG(0));
#endif
			break;
		case 0x20E: // mem
			OPRMEM(0) = vm->mem->remainder;
#ifdef VM_DEBUG_PRINT
			printf("remm %d\n", OPRMEM(0));
#endif
			break;

			/* not   */
		case 0xF: // reg
			OPRREG(0) = ~OPRREG(0);
#ifdef VM_DEBUG_PRINT
			printf("notr %d\n", OPRREG(0));
#endif
			break;
		case 0x20F: // mem
			OPRMEM(0) = ~OPRMEM(0);
#ifdef VM_DEBUG_PRINT
			printf("notm %d\n", OPRMEM(0));
#endif
			break;

			/* xor   */
		case 0x10: // reg => reg
			OPRREG(1) ^= OPRREG(0);
#ifdef VM_DEBUG_PRINT
			printf("xorrr %d, %d\n", OPRREG(0), OPRREG(1));
#endif
			break;
		case 0x110: // reg => mem
			OPRMEM(1) ^= OPRREG(0);
#ifdef VM_DEBUG_PRINT
			printf("xorrm %d, %d\n", OPRREG(0), OPRMEM(1));
#endif
			break;
		case 0x210: // mem => reg
			OPRREG(1) ^= OPRMEM(0);
#ifdef VM_DEBUG_PRINT
			printf("xormr %d, %d\n", OPRMEM(0), OPRREG(1));
#endif
			break;
		case 0x410: // mem => mem
			OPRMEM(1) ^= OPRMEM(0);
#ifdef VM_DEBUG_PRINT
			printf("xormm %d, %d\n", OPRMEM(0), OPRMEM(1));
#endif
			break;

			/* or    */
		case 0x11: // reg => reg
			OPRREG(1) |= OPRREG(0);
#ifdef VM_DEBUG_PRINT
			printf("orrr %d, %d\n", OPRREG(0), OPRREG(1));
#endif
			break;
		case 0x111: // reg => mem
			OPRMEM(1) |= OPRREG(0);
#ifdef VM_DEBUG_PRINT
			printf("orrm %d, %d\n", OPRREG(0), OPRMEM(1));
#endif
			break;
		case 0x211: // mem => reg
			OPRREG(1) |= OPRMEM(0);
#ifdef VM_DEBUG_PRINT
			printf("ormr %d, %d\n", OPRMEM(0), OPRREG(1));
#endif
			break;
		case 0x411: // mem => mem
			OPRMEM(1) |= OPRMEM(0);
#ifdef VM_DEBUG_PRINT
			printf("ormm %d, %d\n", OPRMEM(0), OPRMEM(1));
#endif
			break;

			/* and   */
		case 0x12: // reg => reg
			OPRREG(1) &= OPRREG(0);
#ifdef VM_DEBUG_PRINT
			printf("andrr %d, %d\n", OPRREG(0), OPRREG(1));
#endif
			break;
		case 0x112: // reg => mem
			OPRMEM(1) &= OPRREG(0);
#ifdef VM_DEBUG_PRINT
			printf("andrm %d, %d\n", OPRREG(0), OPRMEM(1));
#endif
			break;
		case 0x212: // mem => reg
			OPRREG(1) &= OPRMEM(0);
#ifdef VM_DEBUG_PRINT
			printf("andmr %d, %d\n", OPRMEM(0), OPRREG(1));
#endif
			break;
		case 0x412: // mem => mem
			OPRMEM(1) &= OPRMEM(0);
#ifdef VM_DEBUG_PRINT
			printf("andmm %d, %d\n", OPRMEM(0), OPRMEM(1));
#endif
			break;

			/* shl   */
		case 0x13: // reg => reg
			OPRREG(1) <<= OPRREG(0);
#ifdef VM_DEBUG_PRINT
			printf("shlrr %d, %d\n", OPRREG(0), OPRREG(1));
#endif
			break;
		case 0x113: // reg => mem
			OPRMEM(1) <<= OPRREG(0);
#ifdef VM_DEBUG_PRINT
			printf("shlrm %d, %d\n", OPRREG(0), OPRMEM(1));
#endif
			break;
		case 0x213: // mem => reg
			OPRREG(1) <<= OPRMEM(0);
#ifdef VM_DEBUG_PRINT
			printf("shlmr %d, %d\n", OPRMEM(0), OPRREG(1));
#endif
			break;
		case 0x413: // mem => mem
			OPRMEM(1) <<= OPRMEM(0);
#ifdef VM_DEBUG_PRINT
			printf("shlmm %d, %d\n", OPRMEM(0), OPRMEM(1));
#endif
			break;

			/* shr   */
		case 0x14: // reg => reg
			OPRREG(1) >>= OPRREG(0);
#ifdef VM_DEBUG_PRINT
			printf("shrrr %d, %d\n", OPRREG(0), OPRREG(1));
#endif
			break;
		case 0x114: // reg => mem
			OPRMEM(1) >>= OPRREG(0);
#ifdef VM_DEBUG_PRINT
			printf("shrrm %d, %d\n", OPRREG(0), OPRMEM(1));
#endif
			break;
		case 0x214: // mem => reg
			OPRREG(1) >>= OPRMEM(0);
#ifdef VM_DEBUG_PRINT
			printf("shrmr %d, %d\n", OPRMEM(0), OPRREG(1));
#endif
			break;
		case 0x414: // mem => mem
			OPRMEM(1) >>= OPRMEM(0);
#ifdef VM_DEBUG_PRINT
			printf("shrmm %d, %d\n", OPRMEM(0), OPRMEM(1));
#endif
			break;

			/* cmpi   */
		case 0x15: // reg, reg
			vm->mem->FLAGS = ((OPRREG(1) == OPRREG(0)) | (OPRREG(1) > OPRREG(0)) << 1);
#ifdef VM_DEBUG_PRINT
			printf("cmpirr %d, %d : flags %d\n", OPRREG(0), OPRREG(1), vm->mem->FLAGS);
#endif
			break;
		case 0x115: // reg, mem
			vm->mem->FLAGS = ((OPRMEM(1) == OPRREG(0)) | (OPRMEM(1) > OPRREG(0)) << 1);
#ifdef VM_DEBUG_PRINT
			printf("cmpirm %d, %d : flags %d\n", OPRREG(0), OPRMEM(1), vm->mem->FLAGS);
#endif
			break;
		case 0x215: // mem, reg
			vm->mem->FLAGS = ((OPRREG(1) == OPRMEM(0)) | (OPRREG(1) > OPRMEM(0)) << 1);
#ifdef VM_DEBUG_PRINT
			printf("cmpimr %d, %d : flags %d\n", OPRMEM(0), OPRREG(1), vm->mem->FLAGS);
#endif
			break;
		case 0x415: // mem, mem
			vm->mem->FLAGS = ((OPRMEM(1) == OPRMEM(0)) | (OPRMEM(1) > OPRMEM(0)) << 1);
#ifdef VM_DEBUG_PRINT
			printf("cmpimm %d, %d : flags %d\n", OPRMEM(0), OPRMEM(1), vm->mem->FLAGS);
#endif
			break;

			/* call	 */
		case 0x417:
			/* 외부 함수
			* ex) call printf
			*/
#ifdef VM_DEBUG_PRINT
			printf("call_ex eip %d\n", *inst_idx);
#endif
			call_external_func(vm, OPRREG(0));
			break;
		case 0x17:
			/* 내부 함수 직접 호출
			* ex) call sum
			*/
			VM_STACK_PUSH(*inst_idx);
			istack_push(vm->debug->call_stack, OPRREG(0)); /* 디버그용 호출 스택 정보 저장 */
#ifdef VM_DEBUG_PRINT
			printf("call_in eip %d\n", *inst_idx);
#endif
			/* jmp	 */
		case 0x16: // label 로 jump
#ifdef VM_DEBUG_PRINT
			printf("jmpr %d\n", OPRREG(0));
#endif
			*inst_idx = OPRREG(0) - 1;
			break;

		case 0x217: // indirect function call
			/*
			* 내부 함수 간접 호출. vtable 함수 호출시 사용
			* ex) call (%eax)  #
			*/
			VM_STACK_PUSH(*inst_idx);
			*inst_idx = OPRMEM(0) - 1;
			istack_push(vm->debug->call_stack, OPRMEM(0)); /* 디버그용 호출 스택 정보 저장 */
#ifdef VM_DEBUG_PRINT
			printf("call_ind eip %d\n", *inst_idx);
#endif
			break;
			
		case 0x216: /* jmp mem */
#ifdef VM_DEBUG_PRINT
			printf("jmpm %d\n", OPRMEM(0));
#endif
			*inst_idx = OPRMEM(0) - 1;
			break;

			/* ret  */
		case 0x18: // 
#ifdef VM_DEBUG_PRINT
			printf("ret eip : %d\n", *inst_idx);
#endif
			VM_STACK_POP(*inst_idx);
			istack_pop(vm->debug->call_stack);
			break;

			/* je    */
		case 0x19: // reg
			*inst_idx = (vm->mem->FLAGS & 0x1) ? OPRREG(0) - 1 : *inst_idx;
#ifdef VM_DEBUG_PRINT
			printf("jer label : %d, eip : %d, flags : %d \n", OPRREG(0), *inst_idx, vm->mem->FLAGS);
#endif
			break;
		case 0x219: // mem
			*inst_idx = (vm->mem->FLAGS & 0x1) ? OPRMEM(0) - 1 : *inst_idx;
#ifdef VM_DEBUG_PRINT
			printf("jem label : %d, eip : %d, flags : %d \n", OPRMEM(0), *inst_idx, vm->mem->FLAGS);
#endif
			break;

			/* jz    */
		case 0x22: // jz
			*inst_idx = (vm->mem->FLAGS & 0x1) ? OPRREG(0) - 1 : *inst_idx;
#ifdef VM_DEBUG_PRINT
			printf("jzr label : %d, eip : %d, flags : %d \n", OPRREG(0), *inst_idx, vm->mem->FLAGS);
#endif
			break;
		case 0x222: // jz
			*inst_idx = (vm->mem->FLAGS & 0x1) ? OPRMEM(0) - 1 : *inst_idx;
#ifdef VM_DEBUG_PRINT
			printf("jzm label : %d, eip : %d, flags : %d \n", OPRMEM(0), *inst_idx, vm->mem->FLAGS);
#endif
			break;

			/* jne   */
		case 0x1A: // reg
			*inst_idx = (!(vm->mem->FLAGS & 0x1)) ? OPRREG(0) - 1 : *inst_idx;
#ifdef VM_DEBUG_PRINT
			printf("jner label : %d, eip : %d, flags : %d \n", OPRREG(0), *inst_idx, vm->mem->FLAGS);
#endif
			break;
		case 0x21A: // mem
			*inst_idx = (!(vm->mem->FLAGS & 0x1)) ? OPRMEM(0) - 1 : *inst_idx;
#ifdef VM_DEBUG_PRINT
			printf("jnem label : %d, eip : %d, flags : %d \n", OPRMEM(0), *inst_idx, vm->mem->FLAGS);
#endif
			break;

			/* jnz   */
		case 0x23: // jnz
			*inst_idx = (!(vm->mem->FLAGS & 0x1)) ? OPRREG(0) - 1 : *inst_idx;
#ifdef VM_DEBUG_PRINT
			printf("jnzr label : %d, eip : %d, flags : %d \n", OPRREG(0), *inst_idx, vm->mem->FLAGS);
#endif
			break;
		case 0x223: // jnz
			*inst_idx = (!(vm->mem->FLAGS & 0x1)) ? OPRMEM(0) - 1 : *inst_idx;
#ifdef VM_DEBUG_PRINT
			printf("jnzm label : %d, eip : %d, flags : %d \n", OPRMEM(0), *inst_idx, vm->mem->FLAGS);
#endif
			break;

			/* jg, ja */
		case 0x2E: // ja reg
		case 0x1B: // reg
			*inst_idx = (vm->mem->FLAGS & 0x2) ? OPRREG(0) - 1 : *inst_idx;
#ifdef VM_DEBUG_PRINT
			printf("jgr label : %d, eip : %d, flags : %d \n", OPRREG(0), *inst_idx, vm->mem->FLAGS);
#endif
			break;
		case 0x22E: // ja mem
		case 0x21B: // mem
			*inst_idx = (vm->mem->FLAGS & 0x2) ? OPRMEM(0) - 1 : *inst_idx;
#ifdef VM_DEBUG_PRINT
			printf("jgm label : %d, eip : %d, flags : %d \n", OPRMEM(0), *inst_idx, vm->mem->FLAGS);
#endif
			break;

			/* jge, jae   */
		case 0x2D: // jae reg
		case 0x1C: // reg
			*inst_idx = (vm->mem->FLAGS & 0x3) ? OPRREG(0) - 1 : *inst_idx;
#ifdef VM_DEBUG_PRINT
			printf("jger label : %d, eip : %d, flags : %d \n", OPRREG(0), *inst_idx, vm->mem->FLAGS);
#endif
			break;
		case 0x22D: // jae mem
		case 0x21C: // mem
			*inst_idx = (vm->mem->FLAGS & 0x3) ? OPRMEM(0) - 1 : *inst_idx;
#ifdef VM_DEBUG_PRINT
			printf("jgem label : %d, eip : %d, flags : %d \n", OPRMEM(0), *inst_idx, vm->mem->FLAGS);
#endif
			break;

			/* jl, jb */
		case 0x2C: // jb reg
		case 0x1D: // reg
			*inst_idx = (!(vm->mem->FLAGS & 0x3)) ? OPRREG(0) - 1 : *inst_idx;
#ifdef VM_DEBUG_PRINT
			printf("jlr label : %d, eip : %d, flags : %d \n", OPRREG(0), *inst_idx, vm->mem->FLAGS);
#endif
			break;
		case 0x22C: // jb mem
		case 0x21D: // mem
			*inst_idx = (!(vm->mem->FLAGS & 0x3)) ? OPRMEM(0) - 1 : *inst_idx;
#ifdef VM_DEBUG_PRINT
			printf("jlm label : %d, eip : %d, flags : %d \n", OPRMEM(0), *inst_idx, vm->mem->FLAGS);
#endif
			break;

			/* jle, jbe */
		case 0x2B: // jbe reg
		case 0x1E: // reg
			*inst_idx = (!(vm->mem->FLAGS & 0x2)) ? OPRREG(0) - 1 : *inst_idx;
#ifdef VM_DEBUG_PRINT
			printf("jler labe1l : %d, eip : %d, flags : %d \n", OPRREG(0), *inst_idx, vm->mem->FLAGS);
#endif
			break;
		case 0x22B: // jbe mem
		case 0x21E: // mem
			*inst_idx = (!(vm->mem->FLAGS & 0x2)) ? OPRMEM(0) - 1 : *inst_idx;
#ifdef VM_DEBUG_PRINT
			printf("jlem label : %d, eip : %d, flags : %d \n", OPRMEM(0), *inst_idx, vm->mem->FLAGS);
#endif
			break;

			/* leave */
		case 0x1F:
#ifdef VM_DEBUG_PRINT
			printf("laeve esp : %d, ebp : %d\n", vm->mem->registers[ESP].i32, vm->mem->registers[EBP].i32);
#endif
			// mov %ebp, %esp
			vm->mem->registers[ESP].i32 = vm->mem->registers[EBP].i32;
			// pop %ebp
			VM_STACK_POP(vm->mem->registers[EBP].i32);
			break;

			/* lea */
		case 0x20: // 주소를 reg 에 넣음
#ifdef VM_DEBUG_PRINT
			printf("lear %d, %d\n", OPRMEMREF(0), OPRREG(1));
#endif
			OPRREG(1) = OPRMEMREF(0);
			break;

		case 0x220: // 주소를 reg 에 넣음
#ifdef VM_DEBUG_PRINT
			printf("leam %d, %d\n", OPRMEMREF(0), OPRREG(1));
#endif
			OPRREG(1) = OPRMEMREF(0);
			break;

			/* prn   */
		case 0x21:
#ifdef VM_DEBUG_PRINT
			printf("prn %d\n", OPRREG(0));
#endif
			putchar(OPRREG(0));
			break;

			/* movf */
		case 0x24:	/* register => register*/
#ifdef VM_DEBUG_PRINT
			printf("movfrr %f, %f\n", OPRSSEREG(0), OPRSSEREG(1));
#endif
			OPRSSEREG(1) = OPRSSEREG(0);
			break;
		case 0x124:	/* register => memory*/
#ifdef VM_DEBUG_PRINT
			printf("movfrm %f, %f\n", OPRSSEREG(0), OPRSSEMEM(1));
#endif
			OPRSSEMEM(1) = OPRSSEREG(0);
			break;
		case 0x224:	/* memory => register */
#ifdef VM_DEBUG_PRINT
			printf("movfmr %f, %f\n", OPRSSEMEM(0), OPRSSEREG(1));
#endif
			OPRSSEREG(1) = OPRSSEMEM(0);
			break;
		case 0x424:	/* memory => memory */
#ifdef VM_DEBUG_PRINT
			printf("movfmm %f, %f\n", OPRSSEMEM(0), OPRSSEMEM(1));
#endif
			OPRSSEMEM(1) = OPRSSEMEM(0);
			break;


			/* addf   */
		case 0x25: // reg => reg
#ifdef VM_DEBUG_PRINT
			printf("addfrr %f, %f\n", OPRSSEREG(0), OPRSSEREG(1));
#endif
			OPRSSEREG(1) += OPRSSEREG(0);
			break;
		case 0x125: // reg => mem
#ifdef VM_DEBUG_PRINT
			printf("addfrm %f, %f\n", OPRSSEREG(0), OPRSSEMEM(1));
#endif
			OPRSSEMEM(1) += OPRSSEREG(0);
			break;
		case 0x225: // mem => reg
#ifdef VM_DEBUG_PRINT
			printf("addfmr %f, %f\n", OPRSSEMEM(0), OPRSSEREG(1));
#endif
			OPRSSEREG(1) += OPRSSEMEM(0);
			break;
		case 0x425:// mem => mem
#ifdef VM_DEBUG_PRINT
			printf("addfmm %f, %f\n", OPRSSEMEM(0), OPRSSEMEM(1));
#endif
			OPRSSEMEM(1) += OPRSSEMEM(0);
			break;


			/* subf   */
		case 0x26: // reg => reg
#ifdef VM_DEBUG_PRINT
			printf("subfrr %f, %f\n", OPRSSEREG(0), OPRSSEREG(1));
#endif
			OPRSSEREG(1) -= OPRSSEREG(0);
			break;
		case 0x126: // reg => mem
#ifdef VM_DEBUG_PRINT
			printf("subfrm %f, %f\n", OPRSSEREG(0), OPRSSEMEM(1));
#endif
			OPRSSEMEM(1) -= OPRSSEREG(0);
			break;
		case 0x226: // mem => reg
#ifdef VM_DEBUG_PRINT
			printf("subfmr %f, %f\n", OPRSSEMEM(0), OPRSSEREG(1));
#endif
			OPRSSEREG(1) -= OPRSSEMEM(0);
			break;
		case 0x426: // mem => mem
#ifdef VM_DEBUG_PRINT
			printf("subfmm %f, %f\n", OPRSSEMEM(0), OPRSSEMEM(1));
#endif
			OPRSSEMEM(1) -= OPRSSEMEM(0);
			break;


			/* mulf   */
		case 0x27: // reg => reg
#ifdef VM_DEBUG_PRINT
			printf("mulfrr %f, %f\n", OPRSSEREG(0), OPRSSEREG(1));
#endif
			OPRSSEREG(1) *= OPRSSEREG(0);
			break;
		case 0x127: // reg => mem
#ifdef VM_DEBUG_PRINT
			printf("mulfrm %f, %f\n", OPRSSEREG(0), OPRSSEMEM(1));
#endif
			OPRSSEMEM(1) *= OPRSSEREG(0);
			break;
		case 0x227: // mem => reg
#ifdef VM_DEBUG_PRINT
			printf("mulfmr %f, %f\n", OPRSSEMEM(0), OPRSSEREG(1));
#endif
			OPRSSEREG(1) *= OPRSSEMEM(0);
			break;
		case 0x427: // mem => mem
#ifdef VM_DEBUG_PRINT
			printf("mulfmm %f, %f\n", OPRSSEMEM(0), OPRSSEMEM(1));
#endif
			OPRSSEMEM(1) *= OPRSSEMEM(0);
			break;


			/* divf   */
		case 0x28: // reg => reg
#ifdef VM_DEBUG_PRINT
			printf("divfrr %f, %f\n", OPRSSEREG(0), OPRSSEREG(1));
#endif
			OPRSSEREG(1) /= OPRSSEREG(0);
			break;
		case 0x128: // reg => mem
#ifdef VM_DEBUG_PRINT
			printf("divfrm %f, %f\n", OPRSSEREG(0), OPRSSEMEM(1));
#endif
			OPRSSEMEM(1) /= OPRSSEREG(0);
			break;
		case 0x228: // mem => reg
#ifdef VM_DEBUG_PRINT
			printf("divfmr %f, %f\n", OPRSSEMEM(0), OPRSSEREG(1));
#endif
			OPRSSEREG(1) /= OPRSSEMEM(0);
			break;
		case 0x428: // mem => mem
#ifdef VM_DEBUG_PRINT
			printf("divfmm %f, %f\n", OPRSSEMEM(0), OPRSSEMEM(1));
#endif
			OPRSSEMEM(1) /= OPRSSEMEM(0);
			break;


			/* neg   */
		case 0x29: // reg
			OPRREG(0) = ~OPRREG(0) + 1;
#ifdef VM_DEBUG_PRINT
			printf("negr %d\n", OPRREG(0));
#endif
			break;
		case 0x229: // mem
			OPRMEM(0) = ~OPRMEM(0) + 1;
#ifdef VM_DEBUG_PRINT
			printf("negm %d\n", OPRMEM(0));
#endif
			break;

			/* cmpf   */
		case 0x2A: // reg, reg
			vm->mem->FLAGS = ((OPRSSEREG(1) == OPRSSEREG(0)) | (OPRSSEREG(1) > OPRSSEREG(0)) << 1);
#ifdef VM_DEBUG_PRINT
			printf("cmpfrr %f, %f : flags %d\n", OPRSSEREG(0), OPRSSEREG(1), vm->mem->FLAGS);
#endif
			break;
		case 0x12A: // reg, mem
			vm->mem->FLAGS = ((OPRSSEMEM(1) == OPRSSEREG(0)) | (OPRSSEMEM(1) > OPRSSEREG(0)) << 1);
#ifdef VM_DEBUG_PRINT
			printf("cmpfrm %f, %f : flags %d\n", OPRSSEREG(0), OPRSSEMEM(1), vm->mem->FLAGS);
#endif
			break;
		case 0x22A: // mem, reg
			vm->mem->FLAGS = ((OPRSSEREG(1) == OPRSSEMEM(0)) | (OPRSSEREG(1) > OPRSSEMEM(0)) << 1);
#ifdef VM_DEBUG_PRINT
			printf("cmpfmr %f, %f : flags %d\n", OPRSSEMEM(0), OPRSSEREG(1), vm->mem->FLAGS);
#endif
			break;
		case 0x42A: // mem, mem
			vm->mem->FLAGS = ((OPRSSEMEM(1) == OPRSSEMEM(0)) | (OPRSSEMEM(1) > OPRSSEMEM(0)) << 1);
#ifdef VM_DEBUG_PRINT
			printf("cmpfmm %f, %f : flags %d\n", OPRSSEMEM(0), OPRSSEMEM(1), vm->mem->FLAGS);
#endif
			break;

			/* i2f */
		case 0x2F:	/* register => register*/
#ifdef VM_DEBUG_PRINT
			printf("i2frr %d, %f\n", OPRREG(0), OPRSSEREG(1));
#endif
			OPRSSEREG(1) = (float)OPRREG(0);
			break;
		case 0x12F:	/* register => memory*/
#ifdef VM_DEBUG_PRINT
			printf("i2frm %d, %f\n", OPRREG(0), OPRSSEMEM(1));
#endif
			OPRSSEMEM(1) = (float)OPRREG(0);
			break;
		case 0x22F:	/* memory => register */
#ifdef VM_DEBUG_PRINT
			printf("i2fmr %d, %f\n", OPRMEM(0), OPRSSEREG(1));
#endif
			OPRSSEREG(1) = (float)OPRMEM(0);
			break;
		case 0x42F:	/* memory => memory */
#ifdef VM_DEBUG_PRINT
			printf("i2fmm %d, %f\n", OPRMEM(0), OPRSSEMEM(1));
#endif
			OPRSSEMEM(1) = (float)OPRMEM(0);
			break;

			/* f2i */
		case 0x30:	/* register => register*/
#ifdef VM_DEBUG_PRINT
			printf("f2irr %f, %d\n", OPRSSEREG(0), OPRREG(1));
#endif
			OPRREG(1) = (int)OPRSSEREG(0);
			break;
		case 0x130:	/* register => memory*/
#ifdef VM_DEBUG_PRINT
			printf("f2irm %f, %d\n", OPRSSEREG(0), OPRMEM(1));
#endif
			OPRMEM(1) = (int)OPRSSEREG(0);
			break;
		case 0x230:	/* memory => register */
#ifdef VM_DEBUG_PRINT
			printf("f2imr %f, %d\n", OPRSSEMEM(0), OPRREG(1));
#endif
			OPRREG(1) = (int)OPRSSEMEM(0);
			break;
		case 0x430:	/* memory => memory */
#ifdef VM_DEBUG_PRINT
			printf("f2imm %f, %d\n", OPRSSEMEM(0), OPRMEM(1));
#endif
			OPRMEM(1) = (int)OPRSSEMEM(0);
			break;

			/* loc */
		case 0x31:
#ifdef VM_DEBUG_PRINT
			printf("loc %d, %d, %d, %d\n", opr[0].scale_or_dbgfid, opr[0].disp_or_dbgline, opr[0].is_memref_or_dbgcol, opr[1].scale_or_dbgfid);
#endif
			if (debug_option == DEBUG_RUN_STEP_OVER && (!vm->tasks || vm->step_task == da_current(vm->tasks))) {
				/* debug option 이 step over 일 경우에는 파라미터 loc_info 에 이전에 멈췄던 지점의 loc_info 가 들어있음. */
				if (loc_info && 
					loc_info->file_id == opr[0].scale_or_dbgfid && 
					loc_info->func_id == opr[1].scale_or_dbgfid &&
					call_depth == vm->debug->call_stack->top) {
					/* 1. 동일한 파일과 함수 그리고 호출스택 깊이를 가지고 있으면서 line 번호만 다르면 멈춘다.	*/
					debug_exit = 1;
				}

				if (call_depth > vm->debug->call_stack->top) {
					/* 2. 함수가 끝나서 상위 함수로 실행점이 이동하였을 경우 멈춘다. */
					debug_exit = 1;
				}
			}

			if (dvm_debug_is_break_point(vm->debug, opr[0].scale_or_dbgfid, opr[0].disp_or_dbgline)) {
				/* 3. Break Point 를 만나면 멈춘다. */
				debug_exit = 1;
			}

			if (debug_option == DEBUG_RUN_STEP_INTO) {
				/* 4. Step Into 의 경우 무조건 다음 loc 지점에서 멈춘다. */
				debug_exit = 1;
			}

			if (debug_exit) {
				if (loc_info) {
					loc_info->file_id = opr[0].scale_or_dbgfid;
					loc_info->line = opr[0].disp_or_dbgline;
					loc_info->col = opr[0].is_memref_or_dbgcol;
					loc_info->func_id = opr[1].scale_or_dbgfid;
					return;
				}
			}

			break;

		default:
#ifdef VM_DEBUG_PRINT
			assert(0 && "invalid opcode");
			printf("invalid opcode %d at PC %d\n", vm->prog->instr[*inst_idx], *inst_idx);
#endif
			break;
		};

#ifdef VM_DEBUG_PRINT
		printf("eax : %d, ebx : %d, ecx : %d, edx : %d\n",
			vm->mem->registers[EAX].i32,
			vm->mem->registers[EBX].i32,
			vm->mem->registers[ECX].i32,
			vm->mem->registers[EDX].i32);
		printf("esi : %d, edi : %d, esp : %d, ebp : %d\n",
			vm->mem->registers[ESI].i32,
			vm->mem->registers[EDI].i32,
			vm->mem->registers[ESP].i32,
			vm->mem->registers[EBP].i32);
		printf("eip : %d, r08 : %d, r09 : %d, r10 : %d\n",
			vm->mem->registers[EIP].i32,
			vm->mem->registers[R08].i32,
			vm->mem->registers[R09].i32,
			vm->mem->registers[R10].i32);
		printf("r11 : %d, r12 : %d, r13 : %d, r14 : %d\n",
			vm->mem->registers[R11].i32,
			vm->mem->registers[R12].i32,
			vm->mem->registers[R13].i32,
			vm->mem->registers[R14].i32);
		printf("flg : %d\n", vm->mem->FLAGS);
		printf("=======================================\n");
#endif
	}
}

#ifdef DVM_EMBEDDED
void dvm_run_embedded(dvm_ctx *vm) { dvm_run_loop(vm); }
#endif

void dvm_run(dvm_ctx* vm) {
	dvm_reset_stack(vm);
	dvm_mem_set_inst_ptr(vm->mem, vm->prog->start); /* 실행 위치를 main() 함수로 설정 */
	if (vm->debug && !vm->tasks) /* 디버그 모드 일 때는 main 함수를 call stack 의 첫번째로 넣음 */
		istack_push(vm->debug->call_stack, vm->prog->start);
	dvm_run_loop(vm);

	if (verbose)
		printf("done! \n");
}

int dvm_debug_run(dvm_ctx* vm, dvm_debug_loc_info* loc_info, int run_option, int call_depth) {
	dvm_debug_run_loop(vm, loc_info, run_option, call_depth);
	return dvm_mem_get_inst_ptr(vm->mem);
}


void dvm_vm_destroy(struct dvm_ctx *vm)
{
#ifdef DVM_ENABLE_JIT
    if (vm) dvm_jit_dispose(vm);
#endif
#ifdef DVM_ENABLE_LIGHTJIT
    if (vm) lj_dispose(vm);
#endif
    if (vm) da_free(vm->tasks);
	if (vm && vm->mem)
		dvm_mem_destroy(vm->mem);
	if (vm && vm->prog)
		dvm_prog_destroy(vm->prog);
	if (vm && vm->debug)
		dvm_debug_destroy(vm->debug);
	if (vm)
		free(vm);
}
