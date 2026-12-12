import ToolComponent;

class Text extends ToolComponent {
    string font_path_;
    int font_size_;
    string str_;
    
    Text() {
        tag_ = ToolComponentTag.TEXT;
        printf("Text craeted\n");
        // TODO : 텍스트 생성하기
    }
    
    // setter, getter
    void set_font_path(string font_path) {
        font_path_ = font_path;
    }
    string get_font_path() {
        return font_path_;
    }
    
    void set_font_size(int font_size) {
        font_size_ = font_size;
    }
    int get_font_size() {
        return font_size_;
    }
    
    void set_str(string str) {
        str_ = str;
    }
    string get_str() {
        return str_;
    }
    
    void Update() {
        
        // TODO : 텍스트 그리기
        printf("Text OnUpdate()~~~~~~~~~\n");
    }
}

