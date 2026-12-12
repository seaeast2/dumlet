void printf(string s, int a); 



class AA<T> {
    T[] a; // Generic type 의 배열을 제대로 처리하는지 검사
    
    AA() {
        a = new T[10];
    }
    
    ~AA() {
        delete a;
    }
};

int main() {
    AA<int> aa = new AA<int>();
    for (int i = 0; i < 10; i++) {
        aa.a[i] = i;
    }
    
    for (int i = 0; i < 10; i++) {
        printf("%d", aa.a[i]);
    }
    
    
    return 0; 
}

/*
>>>
0123456789
<<<
*/