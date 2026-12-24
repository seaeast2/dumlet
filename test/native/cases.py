"""Standalone Native C fixtures with independent answers and failure oracles."""
from pathlib import Path

TEST = Path(__file__).resolve().parents[1]
PERF = TEST / "backend/perf"

# Source or existing script, expected return, expected stdout, flags
SYNC = {
    "integer": (PERF / "integer.dum", 15354269, "", []),
    "motion": (PERF / "motion.dum", 6080752, "", []),
    "primes": (PERF / "primes.dum", 3908641, "", []),
    "fib": (PERF / "fib.dum", 46368, "", []),
    "negative": ("int main() { return -300; }", -300, "", []),
    "void": ("void main() {}", 0, "", []),
    "zero": ("int main() { return 0; }", 0, "", []),
}
INIT = """
void printf(string format, int n);
int count;
int initial() { count++; return count; }
int x = initial();
int main() { printf("%d", 3); return x; }
"""
BAD_ENTRY = {
    "prototype": "int main();",
    "params": "int main(int x) { return x; }",
    "generic": "<T> int main() { return 0; }",
    "boolean": "bool main() { return true; }",
    "real": "float main() { return 0.0f; }",
    "method": "class K { int main() { return 42; } }",
    "missing": "int helper() { return 1; }",
    "duplicate": "int main() { return 1; } int main() { return 2; }",
}

NUMERIC = {
    "overflow": ("int main(){ int x=2147483647; return x+1; }", -2147483648, "", []),
    "negate_min": ("int main(){ int x=-2147483647-1; return -x; }", -2147483648, "", []),
    "multiply": ("int main(){ int x=65537; return x*x; }", 131073, "", []),
    "shift": ("int main(){ int x=-17; return (x >> 2) + (1 << 10); }", 1019, "", []),
    "float_min": ("int main(){ return (int)(-2147483648.0f); }", -2147483648, "", []),
    "zero_float": ("int main(){ float v=0.0f; return v == -v ? 1 : 0; }", 1, "", []),
    "unordered": ("""
int test(float x) {
    int bits = 0;
    if(x == x) bits += 1;
    if(x != x) bits += 2;
    if(x < x) bits += 4;
    if(x <= x) bits += 8;
    if(x > x) bits += 16;
    if(x >= x) bits += 32;
    return bits;
}
int main(){ float z=0.0f; return test(z/z); }
""", 14, "", []),
    "infinity": ("int main(){ float a=1.0f; float z=0.0f; return a/z > a && a/(-z) < -a ? 1 : 0; }", 1, "", []),
}
# dn_error_code values from dvm/native/dumlet_program.h.
LIMIT, DEPTH, FRAME, MEMORY, NUMBER = 3, 4, 5, 6, 7
BAD_NUMERIC = {
    name: (f'void printf(string fmt, int n);\nint calc(int x) {{ return {expr}; }}\n'
           'int main(){ int n=calc(0); printf("%d", 42); return n; }', NUMBER, [])
    for name, expr in {
        "zero_div": "5/x", "zero_rem": "5%x",
        "min_div": "(-2147483647-1)/(x-1)", "min_rem": "(-2147483647-1)%(x-1)",
        "negative_shift": "1 << (x-1)", "big_shift": "1 >> (x+32)",
        "float_overflow": "(int)2147483648.0f", "nan_cast": "(int)(0.0f/0.0f)"
    }.items()
}
BAD_NUMERIC.update({
    "limit": ("int main(){ int i=0; while(true) i++; return i; }", LIMIT, [32,0,0,0]),
    "depth": ("int nested(int n){ if(n<1)return 1; return 1+nested(n-1); }\n"
              "int main(){ return nested(500); }", DEPTH, [0,8,0,0]),
    "frame": (PERF / "fib.dum", FRAME, [0,0,1,0]),
})

ARRAY = {
    "array": (PERF / "array.dum", 12822969, "", []),
    "float_bool": ("""
int main(){
    float[] a = new float[3];
    bool[] b = new bool[2];
    a[2] = 8.75f;
    b[1] = a[2] > 1.0f;
    int v = b[1] ? (int)a[2] : 0;
    delete a; delete b;
    return v;
}""", 8, "", []),
    "zero_length": ("int main(){ int[] a=new int[0]; delete a; return 11; }", 11, "", []),
    "alias": ("""
int[] make(){ return new int[]{1,2,3}; }
int bump(int[] a){ a[2]+=1; return a[2]; }
int main(){ int[] a=make(); int[] b=a; int k=bump(b); int n=k+a[2]; delete a; return n; }
""", 8, "", []),
    "stride": (TEST / "backend/acceptance/cross/array_stride_alias_ternary.dum", 0, "4 3 38", []),
}
for count in (30,31,4096):
    ARRAY[f"size{count}"] = (f"""
int main() {{
    int[] a=new int[{count}];
    a[{count-1}]={count};
    int result=a[0]+a[{count-1}];
    delete a; return result;
}}""", count, "", [])
OBJECT = {
    "method": (PERF / "real/method.dum", 0, "29345792", []),
    "closure": (PERF / "real/closure.dum", 0, "29345792", []),
}
for idx, answer in enumerate(["100", "100", "2", "12345634", "6", "19", "4", "012345678910111213141516171819",
                              "worldhello0worldhello1worldhello2worldhello3worldhello4", "99"], 1):
    name = f"arr_{idx:02}"
    group = OBJECT if idx in (4,9,10) else ARRAY
    group[name] = (TEST / (name+".dum"), 0, answer, [])
BAD_ARRAY = {
    name: ("int main(){\n" + body + "\nreturn 42; }", MEMORY, [])
    for name, body in {
        "negative_length": "int[] a=new int[-1]; delete a;",
        "overflow_length": "int[] a=new int[1073741824]; delete a;",
        "two_negatives": "int[][] a=new int[-1][-2]; delete a;",
        "empty_read": "int[] a=new int[0]; int x=a[0]; delete a;",
        "low_index": "int[] a=new int[1]; a[-1]=1; delete a;",
        "high_index": "int[] a=new int[1]; a[1]=1; delete a;",
        "overflow_index": "int[] a=new int[1]; a[1073741824]=1; delete a;",
        "cross_row": "int[][] a=new int[2][2]; a[0][2]=1; delete a;",
        "stale": "int[] a=new int[1]; int[] b=a; delete a; int[] c=new int[1]; b[0]=5; delete c;",
        "double_free": "int[] a=new int[1]; int[] b=a; delete a; delete b;",
    }.items()
}
BAD_ARRAY["exhausted"] = (PERF / "array.dum", MEMORY, [0,0,0,16])
TEXT = {"utf8": (PERF / "real/string.dum", 0, "눈"*512, [])}
FFI = 'int callback(int x);\nint main(){ return callback(41); }'
