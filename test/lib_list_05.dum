import refcnt;
import list_arc;

// external functions
void printf(string s, int a); 

class AA {
    int id;
};
List<AA> list = new List<AA>();

int main() {
    
    
    AA a1 = new AA();
    list.Add(a1);
    
    AA a2 = new AA();
    list.Add(a2);
    
    for (int i = 0; i < list.GetSize(); i++)
    {
        printf("%d", i);
    }
    
    for (int i = 0; i < list.GetSize(); i++)
    {
        printf("%d", i);
    }
    
    for (int i = 0; i < list.GetSize(); i++)
    {
        printf("%d", i);
    }
    

    return 0; 
}

// -v -r -I $(SolutionDir)\test\lib $(SolutionDir)\test\lib_list_05.cs -o $(SolutionDir)\test\tmp\lib_list_05.cs.ssa

/* dl.exe 옵션
@>>
-c -r -I test\lib
@<<
*/

/* dvm.exe 옵션
>>@
-r -t
<<@
*/

/* 결과 비교
>>>
010123
<<<
*/