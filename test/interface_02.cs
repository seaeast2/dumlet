// external functions
void printf(string s); 


interface AA {
    void hi1();
    void hi2();
};

interface BB {
    void hello1();
    void hello2();
};

class CC implements AA, BB {
    void hi1() {
        printf("hi1");
    }
    void hi2() {
        printf("hi2");
    }
    void hello1() {
        printf("hello1");
    }
    void hello2() {
        printf("hello2");
    }
};

int main() {
    CC cc = new CC();
    
    AA aa = cc;
    BB bb = cc;
    
    aa.hi1();
    aa.hi2();
    bb.hello1();
    bb.hello2();
    
    
    return 0; 
}

/*
>>>
hi1hi2hello1hello2
<<<
*/