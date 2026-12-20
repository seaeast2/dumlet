# ddb에서 list 명령으로 소스 표시하기

## 조사 결과

현재 `list`와 `l`은 지원하지 않는다. 소스 파일을 찾을 수 있다면 DVM 명령어와 바이트코드 형식을 바꾸지 않고 ddb에서 구현할 수 있다.

Linux에서 저장소 루트를 기준으로 아래 명령을 실행했다.

```bash
make -j2
out/dumletc -d -I "$PWD/test/test_import" -o out/ddb-import.vm "$PWD/test/import_04.dum"
printf 'b hello.dum 5\nr\nlist\nl\nc\nexit\n' | out/ddb out/ddb-import.vm
```

중단점에서 `hello.dum line : 5`, 호출 스택 `main.i`와 `sum.iii`가 출력됐다. 두 명령은 모두 잘못된 명령으로 처리됐고, 계속 실행하면 `hello100`이 출력됐다.

## 코드에서 확인한 범위

- [DebugCommander.cpp](../ddb/DebugCommander.cpp)의 Parse와 Execute에는 r, c, b, p, s, n만 있다. PrintBreakPoints가 저장하는 last_hit_loc_info_의 file_id와 line, dvm_debug_get_file로 현재 파일명과 줄 번호를 알 수 있다.
- [FrontendSession.cpp](../dumlet/frontend/FrontendSession.cpp)의 ParseFile은 SourceManager에 전체 입력 경로와 내용을 보관한다. ASTContext에는 GetFilename(path)만 등록한다.
- [Dvm.cpp](../dumlet/backend/dvm/Dvm.cpp)는 파일명 기준으로 .file을 발행한다. 예제의 .file 1은 hello.dum, .file 2는 import_04.dum이다. .loc 1 5 4는 1번 파일의 5행을 가리킨다. 절대 경로로 컴파일해도 디렉터리는 사라진다.
- [DebugInfo.h](../dumlet/backend/lowering/DebugInfo.h)의 .obj.json에는 함수별 실행 가능 행과 변수 정보가 들어간다. 원문과 주석, 빈 줄은 없다. --depfile은 선택 사항이고 파싱 순서는 .file 번호와 다를 수 있다. 이 예제에서도 진입 파일이 먼저 파싱되지만 파일 번호는 2다.

## 제안하는 구현 순서

1. ddb에서 명령의 첫 토큰이 정확히 `l` 또는 `list`일 때만 처리한다. 중단 시 현재 행 주변 10줄을 번호와 함께 출력하고 현재 행에는 화살표를 붙인다. 연속 호출은 다음 10줄을 보여주고 실행 위치가 바뀌면 기준을 다시 잡는다. 명시적 `list 20`, `list hello.dum:5`도 같은 출력 함수를 쓴다.
2. 기존 산출물은 사용자가 지정한 소스 검색 디렉터리, VM 옆, 현재 디렉터리에서 찾는다. 예제는 test/test_import 경로 지정이 필요하다. 후보가 여럿이면 임의 선택하지 않는다. 원본이 없거나 아직 멈추지 않았다면 필요한 경로나 명령을 안내하고 세션을 유지한다.
3. 자동 탐색이 필요하면 [main.cpp](../dumlet/main.cpp)에서 접근 가능한 frontend.Sources().Files()를 활용해 -d의 .obj.json에 선택적 경로 정보를 추가한다. 빌드 경로 노출과 원본 변경 가능성을 고려한다. 같은 이름의 파일은 현재 .file 단계에서 합쳐지므로 완전한 구분에는 컴파일러의 파일 식별 방식도 바꿔야 한다.
4. [driver_test.py](../test/frontend/driver_test.py)에서 중단점과 단계 실행 뒤 표시 위치, 파일 전환, 처음과 끝, 한글과 CRLF, 경로 공백, 원본 누락 및 계속 실행 결과를 검사한다.
