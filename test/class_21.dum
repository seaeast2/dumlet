// external functions
void printf(string s, int a); 


class AA {
    int a_;
    int b_;
    
    AA() {
        a_ = 99;
        b_ = 77;
    }
    
    void hot() {
        foo(this); // this 전달 테스트
    }
};


void foo(AA aa) {
    printf("world%d", aa.b_);
}

int main() {
    
    AA aa = new AA();
    aa.hot();
    
    return 0; 
}


/*
>>>
world77
<<<
*/