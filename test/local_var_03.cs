// external functions
void printf(string s, int a); 

// 변수 선언전 사용 오류 테스트
int main() {
    int c = a + b;
    int a = 10;
    int b = 20;
    
    printf("%d", c);
    return 0; 
}

/*
>>>
0
<<<
*/