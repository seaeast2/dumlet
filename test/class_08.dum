// external functions
void printf(string s); 

class BB {
    int b;
    
    BB()
    {
        
    }
    
    void hello1()
    {
        printf("BB::hello1");
    }
    
    int sum(int a, int b)
    {
        return a + b;
    }
};

class AA extends BB {
    int a;
    
    AA()
    {
        
    }
    
    void hello1()
    {
        printf("AA::hello1");
    }
    
    int sum(int a)
    {
        return a + 10;
    }
};


int main() {
    AA aa;
    aa = new AA();
    aa.hello1(); // 함수 override 테스트
    
    return 0; 
}

/*
>>>
AA::hello1
<<<
*/