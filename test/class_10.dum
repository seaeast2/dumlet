// external functions
void printf(string s, int a); 


class AA {
    int a;
    int b;
    // 암시적으로 자동으로 기본 생성자 생성
    AA()
    {
        a = 99;
        b = 22;
    }
};


AA retclass()
{
    AA aa = new AA();
    return aa;
}

int main() {
    AA aa;
    
    aa = retclass();
    printf("%d", aa.b);
    
    return 0; 
}

/*
>>>
22
<<<
*/