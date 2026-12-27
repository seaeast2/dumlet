#include "dvm.h"

#include "x_allocator.h"
#ifdef DVM_ENABLE_LIGHTJIT
#include "lightjit/internal.h"
#endif

// 여기 중요!!! : 각각 할당할 수 있는 32byte, 128byte 의 최대 블럭 크기임.
// Maximum number of blocks for each size
#define MAX_32_BLOCKS   512
#define MAX_128_BLOCKS	128

// Define size of each block including meta data overhead
#define BLOCK_32_SIZE     32 + XALLOC_BLOCK_META_DATA_SIZE
#ifndef DVM_LARGE_BLOCK_SIZE
#define DVM_LARGE_BLOCK_SIZE 128
#endif
#define BLOCK_128_SIZE    DVM_LARGE_BLOCK_SIZE + XALLOC_BLOCK_META_DATA_SIZE

// Define individual fb_allocators
DVM_ALLOC_DEFINE(heap32, BLOCK_32_SIZE, MAX_32_BLOCKS)
DVM_ALLOC_DEFINE(heap128, BLOCK_128_SIZE, MAX_128_BLOCKS)

// An array of allocators sorted by smallest block first
static ALLOC_Allocator* allocators[] = {
	&heap32Obj,
	&heap128Obj
};

#define MAX_ALLOCATORS   (sizeof(allocators) / sizeof(allocators[0]))



/* The fixed pools admit at most one live allocation per block. Its queue
 * links live in the block's side record, so neither FIFO can overflow and
 * cancellation never invalidates an iterator or reorders other candidates. */
typedef struct arc_block arc_block;
typedef struct {
	arc_block* head;
	arc_block* tail;
} arc_queue;

enum arc_phase { ARC_LIVE, ARC_DELIVERED, ARC_DELETING };

struct arc_block {
    unsigned string_box_owners;
	int offset;
	int bytes;
	int vtables;
	int slots;
	unsigned pins;
	enum arc_phase phase;
	arc_queue* queue;
	arc_block* prev;
	arc_block* next;
};

struct dvm_arc_state {
    /* A boxed string in a suspended VM must survive activation of another VM. */
    ALLOC_Allocator pools[MAX_ALLOCATORS];
	arc_queue temporary;
	arc_queue pending;
	arc_block blocks[MAX_32_BLOCKS + MAX_128_BLOCKS];
#ifdef DVM_ENABLE_LIGHTJIT
    unsigned char *span;
#endif
};

#ifdef DVM_ENABLE_LIGHTJIT
/* Never expose pool metadata, headers, padding or reference-array slots.
   No native code can run across an allocator or ARC call. */
static void payload(dvm_mem *m, const arc_block *b, int live) {
    unsigned char *map = m->arc_state->span;
    if (!map || b->offset <= 0 || (b->offset & 3)) return;
    for (int d = 0; d <= b->bytes - 4 && b->offset + d < LJ_WINDOW; d += 4) {
        int remaining = b->bytes - d;
        map[b->offset + d] = live ? (remaining < 252 ? remaining & ~3 : 252) : 0;
    }
}
#else
#define payload(m,b,live) ((void)0)
#endif

#ifndef DVM_ARC_TRACE
#define DVM_ARC_TRACE(event, offset, before, after) ((void)0)
#endif

static int heap_initialized;
static unsigned active_memories;

static arc_block* block_at(dvm_mem* m, int offset)
{
	/* The last byte of the header belongs to the allocation even for
	 * zero-length arrays whose data starts at a block boundary. */
	if (offset <= m->heap_offset || offset > m->mem_space_size)
		die("ARC invalid address %d", offset);
	int pos = offset - m->heap_offset - 1;
	if (pos < heap32Memory_Size)
		return &m->arc_state->blocks[pos / heap32Obj.blockSize];
	pos -= heap32Memory_Size;
	if (pos >= heap128Memory_Size)
		die("ARC address outside heap %d", offset);
	return &m->arc_state->blocks[MAX_32_BLOCKS + pos / heap128Obj.blockSize];
}

static arc_block* live_block(dvm_mem* m, int offset)
{
	arc_block* block = block_at(m, offset);
	/* Interface views point one word back for each extra vtable. */
	int delta = block->offset - offset;
	if (delta != 0 && (delta < 0 || delta % ADDR_SIZE || delta / ADDR_SIZE >= block->vtables)) {
		DVM_ARC_TRACE("invalid", offset, 0, 0);
		die("ARC invalid or freed reference %d", offset);
	}
	return block;
}

static uint32_t* header(dvm_mem* m, const arc_block* block)
{
	return (uint32_t*)((uint8_t*)m->mem_space + block->offset - ADDR_SIZE);
}

static void enqueue(arc_queue* queue, arc_block* block)
{
	if (block->queue || block->phase != ARC_LIVE)
		die("ARC duplicate registration at %d", block->offset);
	block->queue = queue;
	block->prev = queue->tail;
	if (queue->tail)
		queue->tail->next = block;
	else
		queue->head = block;
	queue->tail = block;
}

static void unlink_block(arc_block* block)
{
	if (!block->queue)
		return;
	if (block->prev)
		block->prev->next = block->next;
	else
		block->queue->head = block->next;
	if (block->next)
		block->next->prev = block->prev;
	else
		block->queue->tail = block->prev;
	block->queue = NULL;
	block->prev = block->next = NULL;
}

static void schedule(dvm_mem* m, arc_block* block)
{
	/* deadmem() hands its result to an ordinary local. Its temporary
	 * incref/setref must not re-enqueue the active destructor. */
	if (block->phase == ARC_LIVE && !block->queue) {
		enqueue(&m->arc_state->pending, block);
		DVM_ARC_TRACE("queue", block->offset, 0, 0);
	}
}

uint32_t dvm_arc_header(dvm_mem* m, int offset)
{
	return *header(m, live_block(m, offset));
}

void dvm_arc_setref(dvm_mem* m, int offset)
{
	if (!offset)
		return;
	arc_block* block = live_block(m, offset);
	uint32_t* word = header(m, block);
	DVM_ARC_TRACE("setref", block->offset, *word >> 16, 0);
	*word &= UINT16_MAX;
	schedule(m, block);
}

void dvm_arc_incref(dvm_mem* m, int offset)
{
	if (!offset)
		return;
	arc_block* block = live_block(m, offset);
	uint32_t* word = header(m, block);
	unsigned refs = *word >> 16;
	if (refs == UINT16_MAX) {
		DVM_ARC_TRACE("overflow", block->offset, refs, refs);
		die("ARC refcount overflow at %d", block->offset);
	}
	if (block->queue) {
		DVM_ARC_TRACE("cancel", block->offset, refs, refs);
		unlink_block(block);
	}
	*word += 1u << 16;
	DVM_ARC_TRACE("incref", block->offset, refs, refs + 1);
}

void dvm_arc_decref(dvm_mem* m, int offset)
{
	if (!offset)
		return;
	arc_block* block = live_block(m, offset);
	uint32_t* word = header(m, block);
	unsigned refs = *word >> 16;
	if (!refs) {
		DVM_ARC_TRACE("underflow", block->offset, 0, 0);
		die("ARC refcount underflow at %d", block->offset);
	}
	*word -= 1u << 16;
	DVM_ARC_TRACE("decref", block->offset, refs, refs - 1);
	if (refs == 1)
		schedule(m, block);
}

void dvm_arc_pin(dvm_mem* m, int offset)
{
	if (!offset)
		return;
	arc_block* block = live_block(m, offset);
	if (block->pins == UINT32_MAX)
		die("ARC pin overflow at %d", block->offset);
	++block->pins;
	DVM_ARC_TRACE("pin", block->offset, block->pins - 1, block->pins);
}

void dvm_arc_unpin(dvm_mem* m, int offset)
{
	if (!offset)
		return;
	arc_block* block = live_block(m, offset);
	if (!block->pins)
		die("ARC unbalanced unpin at %d", block->offset);
	--block->pins;
	DVM_ARC_TRACE("unpin", block->offset, block->pins + 1, block->pins);
}

/* The collector has already acquired the right to dispose this block.
 * An explicit delete instead releases just its own slot, and may run
 * the destructor immediately only if no remaining reference protects it. */
int dvm_arc_delete(dvm_mem* m, int offset)
{
	if (!offset)
		return 0;
	arc_block* block = live_block(m, offset);
	if (block->phase == ARC_DELETING)
		return 0;
	if (block->phase == ARC_LIVE) {
		if (*header(m, block) >> 16)
			dvm_arc_decref(m, offset);
		if (*header(m, block) >> 16 || block->pins)
			return 0;
		if (block->queue) {
			DVM_ARC_TRACE("cancel", block->offset, 0, 0);
			unlink_block(block);
		}
	}
	payload(m, block, 0);
	block->phase = ARC_DELETING;
	DVM_ARC_TRACE("delete", block->offset, 0, 0);
	return 1;
}

void dvm_arc_array(dvm_mem* m, int offset, int slots)
{
	arc_block* block = live_block(m, offset);
	if (block->vtables || slots < 0 || slots != block->bytes / ADDR_SIZE || block->bytes % ADDR_SIZE)
		die("ARC invalid reference array at %d (%d slots)", offset, slots);
	payload(m, block, 0);
	block->slots = slots;
	DVM_ARC_TRACE("array", block->offset, 0, slots);
}

void dvm_arc_reg_deadmem(dvm_mem* m)
{
	arc_block* next;
	for (arc_block* it = m->arc_state->temporary.head; it; it = next) {
		next = it->next;
		if (it->pins)
			continue;
		unlink_block(it);
		schedule(m, it);
	}
}

int dvm_arc_deadmem(dvm_mem* m)
{
	arc_block* next;
	for (arc_block* it = m->arc_state->pending.head; it; it = next) {
		next = it->next;
		if (it->pins)
			continue;
		unlink_block(it);
		if (dvm_arc_header(m, it->offset) >> 16)
			continue;
		payload(m, it, 0);
		it->phase = ARC_DELIVERED;
		DVM_ARC_TRACE("collect", it->offset, 0, 0);
		return it->offset;
	}
	return 0;
}

#ifdef __cplusplus
extern "C" {
#endif


	void dvm_mem_init_fheap() {
		/* Pool heads can point into the previous VM's address space. */
		if (heap_initialized) return;
		for (size_t i = 0; i < MAX_ALLOCATORS; ++i) {
			ALLOC_Allocator* pool = allocators[i];
			pool->pHead = NULL;
			pool->poolIndex = pool->blocksInUse = pool->maxBlocksInUse = 0;
			pool->allocations = pool->deallocations = 0;
		}
		ALLOC_Init();
		heap_initialized = 1;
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
        return 0;
	}

#ifdef DVM_ENABLE_JIT
    /* Avoid invoking the fixed-pool assertion path on a native allocation
     * failure. The selected runtime owns a single VM on one thread. */
    int dvm_jit_can_allocate(dvm_mem *m, uint32_t bytes) {
        if (!bytes || (bytes & 3) || bytes > DVM_LARGE_BLOCK_SIZE - 2 * ADDR_SIZE)
            return 0;
        const unsigned pool = bytes + 2 * ADDR_SIZE <= 32 ? 0 : 1;
        const ALLOC_Allocator *a = &m->arc_state->pools[pool];
        return !a->pPool || a->pHead || a->poolIndex < a->maxBlocks;
    }
#endif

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

		if (size < 0 || vt_num < 0 || vt_num > UINT16_MAX ||
			size > DVM_LARGE_BLOCK_SIZE - (2 + vt_num) * ADDR_SIZE)
			die("Invalid heap allocation (%d bytes, %d vtables)", size, vt_num);
		size += (ADDR_SIZE*2 + vt_num * ADDR_SIZE); /* (refcnt/vtnum + type_info) + (vtable num * 4) */
		/* Reused reference fields and array slots must start at null. */
		ALLOC_Allocator* pools = m->arc_state->pools;
        if (!pools[0].pPool) {
            memcpy(&pools[0], &heap32Obj, sizeof(*pools));
            memcpy(&pools[1], &heap128Obj, sizeof(*pools));
            pools[0].pPool = (char*)m->mem_space + m->heap_offset;
            pools[1].pPool = pools[0].pPool + heap32Memory_Size;
        }
        ALLOC_Allocator* local[] = { &pools[0], &pools[1] };
        XAllocData self = { local, MAX_ALLOCATORS };
        uint8_t* a = XALLOC_Calloc(&self, 1, size);
		if (!a)
			die("VM heap exhausted");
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

#include "dvm_string.inc"
#include "dvm_reflection.inc"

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
	m->mem_space = calloc(1, size + TEXT_BYTES);
    if (!m->mem_space) text_error("VM allocation failed");
    text_init(m);
#ifndef DVM_EMBEDDED
    ++active_memories;
#endif
	m->arc_state = dvm_emalloc(sizeof(*m->arc_state));
	return m;
}

#ifdef DVM_EMBEDDED
/* Borrow immutable literal metadata and the sequential type lookup table.
 * Dynamic text slots, heap pools, stack and data are instance-local. */
void dvm_copy_data(dvm_mem *m, dvm_mem *image) {
    m->heap_offset = image->heap_offset;
    memcpy(m->mem_space, image->mem_space, m->heap_offset);
    free(m->strings->literals);
    m->strings->literals = image->strings->literals;
    m->strings->version = image->strings->version;
    m->types = image->types;
}
#endif

#if defined(DVM_ENABLE_LIGHTJIT) && !defined(DVM_EMBEDDED)
/* Reload preserves the bank and memory base borrowed by registered FFIs.
   No literal, ARC slot, type or allocator head may outlive its image. */
void lj_clear_memory(dvm_ctx *vm) {
    dvm_mem *m = vm->mem;
    if (active_memories == 1 && heap_initialized) {
        ALLOC_Term();
        heap_initialized = 0;
    }
    destroy_types(m->types);
    text_destroy(m);
    m->types = NULL;
    m->FLAGS = m->remainder = m->heap_offset = 0;
    m->arc = vm->lj_arc;
    memset(m->registers,0,NReg*sizeof(dvm_reg_u));
    memset(m->mem_space,0,m->mem_space_size + TEXT_BYTES);
    memset(m->arc_state,0,sizeof *m->arc_state);
    text_init(m);
    dvm_stack_create(m);
}
#endif

void dvm_mem_destroy(dvm_mem *m) {
	if (--active_memories == 0 && heap_initialized) {
		ALLOC_Term();
		heap_initialized = 0;
	}
	destroy_types(m->types);
	text_destroy(m);
	free(m->arc_state);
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
	dvm_mem* m = vm->mem;
	int offset = falloc(m, size, vt_num);
	arc_block* block = block_at(m, offset);
	if (block->offset)
		die("ARC duplicate allocation at %d", offset);
	block->offset = offset;
	block->bytes = size;
	block->vtables = vt_num;
#ifdef DVM_ENABLE_LIGHTJIT
    if (vm->lj && vm->lj->opt.mode == LJ_AUTO && !vm->lj->stats.disabled) {
        m->arc_state->span = vm->lj->span;
        payload(m, block, 1);
    }
#endif
	if (m->arc)
		enqueue(&m->arc_state->temporary, block);
	return offset;
}

void dvm_mem_vmfree(dvm_ctx* vm, int offset)
{
	if (!offset)
		return;
	dvm_mem* m = vm->mem;
	arc_block* block = live_block(m, offset);
	if (block->offset != offset || block->pins)
		die("ARC invalid or protected free at %d", offset);
	if (block->queue) {
		DVM_ARC_TRACE("cancel", offset, 0, 0);
		unlink_block(block);
	}
	payload(m, block, 0);
	block->phase = ARC_DELETING;
	text_drop_slots(m, offset, block->bytes);
	int32_t* data = (int32_t*)((uint8_t*)m->mem_space + offset);
	for (int i = 0; i < block->slots; ++i) {
		int element = data[i];
		data[i] = 0;
		dvm_arc_decref(m, element);
	}
	memset(block, 0, sizeof(*block));
	ffree(m, offset);
}
