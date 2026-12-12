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
    
    // 이중 클로저의 변수 포획
    ()->()->void make_closure = ()->()->void {
        printf("world%d", a);
        return ()->void {
            printf("hello%d", a);
            a++;
        };
    };
    
    ()->void hello = make_closure();
    hello();
    hello = make_closure();
    hello();

    return 0; 
}

/*
>>>
world99hello99world100hello100
<<<
*/