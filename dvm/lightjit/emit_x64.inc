/* SysV AMD64 leaf. RDI is the frame, RSI the register bank. EAX, ECX,
   EDX are scratch. Keep the same assignment on every edge of the CFG. */
enum { AX, CX, DX, BX, SP, BP, SI, DI };
typedef struct {
    lj_region *r;
    int host[LJ_SLOTS], saved[6], count;
    int fp[NReg], fused;
    int ram, shortcut, common[2], cold_count;
    struct { int patch, pc, reason; } cold[64];
} x64;

static void byte(lj_region *r, unsigned x) {
    if (r->length == LJ_BYTES) { r->error = 1; return; }
    r->code[r->length++] = (unsigned char)x;
}
static void rex(lj_region *r, int wide, int a, int b) {
    int bits = wide*8 + ((a >> 3) & 1)*4 + ((b >> 3) & 1);
    if (bits) byte(r, 0x40 | bits);
}
static void modrm(lj_region *r, int mode, int a, int b) {
    byte(r, mode*64 + (a & 7)*8 + (b & 7));
}
static void rr(lj_region *r, int op, int a, int b) {
    rex(r,0,a,b);
    if (op > 255) byte(r,op >> 8);
    byte(r,op);
    modrm(r,3,a,b);
}
static void imm(lj_region *r, int reg, int value) {
    rex(r,0,0,reg);
    byte(r,0xb8 + (reg&7));
    put(r,value);
}
static void mem(lj_region *r, int op, int dst, int base, int disp, int wide) {
    rex(r,wide,dst,base);
    byte(r,op);
    modrm(r,2,dst,base);
    put(r,disp);
}
static void slot(lj_region *r, int op, int dst, int id) {
    if (id < NReg) mem(r,op,dst,SI,id*sizeof(dvm_reg_u),0);
    else mem(r,op,dst,DI,id == LJ_FLAGS ? offsetof(lj_frame,flags) :
                                      offsetof(lj_frame,remainder),0);
}
static int read_id(x64 *x, int id, int tmp) {
    if (x->host[id] >= 0) return x->host[id];
    slot(x->r,0x8b,tmp,id);
    return tmp;
}
static void move(lj_region *r, int dst, int src) {
    if (dst != src) rr(r,0x89,src,dst);
}
static void write_id(x64 *x, int id, int src) {
    if (x->host[id] >= 0) move(x->r,x->host[id],src);
    else slot(x->r,0x89,src,id);
}

static void finish(x64 *x, int pc, int reason) {
    lj_region *r = x->r;
    for (int i = 0; i < LJ_SLOTS; ++i)
        if (x->host[i] >= 0 && (r->written & (UINT64_C(1)<<i)))
            slot(r,0x89,x->host[i],i);
    for (int i = XMM0; i < NReg; ++i) {
        if (!x->fp[i] || !(r->written & (UINT64_C(1)<<i))) continue;
        byte(r,0x66); rr(r,0x0f7e,x->fp[i],AX);
        slot(r,0x89,AX,i);
    }
    if (pc < 0) mem(r,0x89,CX,DI,offsetof(lj_frame,next_pc),0);
    else {
        mem(r,0xc7,0,DI,offsetof(lj_frame,next_pc),0);
        put(r,pc);
    }
    imm(r,AX,reason);
    for (int i = x->count-1; i >= 0; --i) {
        int h = x->saved[i];
        rex(r,0,0,h);
        byte(r,0x58+(h&7));
    }
    byte(r,0xc3);
}

/* Reserve one rel32. All patch sites are inside the unpublished buffer. */
static int jump(lj_region *r, int cc) {
    if (cc < 0) byte(r,0xe9);
    else { byte(r,15); byte(r,0x80+cc); }
    put(r,0);
    return r->length;
}
static void fix(lj_region *r, int next, int dest) {
    if (r->error || next < 4 || next > r->length || dest < 0 || dest > LJ_BYTES) {
        r->error = 1;
        return;
    }
    int32_t delta = dest-next;
    memcpy(r->code+next-4,&delta,4);
}
/* Keep spill/return code out of the recursive body. A single register
   assignment is used throughout a region, so stubs only need a PC. */
static void cold(x64 *x, int pc, int cc, int reason) {
    int k=x->cold_count++;
    x->cold[k].patch=jump(x->r,cc);
    x->cold[k].pc=pc;
    x->cold[k].reason=reason;
}
static void emit_exits(x64 *x) {
    lj_region *r=x->r;
    for (int k=0;k<x->cold_count;k++) {
        int why=x->cold[k].reason;
        fix(r,x->cold[k].patch,r->length);
        imm(r,CX,x->cold[k].pc);
        if (!x->common[why]) {
            x->common[why]=r->length;
            finish(x,-1,why);
        } else {
            int next=jump(r,-1);
            fix(r,next,x->common[why]);
        }
    }
}
static void guard(x64 *x, int pc, int ok, int reason) {
    if ((LJ_REC & COLD_EXITS) && x->r->recursive && reason<=LJ_GUARD && x->cold_count<64) {
        cold(x,pc,ok^1,reason);
        return;
    }
    int loc = jump(x->r,ok);
    finish(x,pc,reason);
    fix(x->r,loc,x->r->length);
}

static void address(x64 *x, lj_arg a, int pc) {
    lj_region *r = x->r;
    if (a.immediate) imm(r,DX,a.value);
    else move(r,DX,read_id(x,a.base,DX));
    if (!a.global && !a.prechecked && a.base != EBP) {
        /* Require an aligned live payload. Compare index before scaling
           so a negative or wrapping index cannot name another object. */
        rr(r,0x81,7,DX); put(r,LJ_WINDOW);
        guard(x,pc,2,LJ_GUARD);
        mem(r,0x8b,CX,DI,offsetof(lj_frame,span),1);
        if (a.index >= 0) {
            byte(r,0x0f); byte(r,0xb6); byte(r,0x0c); byte(r,0x11); /* movzx ecx,[rcx+rdx] */
            rr(r,0xc1,5,CX); byte(r,2);
            move(r,AX,read_id(x,a.index,AX));
            rr(r,0x39,CX,AX);
            guard(x,pc,2,LJ_GUARD);
            byte(r,0x8d); byte(r,0x14); byte(r,0x82); /* lea edx,[rdx+rax*4] */
        } else {
            byte(r,0x80); byte(r,0x3c); byte(r,0x11); byte(r,a.disp+4);
            guard(x,pc,3,LJ_GUARD);
        }
    }
    if (a.disp) { rr(r,0x81,0,DX); put(r,a.disp); }
    mem(r,3,DX,DI,offsetof(lj_frame,memory),1);
}
static int load(x64 *x, lj_arg a, int tmp, int pc) {
    if (a.memory) {
        address(x,a,pc);
        byte(x->r,0x8b);
        modrm(x->r,0,tmp,DX);
    } else if (a.immediate) imm(x->r,tmp,a.value);
    else return read_id(x,a.base,tmp);
    return tmp;
}

static void flags(x64 *x, int fp) {
    lj_region *r = x->r;
    /* SETcc leaves EFLAGS intact. For unordered floats CF=ZF=PF=1. */
    rr(r,0x0f94,0,AX);
    rr(r,fp ? 0x0f97 : 0x0f9f,0,CX);
    if (fp) { rr(r,0x0f9b,0,DX); rr(r,0x20,DX,AX); }
    rr(r,0x0fb6,AX,AX);
    rr(r,0x0fb6,CX,CX);
    byte(r,0x8d); byte(r,4); byte(r,0x48); /* eax = eax + ecx*2 */
    write_id(x,LJ_FLAGS,AX);
}
static void branch(x64 *x, lj_ins *i) {
    lj_region *r = x->r;
    int cc = -1, op = i->op;
    if (op != 22) {
        int h = read_id(x,LJ_FLAGS,AX);
        if (op == 34 || op == 35) op -= 9;
        if (op >= 43) op = 73-op;
        static const int mask[] = {1,1,2,3,3,2};
        rr(r,0xf7,0,h); put(r,mask[op-25]);
        cc = (op == 25 || op == 27 || op == 28) ? 5 : 4;
    }
#ifdef LJ_TRACE_EXPERIMENT
    /* An unrecorded edge may rejoin a visited block. Guard the edge,
       independently of whether the destination was recorded. */
    if (i->direction > 0) {
        int other = r->start + (int)(i-r->ins) + 1;
        guard(x,other,cc,internal(r,other) && r->ins[other-r->start].op != -1 ? LJ_GUARD : LJ_EXIT);
        cc = -1;
    } else if (i->direction < 0) {
        guard(x,i->target,cc^1,internal(r,i->target) && r->ins[i->target-r->start].op != -1 ? LJ_GUARD : LJ_EXIT);
        return;
    }
#endif
    if (internal(r,i->target)) {
        int next = jump(r,cc);
        fix(r,next,r->pos[i->target-r->start]);
    } else if (cc < 0) finish(x,i->target,LJ_EXIT);
    else guard(x,i->target,cc^1,LJ_EXIT);
}
/* A compare can jump directly if its VM flags cannot be observed
   on the taken path. Stop at every exit, read, or possible guard. */
static int overwritten(lj_region *r, int pc) {
    for (int steps = 0; steps < LJ_INS && internal(r,pc); ++steps) {
        lj_ins *i = &r->ins[pc++ - r->start];
        if (i->a.memory || i->b.memory || i->address_math) return 0;
        if (i->op == 21 || i->op == 42) return 1;
        if (i->op == 22) pc = i->target;
        else if (i->op < 0 || lj_branch(i->op) || i->op == 23 || i->op == 31 ||
                 i->op == 12 || i->op == 13 || i->op == 19 || i->op == 20 ||
                 i->op == 48) return 0;
    }
    return 0;
}
static void compare_result(x64 *x, int pc, int fp) {
#if !defined(DVM_EMBEDDED) && !defined(LJ_TEST_EXIT)
    lj_region *r = x->r;
    if (pc+1 < r->end) {
        lj_ins *j = &r->ins[pc+1-r->start];
        int op = j->op;
        int fusible = !j->direction || (j->direction > 0 && pc+2 < r->end &&
                                          r->ins[pc+2-r->start].op < 0);
        if (fusible && op >= 25 && op <= 30 && (!fp || op >= 27) && overwritten(r,j->target)) {
            for (int k = 0; k < r->end-r->start; ++k)
                if (lj_branch(r->ins[k].op) && r->ins[k].target == pc+1) goto materialize;
            /* UCOMISS unordered sets CF and ZF. DVM represents unordered
               as flags=0, so jb/jbe include it and ja/jae exclude it. */
            static const int integer[] = {4,5,15,13,12,14};
            static const int floating[] = {7,3,2,6};
            int next = jump(r,fp ? floating[op-27] : integer[op-25]);
            fix(r,next,r->pos[j->target-r->start]);
            x->fused = 1;
            if (overwritten(r,pc+2)) return;
        }
    }
materialize:
#else
    (void)pc;
#endif
    flags(x,fp);
}

/* Keep scalar floats in SSE registers across branches. Fall back to
   bitwise GPR moves for a bank also used as integers or addresses. */
static int float_bank(lj_region *r) {
    for (int k = 0; k < r->end-r->start; ++k) {
        lj_ins *i = r->ins+k;
        if (i->a.memory || i->b.memory) return 0;
        if (i->a.base >= XMM0 && !(i->op >= 37 && i->op <= 40) &&
            i->op != 42 && i->op != 48) return 0;
        if (i->b.base >= XMM0 && !(i->op >= 37 && i->op <= 40) &&
            i->op != 42 && !(i->op == 2 && i->a.immediate)) return 0;
    }
    return 1;
}
static void fp_op(x64 *x, int op, int dst, int src, int pc) {
    lj_region *r = x->r;
    byte(r,0x66); rr(r,0x0f6e,0,dst);
    byte(r,0x66); rr(r,0x0f6e,1,src);
    if (op == 42) {
        rr(r,0x0f2e,0,1);
        compare_result(x,pc,1);
        return;
    }
    if (op == 48) {
        /* Valid float inputs are in [-2^31, 2^31). */
        imm(r,CX,0xcf000000u); byte(r,0x66); rr(r,0x0f6e,0,CX);
        rr(r,0x0f2e,1,0); guard(x,pc,3,LJ_GUARD);
        imm(r,CX,0x4f000000); byte(r,0x66); rr(r,0x0f6e,0,CX);
        rr(r,0x0f2e,1,0); guard(x,pc,2,LJ_GUARD);
        byte(r,0xf3); rr(r,0x0f2c,dst,1);
        return;
    }
    byte(r,0xf3);
    if (op == 47) rr(r,0x0f2a,0,src);
    else {
        static const int code[] = {0x58,0x5c,0x59,0x5e};
        rr(r,0xf00+code[op-37],0,1);
    }
    byte(r,0x66); rr(r,0x0f7e,0,dst);
}

/* Re-enter the same verified body without growing the host stack.
   Store the original DVM return PC, never a native address. On an
   unexpected frame, resume at leave with the original state intact. */
static void stack_address(x64 *x, int reg) {
    lj_region *r = x->r;
    move(r,DX,reg);
    rr(r,0xc1,4,DX); byte(r,2);
    mem(r,3,DX,DI,offsetof(lj_frame,memory),1);
}
static void prepare_frame(x64 *x) {
    lj_region *r=x->r;
    if (x->host[ESP]<0 || x->host[EBP]<0) { r->error=1; return; }
    if ((LJ_REC & FIXED_FRAME) && r->fixed && x->count<6) {
        x->ram=15;
        x->saved[x->count++]=15;
        byte(r,0x41); byte(r,0x57); /* push r15 */
        mem(r,0x8b,15,DI,offsetof(lj_frame,memory),1);
    }
    /* All callee saves must precede any branch to a shared epilogue. */
    int bp=x->host[EBP];
    rr(r,0x81,7,bp); put(r,MAX_MEMORY_SIZE/4-2);
    guard(x,r->start,6,LJ_GUARD);
    mem(r,0x3b,bp,DI,offsetof(lj_frame,stack_floor),0);
    guard(x,r->start,3,LJ_GUARD);
    if (!(LJ_REC & LEAF_CALL) || !r->leaf) return;
    for (int i=0;i<LJ_SLOTS;i++)
        if ((r->used & (UINT64_C(1)<<i)) && x->host[i]<0) return;
    x->shortcut=1;
}

/* [base + index * 2^scale + displacement]. The frame record is indexed
   in words (scale 2), ordinary local variables in bytes (scale 0). */
static void indexed(lj_region *r,int op,int reg,int base,int index,int scale,int disp) {
    int wide=disp < -128 || disp > 127;
    byte(r,0x40 | ((reg>>3)<<2) | ((index>>3)<<1) | (base>>3));
    byte(r,op);
    modrm(r,wide?2:1,reg,4);
    modrm(r,scale,index,base);
    if (wide) put(r,disp); else byte(r,disp);
}

#ifdef LJ_REC_AUDIT
static void tally(lj_region *r,int offset,int dec) {
    mem(r,0xff,dec,DI,offset,0);
}
static void audit_stop(x64 *x,int pc) {
    lj_region *r=x->r;
    mem(r,0x81,7,DI,offsetof(lj_frame,stop_pc),0); put(r,pc);
    int skip=jump(r,5);
    mem(r,0x8b,AX,DI,offsetof(lj_frame,depth),0);
    mem(r,0x3b,AX,DI,offsetof(lj_frame,stop_depth),0);
    guard(x,pc,5,LJ_GUARD);
    fix(r,skip,r->length);
}
static void audit_call(lj_region *r,int pc) {
    for (int j=0;j<r->recursive;j++)
        if (r->call[j].pc==pc) tally(r,offsetof(lj_frame,calls)+4*j,0);
    tally(r,offsetof(lj_frame,depth),0);
    mem(r,0x8b,CX,DI,offsetof(lj_frame,depth),0);
    mem(r,0x3b,CX,DI,offsetof(lj_frame,deepest),0);
    int skip=jump(r,6);
    mem(r,0x89,CX,DI,offsetof(lj_frame,deepest),0);
    fix(r,skip,r->length);
}
static void audit_return(lj_region *r,int pc) {
    for (int j=0;j<r->recursive;j++)
        if (r->call[j].pc==pc) tally(r,offsetof(lj_frame,returns)+4*j,0);
    tally(r,offsetof(lj_frame,depth),1);
}
#else
#define audit_call(r,pc) ((void)0)
#define audit_return(r,pc) ((void)0)
#endif

static void recurse(x64 *x, int pc) {
    lj_region *r = x->r;
    int sp = x->host[ESP], bp = x->host[EBP];
    if (sp < 0 || bp < 0) { r->error = 1; return; }
    move(r,AX,sp);
    rr(r,0x83,5,AX); byte(r,2);
    byte(r,0x3d); put(r,MAX_MEMORY_SIZE/4-2);
    guard(x,pc,6,LJ_GUARD);
    mem(r,0x3b,AX,DI,offsetof(lj_frame,stack_floor),0);
    guard(x,pc,3,LJ_GUARD);
    audit_call(r,pc);
    if (x->ram) {
        indexed(r,0xc7,0,x->ram,AX,2,4); put(r,pc);
        indexed(r,0x89,bp,x->ram,AX,2,0);
    } else {
        stack_address(x,AX);
        mem(r,0xc7,0,DX,4,0); put(r,pc);
        mem(r,0x89,bp,DX,0,0);
    }
    if (x->shortcut) {
#ifdef LJ_REC_AUDIT
        /* A forced stop inside an inlined leaf needs the original PCs. */
        mem(r,0x81,7,DI,offsetof(lj_frame,stop_pc),0); put(r,r->start+r->leaf);
        int normal=jump(r,2);
        move(r,sp,AX);
        move(r,bp,AX);
        int again=jump(r,-1);
        fix(r,again,r->pos[0]);
        fix(r,normal,r->length);
#endif
        int base=x->ram ? x->ram : DX;
        if (!x->ram) mem(r,0x8b,DX,DI,offsetof(lj_frame,memory),1);
        for (int k=1;k<=r->saves;k++) {
            lj_ins *s=r->ins+k;
            indexed(r,0x89,x->host[s->a.base],base,AX,0,s->b.disp);
        }
        /* The saved slots are distinct. No operation on this path can
           observe the temporary child frame or invalidate the saves. */
        static const int cc[]={4,5,15,13,12,14};
        rr(r,0x81,7,x->host[r->arg]); put(r,r->limit);
        int leaf=jump(r,cc[r->condition-25]);
        move(r,bp,AX);
        move(r,sp,AX);
        rr(r,0x81,5,sp); put(r,r->reserve);
        int body=jump(r,-1);
        fix(r,body,r->pos[1+r->saves]);
        fix(r,leaf,r->length);
        if (r->condition==29 || r->condition==27 || r->condition==25)
            imm(r,x->host[LJ_FLAGS],r->condition==29?0:r->condition==27?2:1);
        else flags(x,0);
        move(r,x->host[r->result],x->host[r->value]);
#ifdef LJ_REC_AUDIT
        tally(r,offsetof(lj_frame,shortcuts),0);
        tally(r,offsetof(lj_frame,leaves),0);
        audit_return(r,pc);
#endif
        return;
    }
    move(r,sp,AX);
    move(r,bp,AX);
    int next = jump(r,-1);
    fix(r,next,r->pos[0]);
}

static void restore_parent(x64 *x) {
    lj_region *r=x->r;
    int sp=x->host[ESP], bp=x->host[EBP];
    move(r,sp,bp);
    rr(r,0x83,0,sp); byte(r,2);
    if (x->ram) indexed(r,0x8b,bp,x->ram,bp,2,0);
    else mem(r,0x8b,bp,DX,0,0);
}

static void unwind(x64 *x, int pc) {
    lj_region *r = x->r;
    int bp = x->host[EBP];
    if (x->host[ESP] < 0 || bp < 0) { r->error = 1; return; }
#ifdef LJ_REC_AUDIT
    if (r->leaf && pc==r->start+r->leaf+r->saves+1)
        tally(r,offsetof(lj_frame,leaves),0);
#endif
    mem(r,0x3b,bp,DI,offsetof(lj_frame,root_bp),0);
    guard(x,pc,5,LJ_EXIT);
    rr(r,0x81,7,bp); put(r,MAX_MEMORY_SIZE/4-2);
    guard(x,pc,6,LJ_GUARD);
    mem(r,0x3b,bp,DI,offsetof(lj_frame,stack_floor),0);
    guard(x,pc,3,LJ_GUARD);
    if (x->ram) indexed(r,0x8b,AX,x->ram,bp,2,4);
    else {
        stack_address(x,bp);
        mem(r,0x8b,AX,DX,4,0);
    }
    if (r->fixed) {
        move(r,CX,bp);
        rr(r,0x81,0,CX); put(r,r->reserve+2);
        if (x->ram) indexed(r,0x3b,CX,x->ram,bp,2,0);
        else mem(r,0x3b,CX,DX,0,0);
        guard(x,pc,4,LJ_GUARD);
    }
    if (LJ_REC & SHARE_RESTORE) {
        int valid[4];
        for (int j=0;j<r->recursive;j++) {
            byte(r,0x3d); put(r,r->call[j].pc);
            valid[j]=jump(r,4);
        }
        finish(x,pc,LJ_GUARD);
        for (int j=0;j<r->recursive;j++) fix(r,valid[j],r->length);
        restore_parent(x);
    }
    for (int j=0;j<r->recursive;j++) {
        int dest=r->call[j].next;
        byte(r,0x3d); put(r,r->call[j].pc);
        int skip = jump(r,5);
        if (!(LJ_REC & SHARE_RESTORE)) restore_parent(x);
        audit_return(r,r->call[j].pc);
        if (dest==r->end) finish(x,r->end,LJ_EXIT);
        else {
            int next = jump(r,-1);
            fix(r,next,r->pos[dest-r->start]);
        }
        fix(r,skip,r->length);
    }
    if ((LJ_REC & COLD_EXITS) && x->cold_count<64) cold(x,pc,-1,LJ_GUARD);
    else finish(x,pc,LJ_GUARD);
}

static const char *operation(x64 *x, lj_ins *i, int pc) {
    lj_region *r = x->r;
    int op = i->op;
    if (x->fused) { x->fused = 0; return NULL; }
    if (!op) return NULL;
    if (op == 23) { recurse(x,pc); return NULL; }
    if (op == 31 && r->recursive) { unwind(x,pc); return NULL; }
    if (op < 0 || op == 31) {
        finish(x,pc,op == -2 ? LJ_GUARD : LJ_EXIT);
        return NULL;
    }
    if (lj_branch(op)) { branch(x,i); return NULL; }
    int unary = op == 7 || op == 8 || op == 14 || op == 15 || op == 41;
    lj_arg b = unary ? i->a : i->b;
    if (b.memory && (i->a.memory && !unary)) return "memory-pair";
    if (b.memory && op != 2 && op != 36) return "memory-destination";
    if (x->ram && op==2 && (i->a.memory || b.memory)) {
        if (b.memory) {
            int src=load(x,i->a,CX,pc);
            indexed(r,0x89,src,x->ram,x->host[EBP],0,b.disp);
        } else {
            indexed(r,0x8b,AX,x->ram,x->host[EBP],0,i->a.disp);
            write_id(x,b.base,AX);
        }
        return NULL;
    }
    if (b.memory) address(x,b,pc);
    int fa = i->a.base >= XMM0 ? x->fp[i->a.base] : 0;
    int fb = b.base >= XMM0 ? x->fp[b.base] : 0;
    if (fb && op == 2) {
        imm(r,CX,i->a.value);
        byte(r,0x66); rr(r,0x0f6e,fb,CX);
        return NULL;
    }
    if (fb) {
        if (!fa) {
            int a = load(x,i->a,CX,pc);
            byte(r,0x66); rr(r,0x0f6e,1,a);
            fa = 1;
        }
        if (op == 42) {
            rr(r,0x0f2e,fb,fa);
            compare_result(x,pc,1);
        } else {
            static const int code[] = {0x58,0x5c,0x59,0x5e};
            if (op < 37 || op > 40) return "float-bank";
            byte(r,0xf3); rr(r,0xf00+code[op-37],fb,fa);
        }
        return NULL;
    }
    int src = CX;
    if (fa) { byte(r,0x66); rr(r,0x0f7e,fa,CX); }
    else if (!unary) src = load(x,i->a,CX,pc);
    int dst = b.memory ? AX : read_id(x,b.base,AX);
    if (i->address_math && op == 11) {
        rr(r,0x81,7,dst); put(r,MAX_MEMORY_SIZE/4);
        guard(x,pc,2,LJ_GUARD);
    } else if (i->address_math) {
        rr(r,0x81,7,dst); put(r,LJ_WINDOW);
        guard(x,pc,2,LJ_GUARD);
        rr(r,0xf7,0,src); put(r,3);
        guard(x,pc,4,LJ_GUARD);
        mem(r,0x8b,DX,DI,offsetof(lj_frame,span),1);
        rex(r,1,dst,DX); byte(r,1); modrm(r,3,dst,DX);
        byte(r,0x0f); byte(r,0xb6); modrm(r,0,DX,DX); /* movzx edx,[rdx] */
        rr(r,0x39,DX,src);
        guard(x,pc,2,LJ_GUARD);
    }
    switch (op) {
    case 2: case 36: move(r,dst,src); break;
    case 7: case 8: rr(r,0xff,op-7,dst); break;
    case 9: rr(r,1,src,dst); break;
    case 10: rr(r,0x29,src,dst); break;
    case 11: rr(r,0x0faf,dst,src); break;
    case 12: case 13: {
        move(r,CX,src);
        move(r,AX,dst);
        rr(r,0x85,CX,CX); guard(x,pc,5,LJ_GUARD);
        rr(r,0x83,7,CX); byte(r,255);
        int safe = jump(r,5);
        byte(r,0x3d); put(r,0x80000000u); guard(x,pc,5,LJ_GUARD);
        fix(r,safe,r->length);
        byte(r,0x99); rr(r,0xf7,7,CX);
        if (op == 13) { write_id(x,LJ_REM,DX); return NULL; }
        move(r,dst,AX);
        break;
    }
    case 14: move(r,dst,read_id(x,LJ_REM,CX)); break;
    case 15: rr(r,0xf7,2,dst); break;
    case 16: rr(r,0x31,src,dst); break;
    case 17: rr(r,0x09,src,dst); break;
    case 18: rr(r,0x21,src,dst); break;
    case 19: case 20:
        move(r,CX,src);
        rr(r,0x83,7,CX); byte(r,31); guard(x,pc,6,LJ_GUARD);
        rr(r,0xd3,op == 19 ? 4 : 7,dst); break;
    case 21: rr(r,0x39,src,dst); compare_result(x,pc,0); return NULL;
    case 41: rr(r,0xf7,3,dst); break;
    case 37: case 38: case 39: case 40: case 42: case 47: case 48:
        fp_op(x,op,dst,src,pc);
        if (op == 42) return NULL;
        break;
    default: return "opcode";
    }
    if (b.memory) { byte(r,0x89); modrm(r,0,dst,DX); }
    else write_id(x,b.base,dst);
    return NULL;
}

static const char *generate(lj_region *r) {
    static const int pool[] = {8,9,10,11,BX,BP,12,13,14,15};
    x64 x = {.r = r};
    int count = 0, xmm = 2, floats = float_bank(r);
    put(r,0xfa1e0ff3); /* endbr64 */
    mem(r,0x8b,SI,DI,offsetof(lj_frame,regs),1);
    for (int i = 0; i < LJ_SLOTS; ++i) {
        x.host[i] = -1;
        if (!(r->used & (UINT64_C(1)<<i))) continue;
        if (floats && i >= XMM0 && i < NReg && xmm < 16) {
            x.fp[i] = xmm++;
            slot(r,0x8b,AX,i);
            byte(r,0x66); rr(r,0x0f6e,x.fp[i],AX);
            continue;
        }
        if (count == 10) continue;
        int h = x.host[i] = pool[count++];
        if (count > 4) {
            x.saved[x.count++] = h;
            rex(r,0,0,h);
            byte(r,0x50 + (h&7));
        }
        slot(r,0x8b,h,i);
    }
    if (r->recursive) prepare_frame(&x);
    for (int pc = r->start; pc < r->end; ++pc) {
        int n = pc-r->start;
        if (r->pass && r->pos[n] != r->length) return "layout";
        r->pos[n] = r->length;
#ifdef LJ_REC_AUDIT
        if (r->recursive) audit_stop(&x,pc);
#endif

#ifdef LJ_TEST_EXIT
        if (pc == LJ_TEST_EXIT) finish(&x,pc,LJ_GUARD);
#endif
#ifdef DVM_EMBEDDED
        if (r->ins[n].op >= 0) {
            mem(r,0x83,7,DI,offsetof(lj_frame,fuel),0); byte(r,0);
            guard(&x,pc,5,LJ_YIELD);
            mem(r,0xff,1,DI,offsetof(lj_frame,fuel),0);
        }
#endif
        const char *error = operation(&x,r->ins+n,pc);
        if (error) return error;
    }
    finish(&x,r->end,LJ_EXIT);
    emit_exits(&x);
    return NULL;
}
