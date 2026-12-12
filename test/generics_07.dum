void printf(string s, int a); 

interface AA<T> {
    void hello1(T a);
    void hello2(T a);
};

class BB implements AA<int> {
    void hello1(int a) {
        printf("hello%d", a);
    }
    void hello2(int a) {
        printf("world%d", a);
    }
}

int main() {
    AA<int> aa = new BB();
    aa.hello1(10);
    aa.hello2(99);
    
    return 0; 
}

/*
>>>
hello10world99
<<<
*/