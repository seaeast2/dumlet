// external functions
void printf(string s, int b); 


class AA
{
    int a_;
    
    AA() {
        a_ = 1;
    }
    
    void Print() {
        printf("AA%d", a_);
    }
};

class BB extends AA 
{
    int b_;
    
    BB() {
        b_ = 2;
    }
    
    void Print() {
        printf("BB%d", b_);
    }
};

void foo(AA aa) {
    aa.Print();
}

int main() {
    
    BB bb = new BB();
    
    foo(bb);
    
    return 0; 
}

/*
>>>
BB2
<<<
*/