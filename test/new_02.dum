// external functions
int vmalloc(int size, int vtnum);
void vmfree(int offset);
void printf(string s, int a); 

// new 연산자
int main() {
    int a;
    a = vmalloc(10, 0);
    vmfree(a);
    
    // 참고 : 32bit 와 64bit 에서 다른 결과가 나오므로 64bit 에서 오류로 나와도 정상임
    printf("%d", a); // 12 출력
    return 0; 
}

/*
>>>
16
<<<
*/