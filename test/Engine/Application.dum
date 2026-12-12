import Object;
import InitScenes;

enum AppState {
    CREATE,
    START,
    UPDATE,
    PAUSE,
    STOP,
    DESTROY
};



class Application {
    AppState state_;
    Object cur_scene_;
    
    Application() {
        state_ = AppState.CREATE;
    }
    
    void Run() {
        switch(state_) {
            case AppState.UPDATE: // 매 프레임 실행
            if (cur_scene_ != null)
                cur_scene_.Update();
            break;
            
            case AppState.CREATE: // 생성시
            printf("create\n");
            cur_scene_ = LoadScene(0); // 저작툴에서 생성된 초기화 코드 실행
            if (cur_scene_ != null) {
                cur_scene_.Create();
                state_ = AppState.START;
            }
            else
                state_ = AppState.DESTROY;
            break;
            
            case AppState.START: // 초기화 
            printf("start\n");
            if (cur_scene_ != null)
                cur_scene_.Start();
            state_ = AppState.UPDATE;
            break;
            
            case AppState.PAUSE: // 일시 정지
            if (cur_scene_ != null)
                cur_scene_.Pause();
            break;
            
            case AppState.STOP: // ??
            if (cur_scene_ != null)
                cur_scene_.Stop();
            break;
            
            case AppState.DESTROY: // 종료시
            if (cur_scene_ != null)
                cur_scene_.Destroy();
            break;
        }

    }
};