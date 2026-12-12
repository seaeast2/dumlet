// external functions
void printf(string s, int a); 

class AA {
    int a;
};


class BB {
    int b;
    BB(AA aa) {
        b = aa.a;
        printf("%d", b);
    }
};

int main() {
    AA aa = new AA();
    aa.a = 99;
    
    BB bb = new BB(aa);
    
    return 0; 
}


/*
>>>
99
<<<
*/