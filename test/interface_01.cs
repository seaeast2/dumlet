// external functions
void printf(string s, int a); 


interface AA {
    void hello1(int a);
    void hello2(int b);
};

class BB implements AA {
    void hello1(int a) {
        printf("hello1%d", a);
    }
    
    void hello2(int b) {
        printf("hello2%d", b);
    }
};

int main() {
    BB bb = new BB();
    //bb.hello(10);
    //AA aa = (AA)bb;
    AA aa = bb;
    aa.hello1(10);
    aa.hello2(20);
    
    return 0; 
}

/*
>>>
hello110hello220
<<<
*/