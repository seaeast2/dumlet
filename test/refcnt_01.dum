// external functions
import refcnt;

void printf(string s, int a); 

class AA {
    int a;
}

int main() {
    AA aa = new AA(); // 1
    aa.a = 99;

    // refcnt 함수가 동작하는지 확인
    //setrefcnt(aa);
    printf("%d", refcnt(aa)); // 1
    incref(aa); // 2
    incref(aa); // 3
    printf("%d", refcnt(aa)); // 3
    decref(aa); // 2
    printf("%d", refcnt(aa)); // 2
    setref(aa); // 0
    printf("%d", refcnt(aa)); // 0
    printf("%d", aa.a); // refcnt 연산으로 필드의 값이 오염되었는지 검사
    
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
132099
<<<
*/