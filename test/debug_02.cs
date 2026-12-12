// external functions
void printf(string s, int a); 

class AA {
    int b;
    float b;
    
    AA(int a) {
        b = a;
    }
}


int foo(int a1, int a2, float a3, float a4) {
    int a5 = 5;
    float a6 = 6.0f;
    
    return a1 + a2 + a5;
}

// *.ssa 파일에서 .file 디렉티브 출력 확인 하기
int main() {
    
    int a7 = foo(1, 2, 3.0f, 4.0f);
    
    
    // 에러 복구 테스트
    printf("hello %d", a7);
    
    return 0;
}


// -v -d $(SolutionDir)\test\debug_02.cs -o $(SolutionDir)\test\tmp\debug_02.cs.ssa

/* dl.exe 옵션
@>>
-d
@<<
*/


/*
>>>
hello 8
<<<
*/