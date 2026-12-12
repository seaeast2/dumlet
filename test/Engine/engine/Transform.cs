import Object;
import Vector3;

class Transform {
    int id;
    
    Vector3 position_;
    Vector3 scale_;
    Vector3 rotation_;
    
    Transform parent_; // 부모 Object 가 가진 Transform 참조
    Object object_; // 상위 Object 참조
    
    Transform() {
        position_ = new Vector3();
        scale_ = new Vector3();
        rotation_ = new Vector3();
    }
};