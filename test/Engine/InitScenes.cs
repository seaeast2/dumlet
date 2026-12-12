import Object;

import Image;
import Text;
import MyScript;

/*
저작툴에서 자동생성할 컨텐츠 초기화 코드 위치
*/

int scene_count = 1;

Object LoadScene(int scene_index) {
    
    // GUI 처리
    Object gui = new Object(ObjectType.GUI); // GUI 객체 생성.
    
    // 씬에 GUI 등록
    dumlet_ToolScene_AddChild("A", gui.id_);
    
    // 객체 생성
    Object test1 = new Object();
    
    // gui 에 객체 등록
    gui.AddChild(test1);
    
    // gui에 객체 이미지 컴포넌트 생성 + 등록
    Image res0 = new Image(test1.id_, "clock_loader_10_48dp_FILL0_wght400_GRAD0_opsz48.png");
    test1.AddToolComponent(res0);
    
    dumlet_ToolScene_Start("A");

    // 사용자 스크립트 등록
    MyScript res2 = new MyScript();
    test1.AddToolComponent(res2);
    
    // Text 등록
    //Text res1 = new Text();
    //test1.AddToolComponent(res1);
    
    //return scene1;
    return gui;
}