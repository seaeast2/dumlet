// external functions
void printf(string s, int a); 

void print_sum(int a, int b)
{
    printf("%d", a + b);
}

int main() {
    int a = 10, b = 9;
    
    print_sum(a, b);
    
    return 0; 
}

/*
>>>
19
<<<
*/