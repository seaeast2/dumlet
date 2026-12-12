import refcnt;

// external functions
void printf(string s); 

class CC<T> {
    T[] items;
    
    void hello(T item) {
        items[0] = item; // 여기서 오류가 남
    }
}

class AA {
    ~AA() {
        printf("AA");
    }
};

class BB {
    ~BB() {
        printf("BB");
    }
};

int main() {
    CC<AA> listaa;
    CC<BB> listbb;
    
    printf("hello"); // 오류없이 hello 가 출력 되면 통과
    return 0; 
}

// -v -r -I $(SolutionDir)\test\lib $(SolutionDir)\test\lib_list_03.cs -o $(SolutionDir)\test\tmp\lib_list_03.cs.ssa

/* dl.exe 옵션
@>>
-r -I test\lib
@<<
*/

/* dvm.exe 옵션
>>@
-r
<<@
*/

/* 결과 비교
>>>
hello
<<<
*/