// external functions
void printf(string s);


interface BB {
    void hello();
}

interface CC {
    void world();
}

class DD {
    int a;
    
    ~DD() {
        printf("good");
    }
}


class AA extends DD implements BB, CC {
    ~AA() {
        printf("die");
    }
    
    void hello() {
        printf("hello");
    }
    
    void world() {
        printf("world");
    }
};


// new 연산자
int main() {
    CC cc = new AA();
    
    cc.world();
    
    delete cc; // 다중 interface 상속일 때 소멸자 호출 테스트
    return 0; 
}

/*
>>>
worldgooddie
<<<
*/