void printf(string s, int a); 


class BB {
    void foo() {
        printf("hello%d", 99);
    }
    void poo() {
        printf("world%d", 88);
    }
}


class AA<T> {
    T[] a_;
    AA() {
        a_ = new T[5];
        for (int i = 0; i < 5; i++) {
            a_[i] = new T();
        }
    }
};

int main() {
    AA<BB> aa = new AA<BB>();
    
    aa.a_[3].poo();
    
    return 0; 
}

/*
>>>
world88
<<<
*/