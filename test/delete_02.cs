// external functions
void printf(string s, int a);

class BB
{
    int c;
    int d;
    BB()
    {
        c = 88;
        printf("DD%d", c);
    }
    ~BB()
    {
        printf("CC%d", d);
    }
};

class AA
{
    int a;
    BB b;
    AA()
    {
        a = 10;
        b = new BB();
        b.d = 99;
        printf("AA%d", b.d);
    }
    ~AA()
    {
        printf("BB%d", a);
    }
};


// new 연산자
int main() {
    AA aa;
    aa = new AA();
    delete aa.b;
    delete aa;
    return 0; 
}

/*
>>>
DD88AA99CC99BB10
<<<
*/