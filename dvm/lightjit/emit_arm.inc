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

/* DVM frame-relative addresses use byte displacements from a word index.
   Even a valid local can be unaligned. Synthesize these with byte transfers
   on ARMv5, which rotates an unaligned word load. The verifier and enter()
   establish the whole local range before executing the region. */
static void local_word(lj_region *r, int store) {
    for (unsigned n = 0; n < 4; ++n) {
        unsigned shift = n * 8;
        if (store) {
            if (n) put(r,ARM(0xe1a0c022 | (shift<<7),0x53007c4c | (shift<<16)));
            unsigned src = n ? 12 : 2;
            put(r,ARM(0xe5c30000 | (src<<12) | n,0x39000060 | (n<<10) | src));
        } else {
            unsigned dest = n ? 12 : 2;
            put(r,ARM(0xe5d30000 | (dest<<12) | n,0x39400060 | (n<<10) | dest));
            if (n) put(r,ARM(0xe182200c | (shift<<7),0x2a0c0042 | (shift<<10)));
        }
    }
}

/* A rejected address is still pending at the interpreter PC. */
static void word_move(lj_region *r, lj_ins *x, int pc) {
    int store = x->b.memory;
    lj_arg a = store ? x->b : x->a;
    operand(r,3,a);
    if (!a.global && !a.prechecked && a.base != EBP) {
        constant(r,12,LJ_WINDOW);
        put(r,ARM(0xe153000c,0x6b0c007f));
        skip_exit(r,3,pc,LJ_GUARD); /* unsigned base < window */
        put(r,ARM(0xe590c000 | offsetof(lj_frame,span),
                  0xf940000c | (offsetof(lj_frame,span)/8 << 10)));
        put(r,ARM(0xe7dcc003,0x3863698c)); /* ldrb ip,[ip,r3] */
        if (a.index >= 0) {
            access32(r,0,2,1,a.index*sizeof(dvm_reg_u));
            put(r,ARM(0xe152012c,0x6b4c085f)); /* cmp r2,ip,lsr #2 */
            skip_exit(r,3,pc,LJ_GUARD);
            put(r,ARM(0xe0833102,0x0b020863)); /* add r3,r3,r2,lsl #2 */
        } else {
            constant(r,2,a.disp+4);
            put(r,ARM(0xe15c0002,0x6b02019f));
            skip_exit(r,2,pc,LJ_GUARD);
        }
    }
    if (a.disp) {
        constant(r,2,a.disp);
        put(r,ARM(0xe0833002,0x0b020063));
    }
    if (a.base != EBP) {
        put(r,ARM(0xe3130003,0x7200047f));
        skip_exit(r,0,pc,LJ_GUARD);
    }
    put(r,ARM(0xe590c004,0xf940040c)); /* frame->memory */
    put(r,ARM(0xe08c3003,0x8b030183));
    if (store) operand(r,2,x->a);
    if (a.base == EBP) local_word(r,store);
    else access32(r,store,2,3,0);
}

/* r2/w2 holds a DVM frame index. Form a full-width pointer in ip/x12. */
static void frame_slot(lj_region *r) {
    put(r,ARM(0xe590c004,0xf940040c));
    put(r,ARM(0xe08cc102,0x8b02098c));
}

static void frame_bounds(lj_region *r,int pc) {
    constant(r,3,MAX_MEMORY_SIZE/4-2);
    put(r,ARM(0xe1520003,0x6b03005f));
    skip_exit(r,9,pc,LJ_GUARD);
    access32(r,0,3,0,offsetof(lj_frame,stack_floor));
    put(r,ARM(0xe1520003,0x6b03005f));
    skip_exit(r,2,pc,LJ_GUARD);
}

static void arm_recurse(lj_region *r,int pc) {
    access32(r,0,2,1,ESP*sizeof(dvm_reg_u));
    put(r,ARM(0xe2422002,0x51000842)); /* sub r2,#2 */
    frame_bounds(r,pc);
    frame_slot(r);
    constant(r,3,pc);
    access32(r,1,3,12,4);
    access32(r,0,3,1,EBP*sizeof(dvm_reg_u));
    access32(r,1,3,12,0);
    access32(r,1,2,1,ESP*sizeof(dvm_reg_u));
    access32(r,1,2,1,EBP*sizeof(dvm_reg_u));
    /* Signed less-than determines FLAGS exactly. Other predicates use
       the original prologue, including its explicit flag calculation. */
    if ((LJ_REC & LEAF_CALL) && r->leaf && r->condition==29) {
        access32(r,0,2,1,r->arg*sizeof(dvm_reg_u));
        constant(r,3,r->limit);
        put(r,ARM(0xe1520003,0x6b03005f));
        put(r,branch_word(r->length,r->pos[0],10)); /* b.ge */
        for (int k=1;k<=r->saves;k++) word_move(r,r->ins+k,pc);
        access32(r,0,2,1,r->value*sizeof(dvm_reg_u));
        access32(r,1,2,1,r->result*sizeof(dvm_reg_u));
        constant(r,3,0);
        access32(r,1,3,0,offsetof(lj_frame,flags));
        access32(r,0,2,1,EBP*sizeof(dvm_reg_u));
        frame_slot(r);
        access32(r,0,3,12,0);
        access32(r,1,3,1,EBP*sizeof(dvm_reg_u));
        put(r,ARM(0xe2822002,0x11000842));
        access32(r,1,2,1,ESP*sizeof(dvm_reg_u));
    } else put(r,branch_word(r->length,r->pos[0],14));
}

static void arm_unwind(lj_region *r,int pc) {
    access32(r,0,2,1,EBP*sizeof(dvm_reg_u));
    access32(r,0,3,0,offsetof(lj_frame,root_bp));
    put(r,ARM(0xe1520003,0x6b03005f));
    skip_exit(r,1,pc,LJ_EXIT);
    frame_bounds(r,pc);
    frame_slot(r);
    access32(r,0,3,12,4);
    for (int j=0;j<r->recursive;j++) {
        constant(r,12,r->call[j].pc);
        put(r,ARM(0xe153000c,0x6b0c007f));
        int skip=r->length;
        put(r,0);
        frame_slot(r);
        access32(r,0,3,12,0);
        if (r->fixed) {
            constant(r,12,r->reserve+2);
            put(r,ARM(0xe082c00c,0x0b0c004c)); /* add ip,r2,ip */
            put(r,ARM(0xe153000c,0x6b0c007f));
            skip_exit(r,0,pc,LJ_GUARD);
        }
        access32(r,1,3,1,EBP*sizeof(dvm_reg_u));
        put(r,ARM(0xe2822002,0x11000842));
        access32(r,1,2,1,ESP*sizeof(dvm_reg_u));
        int dest=r->call[j].next;
        if (dest==r->end) arm_exit(r,dest,LJ_EXIT);
        else put(r,branch_word(r->length,r->pos[dest-r->start],14));
        uint32_t next=branch_word(skip,r->length,1);
        if (!r->error) memcpy(r->code+skip,&next,4);
    }
    arm_exit(r,pc,LJ_GUARD);
}

static const char *generate(lj_region *r) {
    put(r,ARM(0xe5901000,0xf9400001)); /* frame->regs */
    if (r->recursive) {
        access32(r,0,2,1,EBP*sizeof(dvm_reg_u));
        frame_bounds(r,r->start);
    }
    for (int pc = r->start; pc < r->end; ++pc) {
        int k = pc-r->start;
        if (r->pass && r->pos[k] != r->length) return "layout";
        r->pos[k] = r->length;
        lj_ins *x = r->ins+k;
        int op = x->op;
        if (op == 23) { arm_recurse(r,pc); continue; }
        if (op == 31 && r->recursive) { arm_unwind(r,pc); continue; }
        if (op < 0 || op == 31) { arm_exit(r,pc,LJ_EXIT); continue; }
#ifdef DVM_EMBEDDED
        access32(r,0,2,0,offsetof(lj_frame,fuel));
        put(r,ARM(0xe2522001,0x71000442));
        skip_exit(r,2,pc,LJ_YIELD); /* no borrow */
        access32(r,1,2,0,offsetof(lj_frame,fuel));
#endif
        if (!op) continue;
        if (lj_branch(op)) { arm_jump(r,x); continue; }
        int unary = op == 7 || op == 8 || op == 14 || op == 15 || op == 41;
        lj_arg dest = unary ? x->a : x->b;
        if (dest.memory) {
            if ((op != 2 && op != 36) || x->a.memory) return "arm-address";
            word_move(r,x,pc);
            continue;
        }
        if (x->a.memory) word_move(r,x,pc);
        else operand(r,2,x->a);
        if (!unary) operand(r,3,dest);
        if (x->address_math) {
            constant(r,12,op == 11 ? MAX_MEMORY_SIZE/4 : LJ_WINDOW);
            put(r,ARM(0xe153000c,0x6b0c007f));
            skip_exit(r,3,pc,LJ_GUARD);
            if (op == 9) {
                put(r,ARM(0xe3120003,0x7200045f)); /* tst r2,#3 */
                skip_exit(r,0,pc,LJ_GUARD);
                put(r,ARM(0xe590c000 | offsetof(lj_frame,span),
                          0xf940000c | (offsetof(lj_frame,span)/8 << 10)));
                put(r,ARM(0xe7dcc003,0x3863698c));
                put(r,ARM(0xe152000c,0x6b0c005f)); /* cmp r2,ip */
                skip_exit(r,3,pc,LJ_GUARD);
            }
        }
        switch (op) {
        case 2: case 36: put(r,ARM(0xe1a03002,0x2a0203e3)); break;
        case 7: put(r,ARM(0xe2823001,0x11000443)); break;
        case 8: put(r,ARM(0xe2423001,0x51000443)); break;
        case 9: put(r,ARM(0xe0833002,0x0b020063)); break;
        case 10: put(r,ARM(0xe0433002,0x4b020063)); break;
        case 11: put(r,ARM(0xe0030392,0x1b027c63)); break;
#ifdef __aarch64__
        case 12: case 13: {
            put(r,0x7100005f); /* cmp w2,#0 */
            skip_exit(r,1,pc,LJ_GUARD);
            put(r,0x3100045f); /* cmn w2,#1 */
            int skip = r->length;
            put(r,0); /* b.ne sdiv */
            put(r,0x52b0000c); /* mov w12,#INT_MIN */
            put(r,0x6b0c007f);
            skip_exit(r,1,pc,LJ_GUARD);
            uint32_t safe = branch_word(skip,r->length,1);
            if (!r->error) memcpy(r->code+skip,&safe,4);
            put(r,0x1ac20c6c); /* sdiv w12,w3,w2 */
            if (op == 12) put(r,0x2a0c03e3);
            else {
                put(r,0x1b028d83); /* msub w3,w12,w2,w3 */
                access32(r,1,3,0,offsetof(lj_frame,remainder));
                continue;
            }
            break;
        }
        case 14: access32(r,0,3,0,offsetof(lj_frame,remainder)); break;
        case 37: case 38: case 39: case 40: case 42: case 47: case 48:
            /* Scalar single precision. s0 and s1 are caller-saved. */
            put(r,0x1e270060); /* fmov s0,w3 */
            put(r,0x1e270041); /* fmov s1,w2 */
            if (op == 42) {
                put(r,0x1e212000); /* fcmp s0,s1 */
                put(r,0x1a9f17e3); /* cset w3,eq */
                put(r,0x1a9fd7e2); /* cset w2,gt, unordered gives zero */
                put(r,0x0b020463);
                access32(r,1,3,0,offsetof(lj_frame,flags));
                continue;
            }
            if (op == 48) {
                constant(r,3,0xcf000000); /* -2^31 */
                put(r,0x1e270060); put(r,0x1e202020);
                skip_exit(r,10,pc,LJ_GUARD); /* ordered >= */
                constant(r,3,0x4f000000); /* +2^31 */
                put(r,0x1e270060); put(r,0x1e202020);
                skip_exit(r,4,pc,LJ_GUARD); /* ordered < */
                put(r,0x1e380023); /* fcvtzs w3,s1 */
            } else {
                static const uint32_t fp[] = {0x1e212800,0x1e213800,0x1e210800,0x1e211800};
                put(r,op == 47 ? 0x1e220040 : fp[op-37]);
                put(r,0x1e260003); /* fmov w3,s0 */
            }
            break;
#endif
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
