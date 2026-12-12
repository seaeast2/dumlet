// external functions
void printf(string s, int a, float b); 


class Hello {
    int world_;
}


class AA {
    int a_;
    int c_;
    
    AA() {
        a_ = 88;
    }
};


class B1 extends AA {
    int b1_;
    Hello hello; // 중간에 class instance 멤버 변수 존재
    float x_, y_;
    
    void foo() {
        /*
        중간에 class 멤버 변수가 있을 경우 this 의 offset 을 잘못 계산하는 문제 테스트
        */
        x_ = 99.0f;
        c_ = 77;
    }
};



int main() {
    B1 b1 = new B1();
    b1.foo();
    
    printf("hello%d%f", b1.c_, b1.x_); // 같은 부모를 가진 클래스의 데이터 구분
    
    return 0; 
}


/*
>>>
hello7799.000000
<<<
*/