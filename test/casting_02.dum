// external functions
void printf(string s, int b); 


class AA
{
    int a;
};

class BB extends AA 
{
    int b;
};

class CC
{
    int c;
}

int main() {
    
    AA aa = new AA();
    aa.a = 99;
    
    BB bb = (BB)aa; // print type cast warning here
    
    printf("%d", bb.a);
    
    return 0; 
}

/*
>>>
99
<<<
*/