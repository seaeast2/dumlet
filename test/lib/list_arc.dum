import refcnt;

class List<T> {
    int item_size_;
    int alloc_size_;
    T[] items_;
    
    List() {
        item_size_ = 0;
        alloc_size_ = 8;
        items_ = new T[8];
    }
    ~List() {
        // 아직 arc 가 배열의 원소를 해제 하지 못하여, 직접 해제
        for (int i = 0; i < alloc_size_; i++)
        {
            items_[i] = null;
        }
    }
    
    void Add(T item) {
        if (item_size_ + 1 > alloc_size_) {
            T[] resized_items = new T[alloc_size_ + 8];
            // 복사
            for (int i = 0; i < item_size_; i++) {
                resized_items[i] = items_[i];
            }
            items_ = resized_items;
            
            items_[item_size_] = item;
            
            item_size_++;
            alloc_size_ += 8;
        }
        else 
        {
            items_[item_size_] = item;
            item_size_++;
        }
    }
    
    int GetSize() {
        return item_size_;
    }
    
    int GetAllocSize() {
        return alloc_size_;
    }
}

