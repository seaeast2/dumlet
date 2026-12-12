// external functions
void printf(string s); 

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



class AA {
    void foo() {
        printf("hello");
    }
    
    ()->void make_closure() {
        return ()->void {
            foo(); // 클로저 내부에서 멤버 함수 호출
        };
    }
};

int main() {
    AA aa = new AA();
    ()->void hello = aa.make_closure();
    
    hello();
    
    return 0; 
}

/*
>>>
hello
<<<
*/