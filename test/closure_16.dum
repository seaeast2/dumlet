import boxing;

// external functions
void printf(string s); 

// string 타입에 대한 변수 포획 테스트
int main() {
    string a = "hello";
    
    ()->void showA = ()->void {
        printf(a);
    };
    
    showA();
    a = "world";
    showA();
    
    
    return 0; 
}

// -v -I $(SolutionDir)\test\lib $(SolutionDir)\test\closure_16.cs -o $(SolutionDir)\test\tmp\closure_16.cs.ssa

/* dl.exe 옵션
@>>
-I test\lib
@<<
*/

/*
>>>
helloworld
<<<
*/