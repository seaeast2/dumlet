// external functions
void printf(string s, int a); 

class Int {
    int v_;
    Int(int v) {
        v_ = v;
    }
};

class Float {
    float v_;
    Float(float v) {
        v_ = v;
    }
};

class Bool {
    bool v_;
    Bool(bool v) {
        v_ = v;
    }
};


// 클래스 멤버 변수 캡쳐 테스트
class AA {
    int a_;
    int b_;
    
    AA() {
        a_ = 99;
        b_ = 88;
    }
    
    // 클래스 멤버변수의 이중 클로저의 변수 포획
    ()->()->void make_closure() {
        printf("hi%d", a_);
         return ()->()->void {
            printf("world%d", b_);
            return ()->void {
                printf("hello%d", b_);
                b_++;
            };
        };
    };
}

int main() {
    AA aa = new AA();
    
    ()->()->void world = aa.make_closure();
    ()->void hello = world();
    hello();
    printf("result%d", aa.b_);
    return 0; 
}

/*
>>>
hi99world88hello88result89
<<<
*/