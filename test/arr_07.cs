// external functions
void printf(string s, int a); 

// 배열 선언
int main() {
    int b = 5, c = 3;
    int[] a = new int[b + c]; // 배열크기에 변수 사용 테스트
    
    a[7] = 4;
           
    printf("%d", a[7]);
    
    return 0; 
}

/*
>>>
4
<<<
*/