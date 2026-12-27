static lj_entry compile_loop(dvm_ctx *vm, char *path) {
    assert(!dvm_interpret(vm,path));
    lj_state *j = vm->lj;
    assert(j->loops[3]);
    lj_site *site = j->sites+j->loops[3]-1;
    lj_region *r = calloc(1,sizeof *r);
    assert(r && !lj_verify(vm,site,r) && !lj_emit(r) && !lj_publish(j,site,r));
    free(r);
    return (lj_entry)site->page;
}

/* Reject wrapping a byte offset or escaping into a second allocation
   before changing the address register or touching either payload. */
static void check_scaled(dvm_ctx *vm, char *path) {
    lj_entry exec = compile_loop(vm,path);
    dvm_mem *m = vm->mem;
    dvm_reg_u *reg = m->registers;
    lj_frame f = {.regs=reg,.memory=m->mem_space,.size=MAX_MEMORY_SIZE,.span=vm->lj->span};
    int a = dvm_mem_vmalloc(vm,12,0), b = dvm_mem_vmalloc(vm,12,0);
    assert(a > 0 && b >= a+12);
    int owner = dvm_mem_vmalloc(vm,8,1);
    int *field = (int *)(f.memory+owner);
    reg[EDX].i32 = owner;
    *field = a;
    reg[EAX].i32 = 77;
    reg[ECX].i32 = 1<<30;
    assert(exec(&f)==LJ_GUARD && f.next_pc==4 && reg[ECX].i32==(1<<30));
    reg[ECX].i32 = (b-a)/4;
    assert(exec(&f)==LJ_GUARD && f.next_pc==5 && reg[ECX].i32==b-a);
    assert(reg[EDI].i32==a);
    *field = 0;
    reg[ECX].i32 = a/4;
    assert(exec(&f)==LJ_GUARD && f.next_pc==5 && !reg[EDI].i32);
    *field = a;
    reg[ECX].i32 = 2;
    assert(exec(&f)==LJ_EXIT && *(int *)(f.memory+a+8)==77);
    /* A host call can replace an array field between two native entries. */
    *field = b;
    reg[ECX].i32 = 2;
    reg[EAX].i32 = 88;
    assert(exec(&f)==LJ_EXIT && *(int *)(f.memory+b+8)==88);
    assert(*(int *)(f.memory+a+8)==77);
    dvm_mem_vmfree(vm,owner);
    assert(exec(&f)==LJ_GUARD && f.next_pc==3);
    dvm_mem_vmfree(vm,b);
    dvm_mem_vmfree(vm,a);
}

/* Re-enter the same generated page after changes to the allocation table.
   The first two operations store through one alias and read another. */
static void check_payload(dvm_ctx *vm, char *path) {
    lj_entry exec = compile_loop(vm,path);
    dvm_mem *m = vm->mem;
    lj_state *j = vm->lj;
    dvm_reg_u *reg = m->registers;
    lj_frame f = {.regs=reg,.memory=m->mem_space,.size=MAX_MEMORY_SIZE,.span=j->span};
    int a = dvm_mem_vmalloc(vm,12,0), obj = dvm_mem_vmalloc(vm,8,1);
    reg[EDI].i32 = a;
    reg[EDX].i32 = obj;
    reg[ESI].i32 = a+8;
    reg[ECX].i32 = 2;
    reg[EAX].i32 = 77;
    assert(exec(&f)==LJ_EXIT && reg[EBX].i32==77);
    assert(*(int *)(f.memory+obj+4)==77);
    /* This offset would wrap to zero in a 32-bit scaled address. */
    const int indices[] = {-1,3,4,INT32_MIN,INT32_MAX,1<<30,(obj-a)/4};
    reg[EAX].i32 = 88;
    for (unsigned k=0; k<sizeof indices/sizeof *indices; ++k) {
        reg[ECX].i32 = indices[k];
        assert(exec(&f)==LJ_GUARD && f.next_pc==3);
    }
    reg[ECX].i32 = 2;
    const int invalid[] = {0,-1,a-4,a+1,a+2,a+3,a+12,obj-4,MAX_MEMORY_SIZE-4,INT32_MAX};
    for (unsigned k=0; k<sizeof invalid/sizeof *invalid; ++k) {
        reg[EDI].i32 = invalid[k];
        assert(exec(&f)==LJ_GUARD && f.next_pc==3);
    }
    assert(*(int *)(f.memory+a+8)==77);
    reg[EDI].i32 = a;
    reg[ESI].i32 = 0;
    assert(exec(&f)==LJ_GUARD && f.next_pc==4);
    assert(*(int *)(f.memory+a+8)==88 && reg[EBX].i32==77);
    reg[ESI].i32 = a+8;
    reg[EDX].i32 = obj+4;
    assert(exec(&f)==LJ_GUARD && f.next_pc==5);
    reg[EDX].i32 = obj;
    dvm_mem_vmfree(vm,a);
    assert(exec(&f)==LJ_GUARD && f.next_pc==3);
    int b = dvm_mem_vmalloc(vm,4,0);
    assert(a==b && exec(&f)==LJ_GUARD && f.next_pc==3);
    reg[ECX].i32 = 0;
    reg[ESI].i32 = b;
    assert(exec(&f)==LJ_EXIT && reg[EBX].i32==88);
    assert(dvm_arc_delete(m,obj));
    assert(exec(&f)==LJ_GUARD && f.next_pc==5);
    dvm_mem_vmfree(vm,obj);
    dvm_mem_vmfree(vm,b);
    int slots = dvm_mem_vmalloc(vm,12,0);
    dvm_arc_array(m,slots,3);
    reg[EDI].i32 = slots;
    assert(exec(&f)==LJ_GUARD && f.next_pc==3);
    dvm_mem_vmfree(vm,slots);
    assert(!j->span[slots]);
}
