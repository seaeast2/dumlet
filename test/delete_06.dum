// external functions
void printf(string s); 
void setref(object o);

/*
void clearmem() {
    object obj = deadmem(); // ref count 1
    setref(obj); // 강제로 ref count 0 으로 설정
    while (obj != null) {
        delete obj; 
            
        obj = deadmem();
        setref(obj); // 강제로 ref count 0 으로 설정
    }
}
*/

class AA {
    int a;
    ~AA() {
        printf("die");
    }
};

int main() {
    object bb = new int[4];
    object aa = new AA();
    
    delete bb;
    delete aa;
    return 0; 
}

/*
>>>
die
<<<
*/