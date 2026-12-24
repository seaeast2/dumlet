/* Regression: a four-byte guest word can precede the first fixed heap block.
 * Both the allocator tag and a free-list link store host pointers there. */
#include "x_allocator.h"
#include <assert.h>
#include <string.h>

int main(void) {
    enum { bytes = 32 + XALLOC_BLOCK_META_DATA_SIZE };
    union { void *alignment; char raw[4 + 2 * bytes]; } storage;
    ALLOC_Allocator pool = { "guest", storage.raw + 4, bytes, bytes, 2 };
    ALLOC_Allocator *pools[] = {&pool};
    XAllocData heap = {pools, 1};
    ALLOC_Init();
    char *a = XALLOC_Alloc(&heap, 32);
    char *b = XALLOC_Alloc(&heap, 32);
    assert(a == storage.raw + 4 + XALLOC_BLOCK_META_DATA_SIZE && b == a + bytes);
    memset(b, 0x55, 32);
    XALLOC_Free(a);
    XALLOC_Free(b);
    char *zero = XALLOC_Calloc(&heap, 1, 32);
    assert(zero == b && zero[0] == 0 && zero[31] == 0);
    assert(XALLOC_Alloc(&heap, 32) == a);
    XALLOC_Free(a);
    XALLOC_Free(b);
    assert(pool.blocksInUse == 0 && pool.allocations == 4 && pool.deallocations == 4);
    ALLOC_Term();
}
