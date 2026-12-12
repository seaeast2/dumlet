// external functions
void printf(string s); 

bool foo()
{
    printf("foo");
    return true;
}

bool poo()
{
    printf("poo");
    return true;
}

int main() {
    
    if (false && foo())
        printf("hello1");
    
    if (true || poo())
        printf("hello2");
    
    printf("world");
    
    return 0; 
}

/*
>>>
hello2world
<<<
*/