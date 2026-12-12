// external functions
void printf(string s, int a); 



int main() {
    
    for (int i = 0; i < 10; i++) {
        printf("%d", i);
        {
            break;
        }
    }
    
    return 0; 
}

/*
>>>
0
<<<
*/