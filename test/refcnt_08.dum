import refcnt;

void printf(string s, int a); 

class AA {
    int a;
    ~AA() {
        printf("%d", a);
    }
};

int main() {
    AA[] aa = new AA[5];
    
    for (int i = 0; i < 5; i++)
    {
        aa[i] = new AA();
        aa[i].a = i;
    }
    
    // 자동으로 배열 및 배열 원소 삭제
    return 0; 
}


//-v -r -I $(SolutionDir)\test\lib $(SolutionDir)\test\refcnt_08.cs -o $(SolutionDir)\test\tmp\refcnt_08.cs.ssa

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
01234
<<<
*/