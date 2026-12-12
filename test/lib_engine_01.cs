import ffi;
import refcnt;
import list_arc;

import Application;

Application app = new Application();

int main() {
    
    //app.Run();
    
    return 0;
}

// -v -r -init_once -I $(SolutionDir)\test\lib -I $(SolutionDir)\test\Engine -I $(SolutionDir)\test\Engine\engine -I $(SolutionDir)\test\Engine\toolcomponents  $(SolutionDir)\test\lib_engine_01.cs -o $(SolutionDir)\test\tmp\lib_engine_01.cs.ssa

/* dl.exe 옵션
@>>
-r -c -I test\lib -I test\Engine -I test\Engine\engine -I test\Engine\toolcomponents
@<<
*/

/* dvm.exe 옵션
>>@
-t -r
<<@
*/

/* 결과 비교
>>>
hello
<<<
*/