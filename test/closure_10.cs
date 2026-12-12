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
    
    void poo() {
        printf("poo%d", a_);
    }
    
    ()->void foo() {
        return ()->void {
            printf("foo%d", b_);
            b_++;
            poo();
            
            ()->void hello = ()->void {
                b_ = 100;
            };
        };
    }
    /*
    
    Closure.0 foo() {
        return new Closure.0(this);
    }
    
    class Closure.0 extends ClosureBase.v {
        AA this_;
        
        Closure.0(AA this_) {
            this.this_ = this_;
        }
        
        void func() {
            printf("foo%d", this_.b_);
            this_.b_++;
        }
    }
    
    */
    
}


int main() {
    AA aa = new AA();
    ()->void hello = aa.foo();
    
    hello();
    printf("poo%d", aa.b_);
    

    return 0; 
}

/*
>>>
foo88poo99poo89
<<<
*/