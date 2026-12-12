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

// Primitive type boxing test
int main() {
    int a = 99;
    /* 아래처럼 변환 되어야 함    
    Int a;
    a = new Int(99);
    */
    
    ()->void hello = ()->void {
        printf("hello%d", a);
        a++;
    };
    /* 아래처럼 변환 되어야 함
    ClosureBase.v hello = new Closure.0(a);
    
    class Closure.0 {
        void func() {
            printf("hello%d", a.v_);
            a.v_++;
        }
    }
    
    포획전
    a : VariableNode
    
    포획후
    a.v_ : MemberRefNode : .v_
                ㄴ VariableNode : a
    
    */
    
    hello();
    printf("world%d", a);

    return 0; 
}

/*
>>>
hello99world100
<<<
*/