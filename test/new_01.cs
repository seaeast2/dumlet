// external functions
int vmalloc(int size, int vtnum);
void printf(string s, int a, int b, int c); 

// test alloc
int main() {
    int a, b, c;
    
    // 4byte align. alloc 은 offset 을 반환
    // heap 첫머리에 저장되는 "%d %d %d" 과 fixed alloc의 오버헤드들이 앞에 있어서 이렇게 나옴
    a = vmalloc(10, 0); // 36
    b = vmalloc(10, 0); // 72
    c = vmalloc(10, 0); // 108
    
    // 참고 : 32bit 와 64bit 에서 다른 결과가 나오므로 64bit 에서 오류로 나와도 정상임
    printf("%d %d %d", a, b, c); // 0 12 출력
    return 0; 
}

/*
>>>
24 60 96
<<<
*/