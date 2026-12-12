// external functions
void printf(string s, int a); 

class AA
{
    int a;
    int b;
    AA()
    {
        a = 10;
        b = 99;
        printf("hello%d", a);
    }
    ~AA()
    {
        printf("world%d", b);
    }
}


// new 연산자
int main() {
    AA aa;
    aa = new AA();
    delete aa; // delete 및 소멸자 호출 테스트
    return 0; 
}

/*
>>>
hello10world99
<<<
*/