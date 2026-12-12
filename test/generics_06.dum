void printf(string s, int a); 

class AA<T> {
    T aa;
};

class BB extends AA<int> {
    
    void hello() {
        printf("hello%d", aa);
    }
}

int main() {
    BB bb = new BB();
    bb.aa = 10;
    bb.hello();
    
    
    return 0; 
}

/*
>>>
hello10
<<<
*/