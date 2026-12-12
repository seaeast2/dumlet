// external functions
void printf(string s, int a, int a); 


class AA {
    int b_;
    int c_;
    
    // 자신의 타입을 인자로 받는 멤버 함수 처리 테스트
    void foo(AA b) {
        b_ = b.b_;
    }
    
    void poo(AA c) {
        c_ = c.c_;
    }
}



int main() {
    AA a, b, c;
    a = new AA();
    b = new AA();
    c = new AA();
    
    b.b_ = 99;
    c.c_ = 88;
    
    a.foo(b);
    a.poo(c);
    
    printf("%d%d", a.b_, a.c_);
    
    return 0; 
}


/*
>>>
9988
<<<
*/