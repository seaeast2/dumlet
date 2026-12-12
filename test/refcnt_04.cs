import refcnt;

// external functions
void printf(string s); 


class AA {
    int a;
    ~AA() {
        printf("die");
    }
};

int main() {
    {
        AA aa = new AA();
    }
    
    // 블록 끝에서 decref(), clearmem() 이 제대로 자동 삽입 되는지 테스트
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
die
<<<
*/