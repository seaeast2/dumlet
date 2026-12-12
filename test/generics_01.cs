void printf(string s, int a, float b); 

class AA<T> {
    T a_;
};

class BB {
    int b_;
};

int main() {
    AA<int> aai = new AA<int>();
    aai.a_ = 99;
    
    AA<float> aaf = new AA<float>();
    aaf.a_ = 99.0f;
    
    printf("%d %f", aai.a_, aaf.a_);
    
    return 0; 
}

/*
>>>
99 99.000000
<<<
*/