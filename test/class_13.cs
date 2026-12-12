// external functions
void printf(string s, int a); 

class AA {
    int a;
    
    AA next; // 재귀 class type 테스트
    
    AA()
    {
        a = 99;
    }
};


int main() {
    AA head;
    head = new AA();
    
    head.next = new AA();
    head.next.a = 10;
    
    printf("next%d", head.next.a);
    
    return 0; 
}


/*
>>>
next10
<<<
*/