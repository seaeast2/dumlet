import List;

// external functions
void printf(string s, int a); 


int main() {
    List<int> aa = new List<int>();
    
    for (int i = 0; i < 20; i++)
    {
        aa.Add(i);
    }
    
    for (int i = 0; i < 20; i++)
    {
        printf("%d_", aa.items_[i]);
    }
    
    return 0; 
}

// -v -I $(SolutionDir)\test\lib $(SolutionDir)\test\lib_list_01.cs -o $(SolutionDir)\test\tmp\lib_list_01.cs.ssa

/* dl.exe 옵션
@>>
-I test\lib
@<<
*/


/* 결과 비교
>>>
0_1_2_3_4_5_6_7_8_9_10_11_12_13_14_15_16_17_18_19_
<<<
*/