// external functions
void printf(string s, int a); 

int sum(int a, int b) {
    return a + b;
}

class AA {
    int b;
}

int main() {
    
    
    int a;
    
    AA bb;
    
    if (a == 9) {}
    
    for (int j = 1; j < 9;) 
        bb = 9;
    
    // 에러 복구 테스트
    printf("hello %d", a );
    
    return 0;
}


// -v $(SolutionDir)\test\error_03.cs -o $(SolutionDir)\test\tmp\error_03.cs.ssa

/*
>>>
hello 55
<<<
*/