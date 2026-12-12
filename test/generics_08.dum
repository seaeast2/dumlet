void printf(string s, int a, float b); 


// generic class instantiation 시 generic function 의 부분 instantiation 처리
class AA<S> {
    <T> void foo(T b) {
        S s = 10;
        printf("hi%d%f", s, b);
    }
};

int main() {
    AA<int> aa = new AA<int>();
    aa.foo(2.0f);
    return 0; 
}

/*
>>>
hi102.000000
<<<
*/