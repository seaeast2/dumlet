import refcnt;

void printf(string s, int a); 

class AA {
    int a;
};

void foo(AA a1) {
    // incref() 자동 삽입. a1 는 2가 되어야 함
    printf("refcnt%d", refcnt(a1)); // 2출력
    // decref() 자동 삽입. a1 는 1이 되어야 함
}

int main() {
    AA aa = new AA(); // 1
    
    foo(aa);
    return 0; 
}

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
refcnt2
<<<
*/