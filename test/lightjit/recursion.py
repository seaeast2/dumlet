"""VM fixtures independent of source-level optimizer choices."""


def tree(sites, n, threshold=2, reverse=False, subtract=False, extra=False):
    # Children have the same argument. Keep the partial reduction across
    # calls. The one-site case deliberately has a non-tail continuation.
    load = "\tmovi %ebx, %edi\n\tsubi $1, %edi\n\tcall walk.ii\n"
    body = load
    for _ in range(1, sites):
        body += "\tmovi %eax, %r12\n" + load
        body += "\tsubi %r12, %eax\n" if subtract else "\taddi %r12, %eax\n"
    if sites == 1:
        body += "\taddi $1, %eax\n"
    end = "\tmovi -8(%ebp), %r12\n\tmovi -4(%ebp), %ebx\n\tleave\n\tret\n"
    leaf = "\tmovi %ebx, %eax\n" + end
    if reverse:
        paths = "\tjge .Lchildren\n" + leaf + ".Lchildren:\n" + body + end
    else:
        paths = "\tjl .Ldone\n" + body + end + ".Ldone:\n" + leaf
    if extra:
        paths = "\tcmpi $0, %ebx\n\tje .Lzero\n\tcmpi $2, %ebx\n" + paths + ".Lzero:\n" + leaf
    return (".text\n.globl walk.ii\nwalk.ii:\n\tpush %ebp\n\tmovi %esp, %ebp\n"
            "\tsubi $16, %esp\n\tmovi %ebx, -4(%ebp)\n\tmovi %r12, -8(%ebp)\n"
            f"\tmovi %edi, %ebx\n\tcmpi ${threshold}, %ebx\n" + paths +
            ".globl main.i\nmain.i:\n\tpush %ebp\n\tmovi %esp, %ebp\n"
            f"\tmovi ${n}, %edi\n\tcall walk.ii\n\tleave\n\tret\n.section .end\n")


def cases(fib):
    a, b = 0, 1
    for i in range(29):
        if i in (0, 1, 2, 3, 10, 20, 24, 28):
            yield fib.replace("$24, %edi", f"${i}, %edi"), a, i >= 2
        a, b = b, a+b
    yield fib.replace("$24, %edi", "$-1, %edi"), -1, False
    for sites in range(1, 6):
        yield tree(sites, 6), (6 if sites == 1 else sites**5), sites != 5
    yield tree(2, 8, threshold=4), 3*2**5, True
    yield tree(2, 7, reverse=True), 64, True
    yield tree(2, 6, extra=True), 32, True
    yield tree(3, 7, subtract=True), 1, True
    yield fib.replace("addi %r12, %eax", "subi %r12, %eax").replace("$24, %edi", "$6, %edi"), -8, True
    # A second argument carries the accumulator.
    acc = tree(1, 31).replace("walk.ii", "sum.iii").replace(
        "\tcall sum.iii\n\taddi $1, %eax", "\taddi %ebx, %esi\n\tcall sum.iii").replace(
        "\tmovi %ebx, %eax", "\tmovi %esi, %eax").replace(
        "\tmovi $31, %edi", "\tmovi $31, %edi\n\tmovi $7, %esi")
    yield acc, 502, True
    for cond, value in [("je",1), ("jne",1), ("jg",2), ("jge",1), ("jle",1)]:
        op = "addi" if cond in ("jg","jge") else "subi"
        start = -4 if op=="addi" else (2 if cond=="jne" else 6)
        source = tree(1,start,threshold=2 if cond=="jne" else 1)
        source = source.replace("jl .Ldone",cond+" .Ldone").replace("subi $1, %edi",op+" $1, %edi")
        yield source, value+abs(start-value), True


def exercise(work, fib, execute, host, run):
    path = work/"recursive.vm"
    count = 0
    for code, answer, eligible in cases(fib):
        path.write_text(code)
        for mode in ("off", "profile", "auto"):
            data = execute(path,"--lightjit-calls=1",mode=mode,count=2)
            assert all(row["eax"] == answer for row in data["runs"]), (count,answer,data)
            if mode != "auto":
                assert not data["stats"]["hits"], data
            elif eligible:
                assert data["stats"]["hits"] and not data["stats"]["regions"][0]["guard_exits"], data
            elif "walk.ii" in code:
                assert data["stats"]["regions"][0]["fallback_reason"]=="call-limit", data
                assert not data["stats"]["hits"]
        if eligible:
            run(*host,"state",path)
        count += 1
    path.write_text(fib.replace("$24, %edi","$6, %edi"))
    audit = run(*host,"recursion",path).decode().strip()
    if audit:
        print(audit)
    debug = execute(path,"-d","--lightjit-calls=1")
    assert debug["stats"]["disabled"]=="async-or-debug" and not debug["stats"]["hits"]
    assert debug["runs"][0]["eax"]==8
    # A recursive call whose target is a different function is not a
    # self edge. Neither member of a mutual cycle can use this lowering.
    a = tree(1,9)
    head,main = a.split(".globl main.i")
    peer = head.replace("walk.ii","other.ii").replace(".Ldone",".Lother")
    path.write_text(head.replace("call walk.ii","call other.ii") +
                    peer.replace("call other.ii","call walk.ii") + ".globl main.i" + main)
    mutual = execute(path,"--lightjit-calls=1")
    assert mutual["runs"][0]["eax"]==9 and not mutual["stats"]["hits"]
    assert all(s["fallback_reason"]=="call" for s in mutual["stats"]["regions"][:2])
    path.write_text(fib.replace("$24, %edi","$6, %edi"))
    disabled=execute(path,"--lightjit-code-kib=0","--lightjit-calls=1")
    assert not disabled["stats"]["hits"] and disabled["runs"][0]["eax"]==8
    print(f"recursion: {count} programs, three modes, frame boundaries and invalid returns passed")
