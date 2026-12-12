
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
        for (int i = 0; i < item_size_; i++)
        {
            delete items_[i];
        }
        delete items_;
    }
    
    void Add(T item) {
        if (item_size_ + 1 > alloc_size_) {
            T[] resized_items = new T[alloc_size_ + 8];
            // 복사
            for (int i = 0; i < item_size_; i++) {
                resized_items[i] = items_[i];
            }
            delete items_;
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

