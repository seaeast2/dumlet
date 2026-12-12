import refcnt;

// external functions
void printf(string s); 


class AA {
    int a;
    ~AA() {
        printf("hello");
    }
};

int main() {
    AA aa = new AA();
    
    decref(aa); // 자동으로 블록 마지막에 decref() 삽입 되어야 함
    clearmem(); //main 함수 마지막에 자동 삽입 및 동작 테스트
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
hello
<<<
*/