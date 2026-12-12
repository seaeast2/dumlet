import refcnt;

void printf(string s); 

class AA {
    int a;
    ~AA() {
        printf("AA");
    }
};

int main() {
    new AA(); // 눈먼 객체 삭제
    return 0; 
}


//-v -r -I $(SolutionDir)\test\lib $(SolutionDir)\test\refcnt_06.cs -o $(SolutionDir)\test\tmp\refcnt_06.cs.ssa

/* dl.exe 옵션
@>>
-r -I test\lib
@<<
*/

/* dvm.exe 옵션
>>@
-r
<<@
*/

/*
>>>
AA
<<<
*/