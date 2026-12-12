// external functions
void printf(string s, int a); 

int state = 99; // 전역 변수



int main() {
    
    printf("glo%d", state);
    return 0; 
}

/*
>>>
glo99
<<<
*/