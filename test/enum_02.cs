// external functions
void printf(string s, int a); 


enum Hello {
    H0,
    H1 = 99,
    H2
};


// enum 선언
int main() {
    int a = Hello.H2;
    printf ("%d", a);
    return 0; 
}



/*
>>>
100
<<<
*/