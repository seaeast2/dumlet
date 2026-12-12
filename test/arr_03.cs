// external functions
void printf(string s, int a); 

// 배열 선언
int main() {
    int[] a; 
    a = new int[] {1, 2, 99}; // 배열 초기화
           
    printf("%d", a[1]);
    return 0; 
}

/*
>>>
2
<<<
*/