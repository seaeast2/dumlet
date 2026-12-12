// external functions
void printf(string s, Hello a); 


enum Hello {
    H0,
    H1 = 99,
    H2
};


// enum 선언
int main() {
    Hello a = Hello.H1;
    printf ("%d", a);
    return 0; 
}



/*
>>>
99
<<<
*/