import hello;

// external functions
void printf(string s, int a); 

int mul(int a, int b) {
    return a * b;
}

class AA {
    int b;
    
    AA(int a) {
        b = a;
    }
}


// *.ssa 파일에서 .file 디렉티브 출력 확인 하기
int main() {
    int a1 = 1, a2 = 2, a3 = 3, a4 = 4, a5 = 5, a6 = 6, a7 = 7, a8 = 8, a9 = 9;
    int a = mul(2, 50);
    
    
    if (a < 10)
    {
        int a10;
        
        a10 = 99;
    }
    
    a = a1 + a2 + a3 + a4 + a5;
    
    // 에러 복구 테스트
    printf("hello %d", a);
    
    return 0;
}


// -v -d -I $(SolutionDir)\test\test_import $(SolutionDir)\test\debug_01.cs -o $(SolutionDir)\test\tmp\debug_01.cs.ssa

/* dl.exe 옵션
@>>
-d -I test\test_import
@<<
*/

/*
>>>
hello 15
<<<
*/