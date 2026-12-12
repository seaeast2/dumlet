// external functions
void printf(string s, int a); 


interface AA {
    void hi1();
    void hi2();
};

interface BB {
    void hello1();
    void hello2();
};


class CC {
    int c;
    
    CC()
    {
        c = 99;
    }
    
    void world()
    {
        printf("world%d", c);
    }
}


class DD extends CC implements AA, BB {
    int d;
    
    DD()
    {
        d = 1;
    }
    
    void hi1() {
        printf("hi%d", c);
    }
    void hi2() {
        printf("hi%d", d);
    }
    void hello1() {
        printf("hello%d", c);
    }
    void hello2() {
        printf("hello%d", d);
    }
};

int main() {
    DD dd = new DD();
    
    AA aa = dd;
    BB bb = dd;
    
    aa.hi1();
    aa.hi2();
    bb.hello1();
    bb.hello2();
    dd.world();
    
    
    return 0; 
}

/*
>>>
hi99hi1hello99hello1world99
<<<
*/