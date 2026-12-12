// external functions
void printf(string s, int a); 

class AA {
    int a_;
    
    ~AA() {
        printf("%d", a_);
    }
}

int main() {
    for (int i = 0; i < 10 ; i++)
    {
        local AA aa = new AA();
        aa.a_ = i;
        if (i == 5)
            break;
    }
    return 0; 
}

/*
>>>
012345
<<<
*/