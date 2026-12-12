void printf(string s, int a, float b); 

void print(int a) {
    printf("hello0%d%f", a, 0.0f);
}

void print(float b) {
    printf("world%d%f", 0, b);
}

<T> void foo(T t, int a) {
    print(t);
}

int main() {
    
    foo(99, 10);
    foo(2.0, 10);
    
    return 0; 
}

/*

class AA {
    <T> void foo(T t) {
        
    }
}
*/

/*
>>>
hello0990.000000world02.000000
<<<
*/