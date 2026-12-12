// external functions
void printf(string s, int a); 

class AA<T> {
    T a_;
};

int main() {
    // closure 에 generics 가 포함된 경우 처리
    (AA<int>)->void hello = (AA<int> aa)->void {
        printf("world%d", aa.a_);
    };
    
    AA<int> hh = new AA<int>();
    hh.a_ = 99;
    hello(hh);

    return 0; 
}

/*
>>>
world99
<<<
*/