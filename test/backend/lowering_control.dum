void printf(string format, int number);

interface Left { int read(); }
interface Right { int read(); void change(int value); }

class Both implements Left, Right {
    int n;
    int read() { return n; }
    void change(int value) { n = value; }
}

int once(bool repeat) {
    do {
        return 3;
    } while (repeat);
}

int until(bool stop) {
    while (true) {
        if (stop) return 4;
    }
}

int main() {
    Both obj = new Both();
    obj.n = once(false) + until(true);
    Left a = obj;
    Right b = obj;
    printf("%d", a.read() + b.read());
    int before = obj.n;
    b.change(23);
    printf(" %d", before * 100 + obj.n);
    printf(" %d", a.read());
    return 0;
}

/*
>>>
14 723 23
<<<
*/
