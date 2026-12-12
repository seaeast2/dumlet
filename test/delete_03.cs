// external functions
void printf(string s);


interface BB {
    void hello();
}


class AA implements BB
{
    ~AA() {
        printf("world");
    }
    
    void hello() {
        printf("hello");
    }
};


// new 연산자
int main() {
    BB bb = new AA();
    
    bb.hello();
    delete bb; // interface 를 삭제할 때 소멸자 호출 테스트
    return 0; 
}

/*
>>>
helloworld
<<<
*/