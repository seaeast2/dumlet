// external functions
void printf(string s, int a); 

class BB {
    int b_;
}

// 클래스 멤버 변수 캡쳐 테스트
class AA {
    BB bb_;
    BB bb2_;
    
    AA() {
        bb_ = new BB();
        bb_.b_ = 99;
        bb2_ = new BB();
        bb2_.b_ = 88;
    }
    
    ()->void foo() {
        return ()->void {
            printf("foo%d", bb2_.b_);
        };
    }
}



int main() {
    AA aa = new AA();
    ()->void hello = aa.foo();
    
    hello();

    return 0; 
}

/*
>>>
foo88
<<<
*/