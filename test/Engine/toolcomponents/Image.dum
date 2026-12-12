import ToolComponent;

class Image extends ToolComponent {
    string path_;
    
    Image(int parent_id, string path) {
        path_ = path;
        id_ = dumlet_Image(parent_id, path_);
        tag_ = ToolComponentTag.IMAGE;
        
        printf("Image craeted\n");
    }
    
    string get_path() {
        return path_;
    }
    void set_path(string path) {
        path_ = path;
    }
    
    void Update() {
        
        // TODO : 이미지 그리기
        printf("Image OnUpdate()~~~~~~~~~\n");
    }
}

