// external functions
void printf(string s, int a); 

class AA {
    int a;
    
    AA()
    {
        a = 99;
    }
    
    int sum(int a, int b)
    {
        return this.a + a + b; // 멤버 변수와 local 변수의 이름 중복
    }
};


int main() {
    AA aa;
    aa = new AA();
    
    printf("sum%d", aa.sum(1, 2));
    
    return 0; 
}

/*
>>>
sum102
<<<
*/