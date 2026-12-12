void printf(string format, int value);
int length() { printf("N%d", 4); return 4; }
int trace(int n) { printf("T%d", n); return n; }

int main() {
    int[] items = new int[length()];
    int total = 0;
    for (int i=0; i<4; i++) {
        items[i] = i;
        switch (trace(items[i])) {
            case 0:
            case 1:
                continue;
            default:
                total += 10;
            case 3:
                total += 2;
                break;
        }
        total += 1;
    }
    printf("R%d", total);
    return 0;
}

/*
>>>
N4T0T1T2T3R16
<<<
*/
