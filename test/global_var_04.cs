// external functions
void printf(string s); 


// 전역 배열 테스트
string[] g_strs = new string[] {"hi0", "hi1", "hi2", "hi3", "hi4"};


int main() {

    for (int i = 0; i < 5; i++) {
        printf(g_strs[i]);
    }
    return 0; 
}



/* 결과 비교
>>>
hi0hi1hi2hi3hi4
<<<
*/