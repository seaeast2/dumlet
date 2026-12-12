// external functions
void printf(string s); 


void poo() {
    printf("hello");
}

float foo() {
    return poo();
}


int main() {
    
    foo();
    
    return 0; 
}

/*
>>>
45
<<<
*/