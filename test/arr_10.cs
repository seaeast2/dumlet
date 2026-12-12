// external functions
void printf(string s, int a); 

class AA {
    int a;
};

// 배열 선언
int main() {
    AA[] aa = new AA[10];
    
    aa[3] = new AA();
    aa[3].a = 99;
    printf("%d", aa[3].a);
    delete aa[3]; // 배열 원소 삭제 테스트
    
    return 0; 
}



/*
>>>
99
<<<
*/