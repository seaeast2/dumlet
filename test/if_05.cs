// external functions
void printf(string s, int a); 

int state = 2; // 전역 변수

int main() {
    
    if(state == 0)
    {
        // init
        printf("init %d", state);
        state = 1;
    }
    else if (state == 1)
    {
        // do something
        printf("dosomething %d", state);
        state = 2;
    }
    else if (state == 2)
    {
        // update something
        printf("update %d", state);
    }
    
    
    return 0; 
}

/*
>>>
update 2
<<<
*/