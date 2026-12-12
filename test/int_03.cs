// external functions
void printf(string s, int a); 

int main() {
    int a = 0;
    
    for (int i = 0; i < 10; i++)
    {
        a--;
    }
    
    printf("%d", a);
    
    return 0; 
}

/*
>>>
-10
<<<
*/