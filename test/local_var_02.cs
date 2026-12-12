// external functions
void printf(string s, int a); 

void foo1()
{
    int a = 10;
    printf("%d", a);
}

void foo2()
{
    int a = 20;
    foo1();
    printf("%d", a);
}

void foo3()
{
    int a = 30;
    foo2();
    printf("%d", a);
}

// 변수 초기화 테스트
int main() {
    int a = 40;
    foo3();
    printf("%d", a);
    return 0; 
}

/*
>>>
10203040
<<<
*/