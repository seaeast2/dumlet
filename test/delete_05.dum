// external functions
void printf(string s); 

class BB {
    void hello() {
        printf("hello");
    }
    ~BB() {
        printf("hard");
    }
}

class AA extends BB {
    int a_;
    
    ~AA() {
        printf("die");
    }
}

// new 연산자
int main() {
    BB bb = new AA();
    bb.hello();
    
    // 상속받은 클래스의 소멸자가 제대로 불리는지 검사
    delete bb; 
    return 0; 
}

/*
>>>
helloharddie
<<<
*/