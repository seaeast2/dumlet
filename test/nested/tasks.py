"""Nested async expressions with an independently computed result and effect count.

Each worker is exercised by every caller. The low three decimal digits count
weighted effects, so skipped branches and repeated awaits are observable even
when a calculation returns the right value. All arithmetic fits signed I32.
"""

_HEADER = '''void printf(string fmt, int value);
int effects;
int mark(int value, int weight) {
    effects += weight;
    return value;
}
'''

_LIFT = '''
async Task<int> lift(int x) {
    await nextFrame();
    return mark(2*x+1, x+1);
}
'''


def _workers():
    # Return (value, effect weight) for a single call. Closed forms avoid
    # reproducing the compiler's async control flow in the oracle.
    yield 'skip-frame', '''
async Task<int> step(int x) {
    int sum = 0;
    for (int i=0; i<4; i++) {
        if (i == 2) continue;
        await nextFrame();
        sum += mark(x+i, i+1);
    }
    return sum;
}
''', lambda x: (3*x + 4, 7)

    yield 'delay-odds', '''
async Task<int> step(int x) {
    int n = x+2;
    int sum = 0;
    while (n > 0) {
        if (n%2 == 0) {
            n--;
            continue;
        }
        await delay(1);
        sum += mark(n, 1);
        n -= 2;
    }
    return sum;
}
''', lambda x: (((x+3)//2)**2, (x+3)//2)

    yield 'bool-guard', '''
async Task<bool> odd(int n) {
    await nextFrame();
    effects += n;
    return n%2 != 0;
}
async Task<int> step(int x) {
    if (await odd(x) && x > 2) {
        return mark(x*x, 1);
    }
    return mark(x+3, 2);
}
''', lambda x: (x*x, x+1) if x > 2 and x%2 else (x+3, x+2)

    yield 'float-cast', '''
async Task<float> half(int n) {
    await delay(1);
    effects += 5;
    return (float)n / 2.0f;
}
async Task<int> step(int x) {
    float part = await half(2*x + 1);
    await nextFrame();
    return (int)(part * 4.0f) + x;
}
''', lambda x: (5*x+2, 5)

    yield 'recursive-sum', '''
async Task<int> step(int x) {
    if (x == 0) {
        await nextFrame();
        return mark(2, 1);
    }
    return mark(x, 1) + await step(x-1);
}
''', lambda x: (x*(x+1)//2 + 2, x+1)

    yield 'chain', _LIFT + '''
async Task<int> step(int x) {
    return await lift(await lift(x));
}
''', lambda x: (4*x+3, 3*x+3)

    yield 'sibling-join', _LIFT + '''
async Task<int> step(int x) {
    Task<int> a = lift(x);
    Task<int> b = lift(x+3);
    int right = await b;
    int left = await a;
    return 2*left + right + await b;
}
''', lambda x: (8*x+16, 2*x+5)

    yield 'two-waiters', _LIFT + '''
async Task<int> offset(Task<int> shared, int add) {
    int n = await shared;
    return mark(n+add, add);
}
async Task<int> step(int x) {
    Task<int> shared = lift(x);
    Task<int> first = offset(shared, 2);
    Task<int> second = offset(shared, x);
    return await first + await second;
}
''', lambda x: (5*x+4, 2*x+3)

    yield 'cancel-timeout', '''
async Task timeout() {
    await delay(90000);
    effects += 500;
}
async Task<int> step(int x) {
    Task pending = timeout();
    await nextFrame();
    if (cancel(pending) && !cancel(pending)) {
        return mark(x*x+1, 5);
    }
    return 0;
}
''', lambda x: (x*x+1, 5)

    def selected(x):
        n = 2*x if x%3 == 0 else x+1
        value = 2*n+1
        return value + value%4, n+1

    yield 'branch-mask', _LIFT + '''
async Task<int> step(int x) {
    int n = x%3 == 0 ? await lift(2*x) : await lift(x+1);
    return n + (n & 3);
}
''', selected

    yield 'repeat-void', '''
async Task note(int n) {
    await delay(0);
    effects += n;
}
async Task<int> step(int x) {
    Task done = note(x);
    await done;
    await nextFrame();
    await done;
    return 7*x+3;
}
''', lambda x: (7*x+3, x)

    yield 'effect-product', _LIFT + '''
async Task<int> step(int x) {
    return mark(x, 1)*5 + (await lift(x+2))*2;
}
''', lambda x: (9*x+10, x+4)


def _callers():
    # Each Python callback calls step once per started task, not once per await.
    def skip(step):
        a, b, c, d = map(step, (1, 2, 4, 5))
        return 64*a + 16*b + 4*c + d

    yield 'for-continue', '', '''
    int total = 0;
    for (int i=1; i<=5; i++) {
        if (i == 3) continue;
        total = total*4 + await step(i);
    }
''', skip

    yield 'while-for-break', '', '''
    int total = 0;
    int row = 0;
    while (row < 3) {
        for (int col=0; col<4; col++) {
            if (col > row) break;
            total += await step(2*row+col+1);
        }
        row++;
    }
''', lambda step: sum(map(step, (1, 3, 4, 5, 6, 7)))

    def short_circuit(step):
        result = 0
        for i in range(1, 5):
            if not i%2 and step(i) > 10:
                result += step(i+1)
            elif i == 3 or step(i+2) < 20:
                result += i
        return result

    yield 'short-circuit', '', '''
    int total = 0;
    for (int i=1; i<=4; i++) {
        if (i%2 == 0 && await step(i) > 10) {
            total += await step(i+1);
        } else if (i == 3 || await step(i+2) < 20) {
            total += i;
        }
    }
''', short_circuit

    yield 'reverse-join', '', '''
    Task<int> a = step(2);
    Task<int> b = step(5);
    int right = await b;
    await nextFrame();
    int left = await a;
    int total = 2*left + right*5 + await a;
''', lambda step: 3*step(2) + 5*step(5)

    yield 'recursive-fold', '''
async Task<int> fold(int n) {
    if (n < 1) return 1;
    int v = await step(n);
    return v + 2*(await fold(n-1));
}
''', '''
    int total = await fold(4);
''', lambda step: 16 + sum(step(i) * 2**(4-i) for i in range(4, 0, -1))

    yield 'call-arguments', '''
int combine(int a, int b, int c) {
    return (a*3 + b)*4 + c;
}
''', '''
    int total = combine(await step(1), 2 + await step(3), 1 + await step(5));
''', lambda step: 12*step(1) + 4*step(3) + step(5) + 9

    def rebind(step):
        old, new = step(3), step(6)
        return old*7 + new if old < new else new*7 + old

    yield 'rebind-handle', '', '''
    Task<int> current = step(3);
    Task<int> saved = current;
    current = step(6);
    int old = await saved;
    int newer = await current;
    int total = old < newer ? old*7 + await current : newer*7 + await saved;
''', rebind

    yield 'feedback', '', '''
    int result = await step((await step(4))%4 + 2);
    int total = result + await step(result%3 + 1);
''', _feedback


def _feedback(step):
    value = step(2 + step(4)%4)
    return value + step(1 + value%3)


def _expected(worker, caller):
    effects = 0

    def step(x):
        nonlocal effects
        value, weight = worker(x)
        effects += weight
        return value

    score = caller(step)
    assert 0 < effects < 1000
    return score*1000 + effects


def cases():
    for name, worker, model in _workers():
        for context, helpers, body, caller in _callers():
            source = (_HEADER + worker + helpers + '\nasync Task main() {' + body
                      + '    printf("%d", total*1000 + effects);\n}\n')
            yield name + '-' + context, source, _expected(model, caller)
