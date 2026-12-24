"""Small structured loops with order-sensitive results and one direct call."""
from functools import partial
from textwrap import indent

# The loop formats also describe the order used by the Python reference.
OUTER = {
    "forward": ("for (int i=0; i<n; i++) {", "}", lambda n: range(n)),
    "countdown": ("int i=n;\nwhile (i>0) {\n    i--;", "}", lambda n: reversed(range(n))),
    "odd": ("int i=1;\ndo {", "    i+=2;\n} while (i<n);", lambda n: range(1, max(2, n), 2)),
    "skip": ("for (int i=0; i<n; i++) {\n    if (i%3==1) continue;", "}",
             lambda n: (i for i in range(n) if i % 3 != 1)),
}
INNER = {
    "up": ("for (int j=0; j<4; j++) {", range(4)),
    "down": ("int j=4;\nwhile (j>0) {\n    j--;", range(3, -1, -1)),
}

# An action is either the value to fold into the checksum, or a control transfer.
# The language's short-circuit rule must protect the remainder when j is zero.
BRANCH = {
    "guard": (
        """if (j!=0 && i%j==0) continue;
int x=3*i+j;""",
        lambda i, j: "skip" if j and i % j == 0 else 3*i+j),
    "switch": (
        """int x=i+j;
switch ((i+j)%3) {
    case 0: x+=i; break;
    case 1: continue;
    default: x+=j; break;
}""",
        lambda i, j: (2*i+j, "skip", i+2*j)[(i+j) % 3]),
    "break": (
        """if (i!=0 && (i+j)%5==0) break;
int x=i>j ? i-j : j-i;""",
        lambda i, j: "break" if i and (i+j) % 5 == 0 else abs(i-j)),
    "return": (
        """if (i==3 || i==5) {
    if (j==2) return 2*state+i;
}
int x=(i+1)*(j+1);""",
        lambda i, j: "return" if i in (3, 5) and j == 2 else (i+1)*(j+1)),
    "ladder": (
        """int x=0;
if (j>i) x=j-i;
else if (j==i) x=7;
else x=(i-j)*2;""",
        lambda i, j: j-i if j > i else 7 if i == j else 2*(i-j)),
}

# All quantities are non-negative and small. The float calculation is exact
# before truncation, so no target-specific rounding is needed in the oracle.
STEP = {
    "bits": ("((state<<1) ^ (x<<(j&1)) ^ (state>>3)) & 65535",
             lambda s, x, j: (s*2 ^ x*(1+j % 2) ^ s//8) % 65536),
    "mod": ("(state*31 + x*7 + j) % 65521",
            lambda s, x, j: (31*s+7*x+j) % 65521),
    "cast": ("(int)((float)state*0.5f + (float)(x*3+j)*1.25f)",
             lambda s, x, j: (2*s+5*(3*x+j))//4),
    "select": ("(state*3 + ((x&1)==0 ? x+j : 2*x-j+4)) & 32767",
               lambda s, x, j: (s*3+(2*x-j+4 if x % 2 else x+j)) % 32768),
}


def reference(order, columns, action, step, n):
    state = 17
    for i in order(n):
        for j in columns:
            value = action(i, j)
            if value == "return":
                return 2*state+i
            if value == "break":
                break
            if value != "skip":
                state = step(state, value, j)
        # Make a break out of the inner loop distinguishable from an outer one.
        state = (state+11*i+1) % 65536
    return state


def kernels():
    for outer, (start, end, order) in OUTER.items():
        for inner, (begin, columns) in INNER.items():
            for branch, (body, action) in BRANCH.items():
                for kind, (expression, step) in STEP.items():
                    text = f"""int calc(int n) {{
    int state=17;
{indent(start, '    ')}
{indent(begin, '        ')}
{indent(body, '            ')}
            state={expression};
        }}
        state=(state+11*i+1)&65535;
{indent(end, '    ')}
    return state;
}}
"""
                    yield (f"{outer}-{inner}-{branch}-{kind}", text,
                           partial(reference, order, columns, action, step))


def cases():
    for slug, kernel, expected in kernels():
        source = 'void printf(string fmt, int value);\n\n' + kernel + """
int main() {
    int result=calc(7);
    printf("%d", result);
    return result;
}
"""
        yield slug, source, expected(7)
