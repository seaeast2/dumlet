import ObjectAction;

// 사용자 스크립트 예제
class MyScript extends ObjectAction {
 
    void Update() {
        transform_.position_.x += 1.0f;
        if (transform_.position_.x > 100.0f)
            transform_.position_.x = 0;
        
        Image im = (Image)GetComponent(ToolComponentTag.IMAGE);
        if (im != null)
            printf("My Image ++++++");
    }
    
};