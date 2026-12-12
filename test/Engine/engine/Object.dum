import ToolComponent;
import Transform;

 enum ObjectType {
    ANY,
    GUI
};


class Object {
    int id_;
    string name_;
    Transform transform_; // Transform 은 Object에 고정되어 있음
    ObjectType type_;
    
    Object parent_;
    List<Object> children_;
    List<ToolComponent> components_;
    
    Object() {
        transform_ = new Transform();
        transform_.object_ = this;
        
        children_ = new List<Object>();
        components_ = new List<ToolComponent>();
        
        // 기본은 ANY 타입으로 생성하기
        id_ = dumlet_Object_Object();
        printf("Object ANY type created\n");
    }
    
    Object(ObjectType type) {
        transform_ = new Transform();
        transform_.object_ = this;
        
        children_ = new List<Object>();
        components_ = new List<ToolComponent>();
        
        // TODO : id_ 생성하기
        if (type == ObjectType.GUI) {
            id_ = dumlet_Gui_Object();
            printf("Object GUI type created\n");
        }
        else { // GUI 가 아니면 ANY 로 생성
            id_ = dumlet_Object_Object();
            printf("Object ANY type created\n");
        }
    }
    
    ~Object() {
        printf("Object Destroyed\n");
    }
    
    void AddChild(Object child) {
        child.transform_.parent_ = transform_;
        children_.Add(child);
        // C++ 쪽에도 부모-자식 관계 형성
        dumlet_Object_AddChild(id_, child.id_);
    }
    
    void AddToolComponent(ToolComponent tc) {
        tc.transform_ = transform_; // Transform 참조 설정
        components_.Add(tc);
    }
    
    void Create() {
        printf("Object.Create()\n");
        for (int i = 0; i < components_.GetSize(); i++) {
            components_.items_[i].Create();
        }
        for (int i = 0; i < children_.GetSize(); i++) {
            children_.items_[i].Create();
        }
    }
    
    void Start() {
        printf("Object.Start()\n");
        for (int i = 0; i < children_.GetSize(); i++) {
            children_.items_[i].Start();
        }
    }
    
    void Update() {
        //printf("Object.Update()\n");
        for (int i = 0; i < components_.GetSize(); i++) {
            components_.items_[i].Update();
        }
        for (int i = 0; i < children_.GetSize(); i++) {
            children_.items_[i].Update();
        }
    }
    
    void Pause() {
        printf("Object.Pause()\n");
        for (int i = 0; i < children_.GetSize(); i++) {
            children_.items_[i].Pause();
        }
    }
    
    void Stop() {
        printf("Object.Stop()\n");
        for (int i = 0; i < children_.GetSize(); i++) {
            children_.items_[i].Stop();
        }
    }
    
    void Destroy() {
        printf("Object.Destroy()\n");
        for (int i = 0; i < children_.GetSize(); i++) {
            children_.items_[i].Destroy();
        }
    }
    
    ToolComponent FindToolComponentByTag(ToolComponentTag tag) {
        for (int i = 0; i < components_.GetSize(); i++) {
            if (components_.items_[i].tag_ == tag)
                return components_.items_[i];
        }
        
        return null;
    }
};