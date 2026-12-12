// external functions
void printf(string s); 


float sum(float x, float y)
{
    return x + y;
}

int main() {
    float a = 100.0f, b = 100.0f, c; 
    
    c = sum(a, b);
    
    if (c > 300.0f)
    {
        printf("over 300");
    }
    else if (b < 100.0f)
    {
        printf("under 100");
    }
    else
    {
        printf("between 100 and 300");
    }
    
    return 0; 
}

/*
>>>
between 100 and 300
<<<
*/