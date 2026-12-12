// external functions
void printf(string s, int a); 

int vtnum(object o);

class AA {
    int a;
};

int main() {
    
    int[] hello = new int[10];
    AA world = new AA();
    
    // object 타입에서 배열, 클래스를 구분하기 위한 수단으로 vtnum() 사용 테스트
    printf("%d", vtnum(hello));
    printf("%d", vtnum(world));
    printf("%d", vtnum(null)); // null 객체일 때는 -1 반환
    
    return 0; 
}

/*
>>>
01-1
<<<
*/