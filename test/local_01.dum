// external functions
void printf(string s); 

class AA {
    ~AA() {
        printf("destroyed");
    }
}


int main() {
    AA a1 = new AA();
    {
        // local 키워드 테스트
        local AA aa = new AA();
    }
    printf("hello");
    return 0; 
}

/*
>>>
destroyedhello
<<<
*/