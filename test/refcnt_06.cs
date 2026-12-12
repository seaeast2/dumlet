import refcnt;

void printf(string s); 

class AA {
    int a;
    ~AA() {
        printf("AA");
    }
};

class BB {
    float b;
    ~BB() {
        printf("BB");
    }
};

class CC {
    AA aa;
    BB bb;
    ~CC() {
        printf("CC");
    }
};



int main() {
    CC cc = new CC();
    cc.aa = new AA();
    cc.bb = new BB();
    return 0; 
}


//-v -r -I $(SolutionDir)\test\lib $(SolutionDir)\test\refcnt_06.cs -o $(SolutionDir)\test\tmp\refcnt_06.cs.ssa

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

/*
>>>
CCAABB
<<<
*/