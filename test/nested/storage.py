"""Fixed local arrays and self-recursion for the nested syntax suite."""
from itertools import product
from textwrap import indent


def _program(body, argument):
    return f'''void printf(string fmt,int value);

int calc(int n) {{
{indent(body, "    ")}
}}

int main() {{
    int answer = calc({argument});
    printf("%d", answer);
    return answer;
}}
'''


# Visit a 4 x 4 grid stored in a flat array. Every update can affect later
# indices or operands, and the final weighted sum reads every element.
_TRAVERSALS = {
    "rows": """for (int i = 0; i < n; i++) {
    for (int j = 0; j < n; j++) {
        STEP
    }
}""",
    "reverse": """int i = n;
while (i > 0) {
    i--;
    int j = n;
    do {
        j--;
        STEP
    } while (j > 0);
}""",
    "skip": """for (int j = 0; j < n; j++) {
    for (int i = 0; i < n; i++) {
        if ((i + j) % 3 == 1) continue;
        STEP
    }
}""",
    "triangle": """int i = 0;
do {
    for (int j = 0; j < n; j++) {
        if (j > i) break;
        STEP
    }
    i++;
} while (i < n);""",
}

_INDICES = {
    "neighbor": """int pos = i * n + j;
int other = (pos + 1) & 15;""",
    "reflected": """int pos = j * n + i;
int other = 15 - pos;""",
    "indirect": """int pos = a[i * n + j] & 15;
int other = (pos + i + j + n) & 15;""",
}

_UPDATES = {
    "branch": """if ((a[pos] & 1) == 0) {
    if (i < j) a[pos] = a[other] + i;
    else a[pos] = a[pos] ^ (j + n);
} else {
    a[pos] = (a[pos] + a[other]) & 1023;
}""",
    "switch": """switch ((a[pos] + j) % 3) {
    case 0: a[pos] = (a[other] << 1) & 1023; break;
    case 1: a[pos] = a[pos] + i + 1; break;
    default: a[pos] = a[other] ^ a[pos]; break;
}""",
    "cast": """float scaled = (float)a[pos] * 0.75f;
if (scaled > (float)a[other] || (i + j) % 2 == 0) {
    a[pos] = (int)(scaled + (float)j);
} else {
    a[pos] = (int)((float)a[other] * 1.25f);
}""",
    "swap": """int saved = a[pos];
a[pos] = a[other];
a[other] = (saved + (i < j ? j : n)) & 1023;""",
}


def _array_answer(traversal, indices, update):
    cells = [4 + 3 * k for k in range(16)]
    grid = list(product(range(4), repeat=2))
    if traversal == "reverse":
        grid.reverse()
    elif traversal == "skip":
        grid = [(i, j) for j, i in grid if (i + j) % 3 != 1]
    elif traversal == "triangle":
        grid = [(i, j) for i, j in grid if j <= i]
    for i, j in grid:
        if indices == "neighbor":
            p = 4 * i + j
            q = (p + 1) % 16
        elif indices == "reflected":
            p = 4 * j + i
            q = 15 - p
        else:
            p = cells[4 * i + j] % 16
            q = (p + i + j + 4) % 16
        x, y = cells[p], cells[q]
        if update == "branch":
            if x % 2:
                cells[p] = (x + y) % 1024
            else:
                cells[p] = y + i if i < j else x ^ (j + 4)
        elif update == "switch":
            cells[p] = ((2 * y) % 1024, x + i + 1, y ^ x)[(x + j) % 3]
        elif update == "cast":
            # These small quarter multiples are exact in binary32.
            cells[p] = (3 * x // 4 + j if 3 * x > 4 * y or (i + j) % 2 == 0
                        else 5 * y // 4)
        else:
            cells[p] = y
            cells[q] = (x + (j if i < j else 4)) % 1024
    return sum(k * value for k, value in enumerate(cells, 1))


# Local state is computed before the recursive calls and consumed afterwards.
_CALLS = {
    "chain": "int child = calc(n - 1);",
    "fork": "int child = calc(n - 1) + 2 * calc(n - 2);",
    "parity": """int child = 0;
if ((n & 1) == 0) child = calc(n / 2);
else child = calc(n - 1) + n;""",
    "loop": """int child = 0;
for (int step = 1; step <= 2; step++) {
    child += step * calc(n - step) + step;
}""",
}

_WEIGHTS = {
    "triangle": """for (int i = 1; i <= n; i++) {
    for (int j = 0; j < i; j++) {
        weight += (i + j) % 5;
    }
}""",
    "bits": """int bits = n;
while (bits > 0) {
    if ((bits & 1) != 0) weight += bits;
    else weight += 2;
    bits = bits >> 1;
}""",
    "switch": """int left = n;
do {
    switch (left % 3) {
        case 0: weight += left; break;
        case 1: weight += 3; break;
        default: weight += left * 2; break;
    }
    left--;
} while (left > 0);""",
}

_RESULTS = {
    "mod": "return (child + weight) % 4093;",
    "guard": """if ((child & 1) == 0 && weight % 3 != 1) {
    return (child ^ weight) & 4095;
}
return (child + 2 * weight) & 4095;""",
    "cast": "return (int)((float)child * 0.5f + (float)weight * 1.25f) & 4095;",
    "mix": """for (int k = 0; k < 3; k++) {
    if (((weight >> k) & 1) != 0) child = (child << 1) ^ weight;
    else child += k + n;
}
return child & 4095;""",
}


def _recursive_answer(calls, weights, result):
    # Evaluate bottom-up so the oracle has no recursion or live call frames.
    values = [1, 2]
    for n in range(2, 11):
        if weights == "triangle":
            w = sum((i + j) % 5 for i in range(1, n + 1) for j in range(i))
        elif weights == "bits":
            w = sum(x if x % 2 else 2 for x in (n >> i for i in range(n.bit_length())))
        else:
            w = sum((i, 3, 2 * i)[i % 3] for i in range(1, n + 1))
        w += n
        if calls == "chain":
            v = values[-1]
        elif calls == "fork":
            v = values[-1] + 2 * values[-2]
        elif calls == "parity":
            v = values[-1] + n if n % 2 else values[n // 2]
        else:
            v = values[-1] + 2 * values[-2] + 3
        if result == "mod":
            v = (v + w) % 4093
        elif result == "guard":
            v = (v ^ w) if v % 2 == 0 and w % 3 != 1 else v + 2 * w
        elif result == "cast":
            v = (2 * v + 5 * w) // 4
        else:
            for k in range(3):
                v = (2 * v) ^ w if w & (1 << k) else v + k + n
        values.append(v % 4096)
    return values[-1]


def cases():
    """Yield 48 array and 48 recursive programs, each with a different shape."""
    for traversal, indices, update in product(_TRAVERSALS, _INDICES, _UPDATES):
        step = _INDICES[indices] + "\n" + _UPDATES[update]
        loop = _TRAVERSALS[traversal].replace("        STEP", indent(step, "        "))
        body = f"""int[] a = new int[16];
for (int k = 0; k < 16; k++) a[k] = n + 3 * k;
{loop}
int total = 0;
for (int t = 0; t < 16; t++) total += (t + 1) * a[t];
delete a;
return total;"""
        slug = f"array-{traversal}-{indices}-{update}"
        yield slug, _program(body, 4), _array_answer(traversal, indices, update)

    for calls, weights, result in product(_CALLS, _WEIGHTS, _RESULTS):
        body = f"""if (n < 2) return n + 1;
int weight = n;
{_WEIGHTS[weights]}
{_CALLS[calls]}
{_RESULTS[result]}"""
        slug = f"recursive-{calls}-{weights}-{result}"
        yield slug, _program(body, 10), _recursive_answer(calls, weights, result)
