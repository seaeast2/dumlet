import boxing;

// external functions
void printf(string s, int a); 

void foo(int a1) {
    printf("%d", a1);
}

// 서로 다른 스코프의 변수에 대한 Boxing 테스트
int main() {
    int a = 10;
    ()->void showA;
    
    {
        foo(a);
        {
            showA = ()->void {
                printf("%d", a);
            };
            
            showA();
            a = 20;
            showA();
        }
        foo(a);
    }
    
    
    return 0; 
}

// -v -I $(SolutionDir)\test\lib $(SolutionDir)\test\closure_17.cs -o $(SolutionDir)\test\tmp\closure_17.cs.ssa

/* dl.exe 옵션
@>>
-I test\lib
@<<
*/

/*
>>>
10102020
<<<
*/