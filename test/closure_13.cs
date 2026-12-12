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




int main() {
    (int, int)->int sum = (int a, int b)->int {
        return a + b;
    };
    
    
    printf("result%d", sum(10, 99));
    return 0; 
}

/*
>>>
result109
<<<
*/