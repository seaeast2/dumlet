// external functions
void printf(string s, int a); 


class AA
{
    int a;
    
    void foo(int b)
    {
        if (b == 0)
            return;
        
        a += b;
        printf("%d", a);
        
        foo(b - 1); // 클래스 멤버함수 재귀 테스트
    }
};


int main() {
    
    AA a = new AA();
    
    a.foo(10);
    
    return 0; 
}

/*
>>>
10192734404549525455
<<<
*/