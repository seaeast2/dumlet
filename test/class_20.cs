// external functions
void printf(string s, int a); 


class AA {
    int a1_;
    int a2_;
    
    AA() {
        a1_ = 11;
        a2_ = 33;
    }
};

class BB {
    int b1_;
    AA b2_;
    BB() {
        b1_ = 77;
        b2_ = new AA();
    }
};

class CC {
    int c1_;
    BB c2_;
    
    CC() {
        c1_ = 99;
        c2_ = new BB();
    }
}



int main() {
    CC cc = new CC();
    
    printf("hello%d", cc.c2_.b2_.a2_);
    
    return 0; 
}


/*
>>>
hello33
<<<
*/