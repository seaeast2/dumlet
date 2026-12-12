// external functions
void printf(string s, int a, int b); 

class AA {
    int a_;
    
    AA() {
        a_ = 88;
    }
};


class B1 extends AA {
    B1() {
        a_ = 77;
    }
};

class B2 extends AA {
    B2() {
        a_ = 66;
    }
};

int main() {
    B1 b1 = new B1();
    B2 b2 = new B2();
    
    printf("hello%d%d", b1.a_, b2.a_); // 같은 부모를 가진 클래스의 데이터 구분
    
    return 0; 
}


/*
>>>
hello7766
<<<
*/