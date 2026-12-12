import refcnt;

void printf(string s, int a); 

class AA {
    int a;
}

int main() {
    AA aa = new AA();
    printf("%d", refcnt(aa)); // 1 : refcnt 증가
    
    aa.a = 99;
    
    AA bb = aa;
    printf("%d", refcnt(aa)); // 2 : bb 에 할당될 때 refcnt 증가 
    
    bb = null;
    printf("%d", refcnt(aa)); // 1 : bb 에 null 이 될 때 refcnt 감소
    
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
121
<<<
*/