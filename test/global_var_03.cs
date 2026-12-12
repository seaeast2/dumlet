// external functions
void printf(string s, int a); 

class AA
{
    int a;
    
    AA()
    {
        a = 99;
        printf("hello%d", a);
    }
};

AA aa = new AA(); // 암시적 전역 변수 초기화 함수 생성

int main() {
    // 암시적으로 최초 한번만 실행되는지 테스트
    return 0; 
}

/* dl.exe 옵션
@>>
-c
@<<
*/

/* dvm.exe 옵션
>>@
-t
<<@
*/

/* 결과 비교
>>>
hello99
<<<
*/