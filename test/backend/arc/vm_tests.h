/* Called by probe.exe --self-test. Drive the real FFI converters with the
 * same registers as guest code. Keep checks enabled in Release builds. */
#ifdef _DEBUG
#include <crtdbg.h>
#endif

#define CHECK(expr) do { \
    if (!(expr)) { \
        fprintf(stderr, "ARC_VM_ERROR line %d: %s\n", __LINE__, #expr); \
        exit(1); \
    } \
} while (0)

enum {
    ALLOCATE = 1, RELEASE, SETREF, REFCNT, INCREF, DECREF, DEADMEM, VTNUM,
    REGISTER_TEMPS, PIN, UNPIN, ARRAY, ARC_DELETE
};

static dvm_ctx* test_vm;

static void start_vm(int arc)
{
    uint8_t* heap;
    test_vm = dvm_vm_create(arc, 0);
    CHECK(test_vm != NULL);
    init_internal_ffi(test_vm);
    init_external_ffi((reg_u*)test_vm->mem->registers, test_vm->mem->mem_space);
    heap = (uint8_t*)test_vm->mem->mem_space + test_vm->mem->heap_offset;
    dvm_mem_init_fheap();
    dvm_mem_set_fheap(HEAP_KIND_32, heap);
    dvm_mem_set_fheap(HEAP_KIND_128, heap + dvm_mem_get_fheap_size(HEAP_KIND_32));
}

static int invoke(int function, int first, int second)
{
    dvm_reg_u* regs = test_vm->mem->registers;
    regs[EDI].i32 = first;
    regs[ESI].i32 = second;
    call_external_func(test_vm, function);
    return regs[EAX].i32;
}

static int op(int function, int argument)
{
    return invoke(function, argument, 0);
}

static void check_empty(void)
{
    op(REGISTER_TEMPS, 0);
    CHECK(op(DEADMEM, 0) == 0);
}

static int retire(void)
{
    int offset = op(ALLOCATE, 4);
    op(INCREF, offset);
    op(DECREF, offset);
    return offset;
}

static void queue_tests(void)
{
    int a, b, c;
    op(INCREF, 0);
    op(DECREF, 0);
    op(PIN, 0);
    op(UNPIN, 0);
    op(RELEASE, 0);
    check_empty();

    a = retire();
    b = retire();
    c = retire();
    op(INCREF, b);  /* cancel the middle entry and queue it at the end */
    op(DECREF, b);
    CHECK(op(DEADMEM, 0) == a);
    op(INCREF, a);  /* collector's local reference */
    op(SETREF, a);
    CHECK(op(REFCNT, a) == 0);
    CHECK(op(ARC_DELETE, a) == 1);
    CHECK(op(ARC_DELETE, a) == 0);

    /* Re-enter collection while a's destructor is still running. */
    op(REGISTER_TEMPS, 0);
    CHECK(op(DEADMEM, 0) == c);
    op(RELEASE, c);
    CHECK(op(DEADMEM, 0) == b);
    op(RELEASE, b);
    check_empty();
    op(RELEASE, a);

    /* A borrowed value can be pinned after losing its last owner. */
    a = retire();
    b = retire();
    op(PIN, a);
    CHECK(op(DEADMEM, 0) == b);
    op(RELEASE, b);
    check_empty();
    op(UNPIN, a);
    CHECK(op(DEADMEM, 0) == a);
    op(RELEASE, a);

    a = op(ALLOCATE, 4);
    op(PIN, a);
    op(PIN, a);
    op(UNPIN, a);
    CHECK(op(REFCNT, a) == 0);
    check_empty();
    op(UNPIN, a);
    op(REGISTER_TEMPS, 0);
    op(REGISTER_TEMPS, 0);
    CHECK(op(DEADMEM, 0) == a);
    op(RELEASE, a);
    check_empty();

    /* Returning a queued block explicitly must retire its old reservation. */
    a = retire();
    op(RELEASE, a);
    b = op(ALLOCATE, 4);
    CHECK(b == a);
    CHECK(op(DEADMEM, 0) == 0);
    op(RELEASE, b);
    check_empty();
}

static void delete_test(void)
{
    int p = op(ALLOCATE, 4);
    CHECK(op(ARC_DELETE, 0) == 0);
    op(INCREF, p);
    op(INCREF, p);
    CHECK(op(ARC_DELETE, p) == 0);
    CHECK(op(REFCNT, p) == 1);
    CHECK(op(ARC_DELETE, p) == 1);
    CHECK(op(REFCNT, p) == 0);
    check_empty();
    op(RELEASE, p);

    p = op(ALLOCATE, 4);
    op(INCREF, p);
    op(PIN, p);
    CHECK(op(ARC_DELETE, p) == 0);
    CHECK(op(REFCNT, p) == 0);
    check_empty();
    op(UNPIN, p);
    CHECK(op(DEADMEM, 0) == p);
    op(RELEASE, p);
}

static void capacity_test(void)
{
    enum { capacity = MAX_32_BLOCKS + MAX_128_BLOCKS };
    int offsets[capacity];
    int i;

    /* Fill both pools, then keep the queue nonempty across two wraps. */
    for (i = 0; i < capacity; ++i) {
        int p = offsets[i] = op(ALLOCATE, i < MAX_32_BLOCKS ? 4 : 64);
        op(INCREF, p);
        op(DECREF, p);
    }
    for (i = 0; i < capacity * 3; ++i) {
        int slot = i % capacity;
        int p = op(DEADMEM, 0);
        CHECK(p == offsets[slot]);
        op(RELEASE, p);
        if (i < capacity * 2) {
            p = offsets[slot] = op(ALLOCATE, slot < MAX_32_BLOCKS ? 4 : 64);
            op(INCREF, p);
            op(DECREF, p);
        }
    }
    check_empty();
}

static void array_test(void)
{
    int p = op(ALLOCATE, 3 * ADDR_SIZE);
    int child = op(ALLOCATE, 4);
    int* slots = (int*)((uint8_t*)test_vm->mem->mem_space + p);
    invoke(ARRAY, p, 3);
    op(INCREF, child);  /* external owner */
    slots[0] = slots[2] = child;
    slots[1] = 0;
    op(INCREF, child);
    op(INCREF, child);
    op(RELEASE, p);
    CHECK(op(REFCNT, child) == 1);
    /* The same address now holds primitive data, not references. */
    CHECK(op(ALLOCATE, 3 * ADDR_SIZE) == p);
    slots[0] = child;
    op(RELEASE, p);
    CHECK(op(REFCNT, child) == 1);
    op(DECREF, child);
    CHECK(op(DEADMEM, 0) == child);
    op(RELEASE, child);
    check_empty();
}

static void expect_error(int function, int p, const char* message)
{
    expected_error = message;
    if (setjmp(boundary_error) == 0) {
        op(function, p);
        CHECK(0 && "missing VM error");
    }
    expected_error = NULL;
}

static void boundary_tests(void)
{
    int i, p = invoke(ALLOCATE, 4, 2);
    expect_error(DECREF, p, "ARC refcount underflow");
    CHECK(op(REFCNT, p) == 0 && op(VTNUM, p) == 2);
    for (i = 0; i < UINT16_MAX; ++i)
        op(INCREF, p);
    expect_error(INCREF, p, "ARC refcount overflow");
    CHECK(op(REFCNT, p) == UINT16_MAX && op(VTNUM, p) == 2);
    for (i = 0; i < UINT16_MAX; ++i)
        op(DECREF, p);
    CHECK(op(DEADMEM, 0) == p && op(VTNUM, p) == 2);
    op(RELEASE, p);
    check_empty();
}

static void lifecycle_test(void)
{
    int i;
#ifdef _DEBUG
    _CrtMemState before, after, difference;
    _CrtMemCheckpoint(&before);
#endif
    for (i = 0; i < 32; ++i) {
        int arc = i % 2;
        start_vm(arc);
        if (arc) {
            int p = retire();
            CHECK(op(DEADMEM, 0) == p);
            op(RELEASE, p);
            check_empty();
        } else {
            op(RELEASE, op(ALLOCATE, 4));
        }
        dvm_vm_destroy(test_vm);
    }
#ifdef _DEBUG
    _CrtMemCheckpoint(&after);
    CHECK(!_CrtMemDifference(&difference, &before, &after));
#endif
}

static int vm_tests(void)
{
    start_vm(1);
    queue_tests();
    delete_test();
    capacity_test();
    array_test();
    boundary_tests();
    dvm_vm_destroy(test_vm);
    lifecycle_test();
    CHECK(!live && !invalid && allocated == released);
    puts("ARC_VM_OK");
    return 0;
}
