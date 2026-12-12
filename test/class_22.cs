

// external functions
void printf(string s, float a); 


class AA {
    float a_, b_;
    
    // 기본 생성자 없이 파라미터 있는 생성자만 있을 경우 오류나는 현상 테스트
    AA(float a, float b) { 
        a_ = a;
        b_ = b;
    }
};

int main() {
    
    AA aa = new AA();
    aa.a_ = 99.0f;
    aa.b_ = 1.0f;
    
    printf("hi%f", aa.a_ + aa.b_);
    
    return 0; 
}


/*
>>>
hi100.000000
<<<
*/