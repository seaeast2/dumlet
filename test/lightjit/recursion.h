/* Exercise the generated entry in isolation. The caller's record and all
   unused stack bytes are canaries, including memory below a popped frame. */
static void check_frame(dvm_ctx *vm,lj_region *r,lj_entry entry,int arg,int stop,
                        int depth,int floor,int corrupt) {
    unsigned char *buf=malloc(2*MAX_MEMORY_SIZE);
    assert(buf);
    memset(buf,0x5a,2*MAX_MEMORY_SIZE);
    dvm_reg_u regs[2][NReg] = {0};
    lj_frame f[2]={0};
    const int bp=120000;
    for (int i=0;i<2;i++) {
        for (int j=0;j<NReg;j++) regs[i][j].i32=0x1500+j;
        regs[i][ESP].i32=regs[i][EBP].i32=bp;
        regs[i][EDI].i32=arg;
        f[i]=(lj_frame){.regs=regs[i],.memory=buf+i*MAX_MEMORY_SIZE,
            .flags=1,.remainder=-23,.size=MAX_MEMORY_SIZE,.span=vm->lj->span,
            .root_bp=bp,.stack_floor=floor};
        if (corrupt) {
            int *words=(int *)f[i].memory;
            words[bp]=corrupt==1 ? bp+r->reserve+2 : -1;
            words[bp+1]=corrupt==1 ? INT32_MAX : r->call[0].pc;
            f[i].root_bp=bp+r->reserve+2;
        }
#ifdef LJ_REC_AUDIT
        f[i].depth=f[i].deepest=1;
        f[i].stop_pc=floor || corrupt ? 0 : stop;
        f[i].stop_depth=depth;
#endif
    }
    unsigned status=checked_entry(f,entry);
    reference(r,f+1,stop);
    assert(status==(stop>0 ? LJ_GUARD : LJ_EXIT));
    assert(f[0].next_pc==f[1].next_pc && f[0].flags==f[1].flags);
    assert(f[0].remainder==f[1].remainder);
    assert(!memcmp(regs[0],regs[1],sizeof regs[0]));
    assert(!memcmp(buf,buf+MAX_MEMORY_SIZE,MAX_MEMORY_SIZE));
#ifdef LJ_REC_AUDIT
    lj_frame *a=f;
    assert(a->depth==f[1].depth);
    if (stop>0)
        printf("guard pc=%u depth=%u reason=%s\n",a->next_pc,a->depth,
               corrupt==1?"return-pc":corrupt==2?"parent-bp":floor?"stack-floor":"forced");
    if (arg==24) {
        assert(a->depth==1 && a->deepest==24 && a->leaves==75025);
        assert(a->calls[0]==75024 && a->calls[1]==75024);
        assert(!memcmp(a->calls,a->returns,sizeof a->calls));
        assert(!a->shortcuts || a->shortcuts==a->leaves);
        printf("roots=1 calls=%u,%u returns=%u,%u leaves=%u direct=%u depth=%u\n",
            a->calls[0],a->calls[1],a->returns[0],a->returns[1],
            a->leaves,a->shortcuts,a->deepest);
    }
#endif
    free(buf);
}

static void recursion_test(dvm_ctx *vm,char *file,const char *dump) {
    assert(!dvm_interpret(vm,file));
    lj_site *site=vm->lj->sites;
    lj_region *r=calloc(1,sizeof *r);
    assert(r && !lj_verify(vm,site,r) && r->recursive==2 && r->leaf && !lj_emit(r));
    if (dump) {
        FILE *out=fopen(dump,"wb");
        assert(out && fwrite(r->code,1,r->length,out)==(size_t)r->length);
        assert(!fclose(out));
        for (int k=0;k<r->end-r->start;k++)
            printf("pc %d %d %d\n",r->start+k,r->ins[k].op,r->pos[k]);
        printf("total %d\n",r->length);
    }
    /* An indirect or external (including ARC) call must never reuse
       the direct edge, even if a stale target still names the entry. */
    for (int kind=2;kind<=4;kind+=2) {
        int pc=r->call[0].pc;
        lj_region *bad=calloc(1,sizeof *bad);
        assert(bad && vm->prog->instr[pc]==23);
        vm->lj->info[pc].direct=0;
        vm->prog->instr[pc]=23+kind*256;
        const char *error=lj_verify(vm,site,bad);
        assert(error && !strcmp(error,"call") && !bad->recursive);
        vm->prog->instr[pc]=23;
        vm->lj->info[pc].direct=1;
        free(bad);
    }
    assert(!lj_publish(vm->lj,site,r));
    lj_entry entry=(lj_entry)site->page;
    int first=r->call[0].pc, limit=120000-r->reserve-2;
    int leaf_leave=r->start+r->leaf+r->saves+1;
    dvm_reg_u regs[NReg]={0};
    lj_frame invalid={.regs=regs,.stack_floor=1000};
    const int bad[]={-1,999,MAX_MEMORY_SIZE/4,INT32_MAX};
    for (unsigned k=0;k<sizeof bad/sizeof *bad;++k) {
        regs[ESP].i32=regs[EBP].i32=bad[k];
        assert(checked_entry(&invalid,entry)==LJ_GUARD && invalid.next_pc==(unsigned)r->start);
        assert(regs[ESP].i32==bad[k] && regs[EBP].i32==bad[k]);
    }
    check_frame(vm,r,entry,24,0,0,0,0);
    check_frame(vm,r,entry,2,0,0,limit-1,0);
    check_frame(vm,r,entry,2,0,0,limit,0);
    check_frame(vm,r,entry,2,first,1,limit+1,0);
    check_frame(vm,r,entry,1,leaf_leave,1,0,1);
    check_frame(vm,r,entry,1,leaf_leave,1,0,2);
#ifdef LJ_REC_AUDIT
    int points[]={first,first+1,r->call[1].pc,r->start+r->leaf,leaf_leave,leaf_leave,r->start+r->leaf-2};
    int levels[]={1,2,3,6,6,5,2};
    for (int k=0;k<7;k++) {
        check_frame(vm,r,entry,6,points[k],levels[k],0,0);
        /* Repeat the interruption with the real DVM taking over. */
        dvm_ctx *oracle=create(LJ_OFF,0);
        assert(!dvm_interpret(oracle,file));
        dvm_run(oracle);
        vm->lj->stop_pc=points[k];
        vm->lj->stop_depth=levels[k];
        vm->lj->opt.calls=1;
        site->calls=1;
        dvm_run(vm);
        assert(!vm->lj->stop_pc && site->guard_exits==(unsigned)k+1);
        assert(!memcmp(oracle->mem->registers,vm->mem->registers,NReg*sizeof(dvm_reg_u)));
        assert(oracle->mem->FLAGS==vm->mem->FLAGS && oracle->mem->remainder==vm->mem->remainder);
        assert(!memcmp(oracle->mem->mem_space,vm->mem->mem_space,MAX_MEMORY_SIZE));
        dvm_vm_destroy(oracle);
    }
#endif
    free(r);
}
