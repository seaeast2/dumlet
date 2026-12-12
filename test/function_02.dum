// external functions
void printf(string s, int a); 



class AA
{
    int a;
    
    AA()
    {
        a = 77;
    }
    
    AA poo()
    {
        printf("poo%d", 0);
        return new AA();
    }
};

class BB
{
    AA aa;
    
    BB()
    {
        aa = new AA();
    }
    ~BB()
    {
        delete aa;
    }
    
    AA foo()
    {
        printf("foo%d", 0);
        return aa;
    }    
};

int main() {
    BB bb = new BB();
    
    AA a = bb.foo().poo(); // trailing call 테스트
    printf("%d", a.a);
    
    return 0; 
}

/*
>>>
foo0poo077
<<<
*/