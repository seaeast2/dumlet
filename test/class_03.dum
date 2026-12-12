// external functions
void printf(string s, int a); 


class AA {
    int a;    
    int b;
    
    AA() {
        b = 99;
        printf("constructor%d", b);
    }
    
    void hello()
    {
        printf("hello%d", b);
    }
};

// class 선언과 인스턴스 생성에 오류가 없는지 테스트
int main() {
    AA aa;
    aa = new AA();
    aa.b = 88;
    aa.hello();
    
    return 0; 
}

/*
>>>
constructor99hello88
<<<
*/