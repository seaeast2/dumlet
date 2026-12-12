// external functions
void printf(string s, State a); 

// 빈 enum 처리
enum State {
};

int main() {
    State s;
    
    printf("%d", s);
    
    return 0; 
}



/*
>>>
0
<<<
*/