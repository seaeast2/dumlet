// external functions
void printf(string s); 

class BB {
    int b;
    
    BB()
    {
        printf("BB");
    }
};

class AA extends BB {
    int a;
    
    AA()
    {
        printf("AA");
    }
};


int main() {
    AA aa;
    aa = new AA();
    
    return 0; 
}

/*
>>>
BBAA
<<<
*/