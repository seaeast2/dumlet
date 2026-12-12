import List;

// external functions
void printf(string s, int a); 


class BB {
    int b_;
    
    BB() {
        b_ = 1;
    }
    
    void Update() {
        printf("BB%d", b_);
    }
}

class AA extends BB {
    int a_;
    int c_;
    
    AA(int a) {
        a_ = a;
    }
    
    void Update() {
        printf("AA%d", a_);
    }
}

int main() {
    List<BB> aa = new List<BB>();
    
    for (int i = 0; i < 10; i++)
    {
        aa.Add(new AA(i));
    }
    
    for (int i = 0; i < 10; i++)
    {
        aa.items_[i].Update();
    }
    
    
    return 0; 
}

// -v -I $(SolutionDir)\test\lib $(SolutionDir)\test\lib_list_02.cs -o $(SolutionDir)\test\tmp\lib_list_02.cs.ssa

/* dl.exe 옵션
@>>
-I test\lib
@<<
*/


/* 결과 비교
>>>
AA0AA1AA2AA3AA4AA5AA6AA7AA8AA9
<<<
*/