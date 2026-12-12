void printf(string s, int a, float b); 


// generic class 의 type parameter 와 generic function 의 type parameter 가 겹칠때 우선순위 체크
class AA<T> {
    T a;

    <T> void foo(T b) {
        printf("hi%d%f", a, b);
    }
};

int main() {
    AA<int> aa = new AA<int>();
    aa.a = 10;
    aa.foo(2.0f);
    return 0; 
}

/*
>>>
hi102.000000
<<<
*/