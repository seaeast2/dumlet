void printf(string s, int a); 

class AA {
    int a;
    
    <S> void poo(S s) {
        printf("world%d", a + s);
    }
};

int main() {
    AA aa = new AA();
    aa.a = 88;
    aa.poo(12); // class generic 멤버 함수 추측 테스트
    
    return 0; 
}

/*
>>>
world100
<<<
*/