// external functions
void setref(object o);
int refcnt(object o);
void incref(object o);
void decref(object o);
object deadmem();
void reg_deadmem();

void clearmem() {
    reg_deadmem(); // 눈먼 메모리 삭제 목록에 등록
    object obj = deadmem(); // ref count 1
    setref(obj); // 강제로 ref count 0 으로 설정
    while (obj != null) {
        delete obj; 
            
        obj = deadmem();
        setref(obj); // 강제로 ref count 0 으로 설정
    }
}

/*
>>>

<<<
*/