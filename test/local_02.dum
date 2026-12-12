// external functions
void printf(string s); 

class AA {
    ~AA() {
        printf("destroyed");
    }
}

void foo() {
    local AA aa = new AA();
    
    int c = 10;
    {
        local AA bb = new AA();
        printf("hi");
        return;
        int dd = 99;
    }
    printf("hello");
    int b = 88;
}


int main() {
    foo();
    return 0; 
}

/*
>>>
hidestroyeddestroyed
<<<
*/