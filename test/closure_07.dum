// external functions
void printf(string s, int a); 

class AA {
    int a_;
    
    void foo() {
        printf("foo%d", a_);
    }
}

int main() {
    AA aa = new AA();
    aa.a_ = 99;
    
    
    ()->void hello = ()->void {
        printf("hello%d", aa.a_);
        aa.a_ = 88;
    };
    
    hello();
    aa.foo();
    //printf("%d", aa.a_);

    return 0; 
}

/*
>>>
hello99foo88
<<<
*/