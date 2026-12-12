#include "dvm.h"

#include "x_allocator.h"

// 여기 중요!!! : 각각 할당할 수 있는 32byte, 128byte 의 최대 블럭 크기임.
// Maximum number of blocks for each size
#define MAX_32_BLOCKS   512
#define MAX_128_BLOCKS	128

// Define size of each block including meta data overhead
#define BLOCK_32_SIZE     32 + XALLOC_BLOCK_META_DATA_SIZE
#define BLOCK_128_SIZE    128 + XALLOC_BLOCK_META_DATA_SIZE

// Define individual fb_allocators
DVM_ALLOC_DEFINE(heap32, BLOCK_32_SIZE, MAX_32_BLOCKS)
DVM_ALLOC_DEFINE(heap128, BLOCK_128_SIZE, MAX_128_BLOCKS)

// An array of allocators sorted by smallest block first
static ALLOC_Allocator* allocators[] = {
	&heap32Obj,
	&heap128Obj
};

#define MAX_ALLOCATORS   (sizeof(allocators) / sizeof(allocators[0]))

static XAllocData self = { allocators, MAX_ALLOCATORS };

#ifdef __cplusplus
extern "C" {
#endif


	void dvm_mem_init_fheap() {
		// Initialize allocator module
		ALLOC_Init();
	}

	// 
	void dvm_mem_set_fheap(int heap_kind, uint8_t* heap_start) {
		if (heap_kind == HEAP_KIND_32)
			heap32Obj.pPool = heap_start;
		else if (heap_kind == HEAP_KIND_128)
			heap128Obj.pPool = heap_start;
	}

	int dvm_mem_get_fheap_size(int heap_kind) {
		if (heap_kind == HEAP_KIND_32)
			return heap32Memory_Size;
		else if (heap_kind == HEAP_KIND_128)
			return heap128Memory_Size;
	}

	/* fixed alloc */
	static int falloc(dvm_mem* m, int size, int vt_num) {
		/*
		+----------------------+ -20
        | vtable ...		   |
		+----------------------+ -16
        | vtable2 addr		   |
		+----------------------+ -12
        | vtable1 addr		   |
		+----------------------+ -8
		| type info 		   |
		+-----------+----------+ -4
	  31| refcnt    |16 vt num |0
        +-----------+----------+ <-- vmalloc return address
        | data section	 	   |
        +     ...			   +
		*/

		size += (ADDR_SIZE*2 + vt_num * ADDR_SIZE); /* (refcnt/vtnum + type_info) + (vtable num * 4) */
		uint8_t* a = XALLOC_Alloc(&self, size);
		uint8_t* start_ptr = (a + (ADDR_SIZE*2 + vt_num * ADDR_SIZE));
		*((uint32_t*)(start_ptr - ADDR_SIZE)) = vt_num; /* vtable 개수 저장 */
		return (int)(start_ptr - (uint8_t*)m->mem_space);
	}

	/* fixed alloc free */
	static void ffree(dvm_mem* m, int offset) {
		/* vt num내용 조회 */
		int cur_offset = offset - ADDR_SIZE; 
		uint8_t* vtnum_pos = (uint8_t*)m->mem_space + cur_offset;
		uint32_t vt_num = *((uint32_t*)vtnum_pos) & 0x0000ffff;
		cur_offset = offset - (ADDR_SIZE*2 + vt_num * ADDR_SIZE);

		XALLOC_Free((uint8_t*)m->mem_space + cur_offset);
	}

	/*
	// TODO : frealloc, fcalloc 구현하기
	// fixed realloc
	//static void* frealloc(void* ptr, size_t new_size) {
	//	return XALLOC_Realloc(&self, ptr, new_size);
	//}

	//// fixed calloc
	//static void* fcalloc(size_t num, size_t size) {
	//	return XALLOC_Calloc(&self, num, size);
	//}
	*/

#ifdef __cplusplus
}
#endif

//----------------------------------------------------------------------------

dvm_mem *dvm_mem_create(size_t size)
{
	dvm_mem *m = (dvm_mem *)calloc(1, sizeof(dvm_mem));
	if (!m) {
		assert(0 && "fail to alloc vm memory");
		return 0;
	}

	// vm 의 register 할당.
	m->registers = calloc(NReg, sizeof(dvm_reg_u));

	// vm 의 메모리 할당
	m->mem_space_size = size;
	m->mem_space = calloc(1, size);
	return m;
}

void dvm_mem_destroy(dvm_mem *m) {
	free(m->mem_space);
	free(m->registers);
	free(m);
}

void dvm_stack_create(dvm_mem* mem) {
	/*
	mem->registers[EBP].i32_ptr = ((int8_t*)mem->mem_space) + (size / sizeof(int32_t));
	mem->registers[ESP].i32_ptr = mem->registers[EBP].i32_ptr;
	*/

	mem->registers[EBP].i32 = MAX_MEMORY_SIZE / sizeof(int32_t) - 1; /*instr_idx 의 종료코드 -0x01 를 넣기 위해 마지막 영역 예약*/
	mem->registers[ESP].i32 = mem->registers[EBP].i32;
}



/* 명령어 포인터(EIP) 설정 */
void dvm_mem_set_inst_ptr(dvm_mem* mem, int inst_ptr) {
	mem->registers[EIP].i32 = inst_ptr;
}

int dvm_mem_get_inst_ptr(dvm_mem* mem) {
	return mem->registers[EIP].i32;
}

static void* get_vm_heap_start(dvm_mem* m) {
	return (void*)((uint8_t*)m->mem_space + m->heap_offset);
}


// offset 을 반환
int dvm_mem_vmalloc(dvm_ctx* vm, int size, int vt_num)
{
	return falloc(vm->mem, size, vt_num);
}

void dvm_mem_vmfree(dvm_ctx* vm, int offset)
{
	ffree(vm->mem, offset);
}



