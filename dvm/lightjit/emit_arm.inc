/* A32 ARMv5TE and A64 leaf functions. Only caller-saved registers:
   r0/x0 frame, r1/x1 bank, r2/w2 source, r3/w3 destination, IP scratch. */
#ifdef __aarch64__
#define ARM(a,b) (b)
#else
#define ARM(a,b) (a)
#endif

static void constant(lj_region *r, unsigned reg, uint32_t v) {
#ifdef __aarch64__
    put(r,0x52800000 | ((v & 65535)<<5) | reg);
    put(r,0x72a00000 | ((v >> 16)<<5) | reg);
#else
    put(r,0xe3a00000 | (reg<<12) | (v & 255));
    for (unsigned shift = 8; shift < 32; shift += 8)
        if ((v >> shift) & 255)
            put(r,0xe3800000 | (reg<<16) | (reg<<12) |
                  ((16-shift/2)<<8) | ((v >> shift) & 255));
#endif
}
static void access32(lj_region *r, int store, unsigned reg, unsigned base, unsigned offset) {
    put(r,ARM((store ? 0xe5800000 : 0xe5900000) | (base<<16) | (reg<<12) | offset,
              (store ? 0xb9000000 : 0xb9400000) | ((offset/4)<<10) | (base<<5) | reg));
}
static void arm_exit(lj_region *r, int pc, int reason) {
    constant(r,2,pc);
    access32(r,1,2,0,offsetof(lj_frame,next_pc));
    constant(r,0,reason);
    put(r,ARM(0xe12fff1e,0xd65f03c0)); /* bx lr / ret */
}
static uint32_t branch_word(int from, int to, int cond) {
    int diff = (to-from)/4;
    if (cond == 14)
        return ARM(0xea000000 | ((diff-2)&0xffffff),0x14000000 | (diff&0x3ffffff));
    return ARM(((uint32_t)cond<<28) | 0x0a000000 | ((diff-2)&0xffffff),
               0x54000000 | ((diff&0x7ffff)<<5) | cond);
}
static void skip_exit(lj_region *r, int ok, int pc, int reason) {
    int start = r->length;
    put(r,0);
    arm_exit(r,pc,reason);
    uint32_t word = branch_word(start,r->length,ok);
    if (!r->error) memcpy(r->code+start,&word,4);
}
static void arm_jump(lj_region *r, lj_ins *x) {
    int cond = 14, op = x->op;
    if (op != 22) {
        if (op == 34 || op == 35) op -= 9;
        if (op >= 43) op = 73-op;
        static const int mask[] = {1,1,2,3,3,2};
        access32(r,0,2,0,offsetof(lj_frame,flags));
        constant(r,3,mask[op-25]);
        put(r,ARM(0xe1120003,0x6a03005f)); /* tst r2,r3 */
        cond = op == 25 || op == 27 || op == 28;
    }
    if (internal(r,x->target))
        put(r,branch_word(r->length,r->pos[x->target-r->start],cond));
    else if (cond == 14) arm_exit(r,x->target,LJ_EXIT);
    else skip_exit(r,cond^1,x->target,LJ_EXIT);
}
static void operand(lj_region *r, unsigned reg, lj_arg a) {
    if (a.immediate) constant(r,reg,a.value);
    else access32(r,0,reg,1,a.base*sizeof(dvm_reg_u));
}

/* For aligned word moves, prove both the base and the final address in
   bounds. A rejected address is still pending at the interpreter PC. */
static void word_move(lj_region *r, lj_ins *x, int pc) {
    int store = x->b.memory;
    lj_arg a = store ? x->b : x->a;
    operand(r,3,a);
    constant(r,12,MAX_MEMORY_SIZE-4);
    put(r,ARM(0xe153000c,0x6b0c007f));
    skip_exit(r,9,pc,LJ_GUARD);
    if (a.disp) {
        constant(r,2,a.disp);
        put(r,ARM(0xe0833002,0x0b020063));
        put(r,ARM(0xe153000c,0x6b0c007f));
        skip_exit(r,9,pc,LJ_GUARD);
    }
    put(r,ARM(0xe3130003,0x7200047f));
    skip_exit(r,0,pc,LJ_GUARD);
    put(r,ARM(0xe590c004,0xf940040c)); /* frame->memory */
    put(r,ARM(0xe08c3003,0x8b030183));
    if (store) operand(r,2,x->a);
    access32(r,store,2,3,0);
    if (!store) access32(r,1,2,1,x->b.base*sizeof(dvm_reg_u));
}

static const char *generate(lj_region *r) {
    put(r,ARM(0xe5901000,0xf9400001)); /* frame->regs */
    for (int pc = r->start; pc < r->end; ++pc) {
        int k = pc-r->start;
        if (r->pass && r->pos[k] != r->length) return "layout";
        r->pos[k] = r->length;
        lj_ins *x = r->ins+k;
        int op = x->op;
        if (op < 0 || op == 31) { arm_exit(r,pc,LJ_EXIT); continue; }
#ifdef DVM_EMBEDDED
        access32(r,0,2,0,offsetof(lj_frame,fuel));
        put(r,ARM(0xe2522001,0x71000442));
        skip_exit(r,2,pc,LJ_YIELD); /* no borrow */
        access32(r,1,2,0,offsetof(lj_frame,fuel));
#endif
        if (!op) continue;
        if (lj_branch(op)) { arm_jump(r,x); continue; }
        if (x->a.memory || x->b.memory) {
            if ((op != 2 && op != 36) || (x->a.memory && x->b.memory) ||
                x->a.index >= 0 || x->b.index >= 0) return "arm-address";
            word_move(r,x,pc);
            continue;
        }
        int unary = op == 7 || op == 8 || op == 15 || op == 41;
        lj_arg dest = unary ? x->a : x->b;
        operand(r,2,x->a);
        if (!unary) operand(r,3,dest);
        switch (op) {
        case 2: case 36: put(r,ARM(0xe1a03002,0x2a0203e3)); break;
        case 7: put(r,ARM(0xe2823001,0x11000443)); break;
        case 8: put(r,ARM(0xe2423001,0x51000443)); break;
        case 9: put(r,ARM(0xe0833002,0x0b020063)); break;
        case 10: put(r,ARM(0xe0433002,0x4b020063)); break;
        case 11: put(r,ARM(0xe0030392,0x1b027c63)); break;
        case 15: put(r,ARM(0xe1e03002,0x2a2203e3)); break;
        case 16: put(r,ARM(0xe0233002,0x4a020063)); break;
        case 17: put(r,ARM(0xe1833002,0x2a020063)); break;
        case 18: put(r,ARM(0xe0033002,0x0a020063)); break;
        case 19: case 20:
            put(r,ARM(0xe352001f,0x71007c5f));
            skip_exit(r,9,pc,LJ_GUARD);
            put(r,op == 19 ? ARM(0xe1a03213,0x1ac22063) : ARM(0xe1a03253,0x1ac22863));
            break;
        case 21:
            put(r,ARM(0xe1530002,0x6b02007f)); /* cmp */
            put(r,ARM(0xe3a03000,0x1a9f17e3)); /* mov 0 / cset eq */
            put(r,ARM(0x03a03001,0x1a9fd7e2)); /* moveq 1 / cset gt */
            put(r,ARM(0xc3a03002,0x0b020463)); /* movgt 2 / add shifted */
            access32(r,1,3,0,offsetof(lj_frame,flags));
            continue;
        case 41: put(r,ARM(0xe2623000,0x4b0203e3)); break;
        default: return "arm-opcode";
        }
        access32(r,1,3,1,dest.base*sizeof(dvm_reg_u));
    }
    arm_exit(r,r->end,LJ_EXIT);
    return NULL;
}
#undef ARM
