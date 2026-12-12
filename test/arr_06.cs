// external functions
void printf(string s, int a); 

// 배열 선언
int main() {
    int[][][] a; 
    a = new int[][][] 
    {
        {
            {1, 2, 3, 4}, 
            {5, 6, 7, 8}, 
            {9, 10, 11, 12}
        }, 
        {
            {13, 14, 15, 16}, 
            {17, 18, 19, 20}, 
            {21, 22, 23, 24}
        }
    }; //int[2][3][4]
           
    printf("%d", a[1][1][2]);
    delete a;
    return 0; 
}

/*
>>>
19
<<<
*/