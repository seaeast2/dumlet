// external functions
void printf(string s, int a); 

int sum(int a, int b) {
    return a + b;
}

// 배열 선언
int main() {
    int[] a; 
    a = new int[3];
    
    a[1] = 99;
    a[2] = 1;
    a[0] = sum(a[1], a[2]);
    printf("%d", a[0]); // 100 출력
    return 0; 
}

/*
>>>
100
<<<
*/