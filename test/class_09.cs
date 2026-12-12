// external functions
void printf(string s); 

class BB {
    BB() {
        printf("BB");
    }
}

class AA extends BB {
    int a;
    // 암시적으로 자동으로 기본 생성자 생성
};



int main() {
    AA aa;
    aa = new AA();
    
    return 0; 
}

/*
>>>
BB
<<<
*/