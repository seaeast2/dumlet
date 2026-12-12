// external functions
void printf(string s, float a); 

float sum (float a, float b)
{
    return a + b;
}

int main() {
    float a = 2.0f, b = 3.0f, c; 
    
    c = sum(a, b); // 부동소수점 연산
    
    printf("%f", c);
    return 0; 
}

/*
>>>
5.000000
<<<
*/