void printf(string s, int a); 

class BB {
    void Print() {
        printf("hello%d", 99);
    }
};

class CC extends BB {
    void Print() {
        printf("world%d", 88);
    }
}


class AA<T> {
    void foo(T a) {
        a.Print();
    }
};

int main() {
    AA<BB> aa = new AA<BB>();
    
    aa.foo(new CC()); // generic 파라미터를 상속된 타입을 상위 타입으로 넘길 때
    
    return 0; 
}

/*
>>>
world88
<<<
*/