import refcnt;
void printf(string format, int value);

class Cell {
    int value;
    ~Cell() { printf("D%d", value); }
}

int inspect(bool leave) {
    Cell first = new Cell();
    first.value = 7;
    Cell second = first;
    first = first;
    printf("R%d", refcnt(second));
    if (leave) return second.value;
    second.value = 12;
    return first.value;
}

int main() {
    printf("V%d", inspect(true));
    printf("V%d", inspect(false));
    return 0;
}

/* @>>
-r -I test\lib
@<<
>>@
-r
<<@
>>>
R2V7R2V12D7D12
<<< */
