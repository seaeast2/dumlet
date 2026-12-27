/* Test-only scalar implementation of the normalized loop IR. Replay a
   separate input up to the FIRST exit, independently of the DVM oracle. */
static int32_t *word(lj_frame *f, lj_arg *a, int32_t *temporary) {
    *temporary = a->value;
    int32_t *p = a->immediate ? temporary : &f->regs[a->base].i32;
    if (!a->memory) return p;
    int64_t off = (int64_t)*p + a->disp;
    if (a->index >= 0) off += (int64_t)f->regs[a->index].i32 * a->scale;
    assert(off >= 0 && off+4 <= f->size);
    return (int32_t *)(f->memory + off);
}

static void reference(lj_region *r, lj_frame *f, int stop) {
    int pc = r->start, fuel = 5000000;
    while (pc >= r->start && pc < r->end) {
#ifdef LJ_REC_AUDIT
        if (pc==stop && (!f->stop_depth || f->depth==(unsigned)f->stop_depth)) break;
#else
        if (pc==stop) break;
#endif
        assert(--fuel);
        lj_ins *i = &r->ins[pc-r->start];
        int op = i->op;
        if (op < 0) break;
        ++pc;
        if (op == 23 || op == 31) {
            int *sp=&f->regs[ESP].i32, *bp=&f->regs[EBP].i32;
            int *stack=(int *)f->memory;
            if (op==23) {
                stack[--*sp]=pc-1;
                stack[--*sp]=*bp;
                *bp=*sp;
                pc=r->start;
#ifdef LJ_REC_AUDIT
                f->depth++;
#endif
            } else {
                if (*bp==(int)f->root_bp) { --pc; break; }
                *sp=*bp;
                *bp=stack[(*sp)++];
                pc=stack[(*sp)++]+1;
#ifdef LJ_REC_AUDIT
                f->depth--;
#endif
            }
            continue;
        }
        if (op == 22) { pc = i->target; continue; }
        if (lj_branch(op)) {
            int equal = f->flags & 1, greater = f->flags & 2;
            int taken = op == 25 || op == 34 ? equal :
                        op == 26 || op == 35 ? !equal :
                        op == 27 || op == 46 ? greater :
                        op == 28 || op == 45 ? equal || greater :
                        op == 29 || op == 44 ? !equal && !greater : !greater;
            if (taken) pc = i->target;
            continue;
        }
        int32_t ta, tb, a, b;
        int32_t *src = word(f,&i->a,&ta);
        int single = op == 7 || op == 8 || op == 14 || op == 15 || op == 41;
        int32_t *dst = single ? src : word(f,&i->b,&tb);
        memcpy(&a,src,4);
        memcpy(&b,dst,4);
        switch (op) {
        case 2: b = a; break;
        case 7: ++b; break;
        case 8: --b; break;
        case 9: b += a; break;
        case 10: b -= a; break;
        case 11: b *= a; break;
        case 12: b /= a; break;
        case 13: f->remainder = b%a; continue;
        case 14: b = f->remainder; break;
        case 15: b = ~b; break;
        case 16: b ^= a; break;
        case 17: b |= a; break;
        case 18: b &= a; break;
        case 19: b = (uint32_t)b << a; break;
        case 20: b >>= a; break;
        case 21: f->flags = b == a ? 1 : b > a ? 2 : 0; continue;
        case 41: b = -b; break;
        case 37: case 38: case 39: case 40: case 42: case 47: case 48: {
            float u, v;
            memcpy(&u,&a,4);
            memcpy(&v,&b,4);
            if (op == 42) { f->flags = v == u ? 1 : v > u ? 2 : 0; continue; }
            if (op == 48) { b = (int)u; break; }
            if (op == 47) v = (float)a;
            else if (op == 37) v += u;
            else if (op == 38) v -= u;
            else if (op == 39) v *= u;
            else v /= u;
            memcpy(&b,&v,4);
            break;
        }
        default: assert(0);
        }
        memcpy(dst,&b,4);
    }
    f->next_pc = pc;
}

#if defined(__aarch64__) || defined(__arm__)
extern unsigned checked_entry(lj_frame *, lj_entry);
#else
static unsigned checked_entry(lj_frame *f, lj_entry entry) { return entry(f); }
#endif

/* Never execute an out-of-range C conversion. Check the generated exit
   before the invalid operation and all observable fields directly. */
static void float_guards(dvm_ctx *vm, char *path) {
    assert(!dvm_interpret(vm,path));
    lj_state *j = vm->lj;
    assert(j->loops[3]);
    lj_site *s = j->sites+j->loops[3]-1;
    lj_region *r = calloc(1,sizeof *r);
    assert(r && !lj_verify(vm,s,r) && !lj_emit(r) && !lj_publish(j,s,r));
    free(r);
    uint32_t invalid[] = {0x7fc00000,0x7f800000,0xff800000,0x4f000000,0xcf000001};
    for (unsigned k=0;k<sizeof invalid/sizeof *invalid;k++) {
        dvm_reg_u bank[NReg] = {0};
        bank[XMM0].i32 = invalid[k];
        bank[ECX].i32 = 77;
        lj_frame f = {.regs=bank,.flags=2,.remainder=-33};
        assert(checked_entry(&f,(lj_entry)s->page)==LJ_GUARD && f.next_pc==3);
        assert(f.flags==2 && f.remainder==-33 && bank[ECX].i32==77);
    }
}

static void first_exit(dvm_ctx *vm) {
    lj_state *j = vm->lj;
    if (!j->loops[3]) return;
    lj_site *s = &j->sites[j->loops[3]-1];
    if (!s->page) return;
    lj_region *r = calloc(1,sizeof *r);
    assert(r && !lj_verify(vm,s,r));
    dvm_reg_u bank[2][NReg] = {0};
    unsigned char *buf = calloc(2,MAX_MEMORY_SIZE);
    assert(buf);
    lj_frame f[2] = {0};
    for (int k = 0; k < 2; ++k) {
        f[k].regs = bank[k];
        for (int n = 1; n < NReg; ++n) bank[k][n].i32 = 177*n-249;
        f[k].memory = buf+k*MAX_MEMORY_SIZE;
        f[k].size = MAX_MEMORY_SIZE;
        f[k].span = j->span;
    }
    unsigned status = checked_entry(f,(lj_entry)s->page);
    reference(r,f+1,status == LJ_GUARD ? (int)f->next_pc : -1);
    assert(f[0].next_pc == f[1].next_pc && f[0].flags == f[1].flags);
    assert(f[0].remainder == f[1].remainder);
    assert(!memcmp(bank[0],bank[1],sizeof bank[0]));
    assert(!memcmp(buf,buf+MAX_MEMORY_SIZE,MAX_MEMORY_SIZE));
    free(buf);
    free(r);
}
