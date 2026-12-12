// external functions
void printf(string s); 



/*

()->void make_func() {
    ()->void a1 = ()->void {
        printf("myworld");
    };
    
    a1 = ()->void {
        printf("home");
    };
    return a1;
}

class ClosureBase {
    void func() {
        
    }
}

class Closure.1 extends ClosureBase {
    void func() {
        dosomething();
    }
}

*/

int main() {
    ()->void hello = ()->void {
        printf("world");
    };
    /*
    // 위 코드는 아래처럼 변환됨
    ()->void hello;
    hello = new Closure.1();
    */
    
    hello(); // hello.func(); 으로 변환됨
    
    //hello = make_func();
    //hello();

    return 0; 
}

/*
>>>
world
<<<
*/