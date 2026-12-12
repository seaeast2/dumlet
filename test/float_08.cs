// external functions
void printf(string s, float a); 


void test(float a, float b) {
    printf("%f", a + b);
}

int main() {
    
    test(1.0f, 1.0f); // ok
    test(-1.0f, 1.0f); // 단항 연산자 테스트
    
    return 0; 
}

/*
>>>
2.0000000.000000
<<<
*/