// external functions
void printf(string s, int a); 



int main() {
    int a = 0, sum = 0;
    
    while(a < 10)
    {
        sum += a;
        a++;
    }
    
    printf("%d", sum);
    return 0; 
}

/*
>>>
45
<<<
*/