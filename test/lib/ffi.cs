// ffi 함수 목록
// vm api 목록
void printf(string s);
//void printf(string s, int a);

// dumlet api 목록
int dumlet_scene_create();
int dumlet_sprite_create();
int dumlet_image_create(string s);
int dumlet_text_create_ansi(string front_path, string utf8_str, int font_size, int color, int align);
int dumlet_text_create_utf8(string front_path, string utf8_str, int font_size, int color, int align);
void dumlet_addChild(int parent_id, int child_id);
void dumlet_removeChild(int child_id);
void dumlet_removeChildren(int parent_id);
bool dumlet_getVisible(int id);
void dumlet_setVisible(int id, bool state);
float dumlet_get(int id, int prop);
void dumlet_set(int id, int prop, float value);
int dumlet_action_create(int id, int prop, float value);
void dumlet_addEventListener(int id, int event_type, int action_id);
void dumlet_removeEventListener(int id, int event_type, int action_id);
void dumlet_removeEventListeners(int id, int event_type);
float dumlet_engine_get_deltatime();

// 신규 ffi
//GUI 계열의 경우 아래 함수 호출 후 객체를 자식으로 등록합니다
//GUI 시작점에는 이미지 추가 불가
int dumlet_Gui_Object();
//객체 생성 API로 고유한 id 반환하며 해당 id로 AddChild 처리를 합니다.
int dumlet_Object_Object();
//Scene에 객체를 등록할 때 사용합니다.
void dumlet_ToolScene_AddChild(string scene_name, int child_id);

//Scene을 시작할 때 이름으로 시작합니다..
void dumlet_ToolScene_Start(string scene_name);

//Object간 부모 자식 관계를 설정합니다.
void dumlet_Object_AddChild(int parent_id, int child_id);

//Tool Component - Image 컴포넌트 컴포넌트 적용할 대상 객체 아이디와 이미지 경로를 지정하여 객체를 이미지 객체로 설정합니다.
int dumlet_Image(int target_id, string image_resource_path);