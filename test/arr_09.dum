// external functions
void printf(string s, int a); 

class AA {
    int a;
    void foo() {
        printf("hello%d", a);
    }
    
    void poo() {
        printf("world", a);
    }
}

// 배열 선언
int main() {
    
    AA[] aa = new AA[5];
    
    for (int i = 0; i < 5; i++) {
        aa[i] = new AA();
    }
    
    for (int i = 0; i < 5; i++) {
        aa[i].a = i;
        aa[i].poo();
        aa[i].foo();
    }
    
    return 0; 
}



/*
>>>
worldhello0worldhello1worldhello2worldhello3worldhello4
<<<
*/