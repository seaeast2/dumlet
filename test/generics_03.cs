void printf(string s, int a, float b); 

class BB {
    int ii;
    float ff;
}

class AA<T> {
    T a;
    
    AA() {
        a = new T();
    }
};

int main() {
    AA<BB> aa = new AA<BB>();
    
    aa.a.ii = 99;
    aa.a.ff = 99.0f;
    
    printf("%d %f", aa.a.ii, aa.a.ff);
    
    
    return 0; 
}

/*
>>>
99 99.000000
<<<
*/