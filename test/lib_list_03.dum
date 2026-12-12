import refcnt;
import list_arc;

// external functions
void printf(string s, int a); 

class AA {
    int a;
    ~AA() {
        printf("%d", a);
    }
};

int main() {
    List<AA> list = new List<AA>();
    
    AA aa = new AA();
    aa.a = 99;
    
    list.Add(aa);
    return 0; 
}

// -v -r -I $(SolutionDir)\test\lib $(SolutionDir)\test\lib_list_03.cs -o $(SolutionDir)\test\tmp\lib_list_03.cs.ssa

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

/* 결과 비교
>>>
99
<<<
*/