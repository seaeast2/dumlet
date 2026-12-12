import hello;
import hello; // 중복 import 처리

// import 테스트
int main() {
    
    printf("hello%d", sum(99, 1));
    
    return 0; 
}


/* dl.exe 옵션
@>>
-I test\test_import
@<<
*/

/* 결과 비교
>>>
hello100
<<<
*/