// external functions
void printf(string s, int a); 


class AA {
    
    void foo() {
        for (int i = 0; i < 10; i++)
        {
            printf("%d", i);
        }
    }
}

int main() {
    AA aa = new AA();
    aa.foo();
    
    return 0; 
}

/*
>>>
0123456789
<<<
*/