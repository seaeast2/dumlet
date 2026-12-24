# ddb 소스 표시 명령 개발 계획

2026-12-20 · 1차 구현 및 Linux 검증 완료 · Windows 실행 검증 대기
근거 문서 · [ddb list 조사](2026-12-20_ddb_list_조사_completed.md)

## 1. 목표와 범위

개발자가 중단점에서 `l`을 입력하면 실행 중인 파일의 해당 줄을 바로 확인할 수 있게 한다. 다른 줄이나 import한 파일을 살펴본 뒤에도 `p`, `n`, `s`, `c`가 원래 실행 위치에서 동작해야 한다.

**1차 릴리스는 기존 `.vm`과 `.obj.json`으로 동작한다.** ddb에 검색 경로와 소스 표시 기능을 추가하고 Linux와 Windows에서 검증한다. 컴파일러가 경로를 기록하는 기능은 2차 선택 과제로 분리한다. DVM 명령어, 내장 API, Studio 연동, 동일 파일명에 대한 컴파일러 식별 방식은 변경하지 않는다.

아래 명령 구문과 경계 동작을 1차 구현과 테스트의 기준으로 사용했다.

## 2. 사용자 동작과 판정 기준

| 입력 | 기대 동작 |
|---|---|
| `list`, `l` | 중단 직후에는 현재 행을 포함한 최대 10줄을 출력한다. |
| 인자 없는 명령 반복 | 직전에 표시한 파일에서 마지막 출력 행 다음부터 최대 10줄을 보여준다. |
| `list 20`, `l 20` | 현재 중단된 소스 파일에서 20행 주변을 표시한다. 직전에 열어 본 다른 파일의 영향을 받지 않는다. |
| `list hello.dum:5` | 디버그 정보에 등록된 hello.dum의 5행 주변을 표시한다. 첫 실행 전에도 허용한다. |
| `list "my file.dum:5"` | 따옴표 안의 공백을 보존한다. 파일명과 행 번호는 마지막 콜론으로 분리한다. |
| `r`, `c`, `s`, `n` 이후 | 조회 위치를 초기화한다. 다시 멈추면 새 실행 위치를 사용한다. 같은 줄에서 재중단해도 초기화한다. |

- 행은 1부터 센다. 처음 표시할 때 목표 행 앞 4줄과 뒤 5줄을 기본으로 한다. 파일 끝에서는 시작 행을 앞당겨 최대 10줄을 채운다. 다음 페이지에서는 이전 행을 반복하지 않는다.
- 파일명과 표시 범위를 먼저 쓰고 각 줄에 번호를 붙인다. 현재 중단된 파일과 행이 모두 일치할 때만 `=>`를 붙인다. 명시적으로 조회한 행은 실행 위치를 바꾸지 않는다. 빈 줄, 주석, 들여쓰기를 보존한다.
- 표시할 다음 행이 없으면 파일 끝임을 알린다. 중단 전이나 종료 후에 현재 위치가 필요한 명령을 입력하면 `list 파일명:행` 또는 중단점 설정 방법을 안내한다.
- `listx`, 0, 음수, 정수 범위 초과, 숫자 뒤의 문자, 여분 인자, 닫히지 않은 따옴표는 거부한다. 오류 시 기존 페이지와 VM 상태를 유지한다.

예를 들어 `b arr_01.dum 10`과 `r` 이후 `l` 출력에는 다음 행들이 포함되어야 한다.

```text
    9    a[1] = 99;
=> 10    a[2] = 1;
   11    printf("%d", a[1] + a[2]); // 100 출력
```

## 3. 소스 파일 탐색

1. [ddb/main.cpp](../ddb/main.cpp)에 반복 가능한 `--source-dir DIR`을 추가한다. 기존 `-v`, `-r`과 VM 인자 처리를 유지한다. 상대 경로는 ddb를 실행한 디렉터리를 기준으로 해석한다.
2. 현재 위치는 `last_hit_loc_info_`의 파일 ID를 `dvm_debug_get_file`로 변환한다. 명시한 파일명도 VM의 파일 목록과 대조한다. 임의의 절대 경로나 상위 디렉터리 이동은 허용하지 않는다.
3. 사용자가 지정한 디렉터리에서 먼저 찾는다. 후보가 없으면 VM 디렉터리와 현재 작업 디렉터리에서 찾는다. 각 단계에서 동일한 실제 파일은 한 번만 센다. 서로 다른 후보가 둘 이상이면 후보 목록과 검색 경로를 하나로 좁히는 방법을 안내한다.
4. 원본이 없거나 읽지 못하면 파일명과 검색한 위치를 표시하고 프롬프트로 돌아온다. ddb 시작 시 원본 파일을 요구하지 않는다. 소스가 변경됐을 경우 현재 산출물로는 빌드 당시 내용과 일치하는지 보장할 수 없음을 README에 명시한다.

`.file`에는 파일명만 남는다. `.obj.json`의 `line_infos`는 실행 가능한 행만 담기 때문에 주석과 빈 줄을 복원할 수 없다. `--depfile`의 파싱 순서와 VM 파일 ID도 일치하지 않는다. 따라서 1차에서는 실제 소스 파일을 읽고 이 두 목록을 순번으로 연결하지 않는다.

## 4. 구현 순서

### 1단계 · 소스 읽기와 경로 탐색

- [x] [main.cpp](../ddb/main.cpp)에서 검색 옵션과 VM 디렉터리를 수집하고 디버거에 전달한다.
- [x] `ddb/SourceListing.h`, `ddb/SourceListing.cpp`에 파일 탐색, 행 읽기, 출력 범위 계산을 분리한다. 한 번의 조회에는 한 파일만 열고 첫 행의 UTF-8 BOM과 CRLF를 처리한다. 마지막 개행으로 가짜 빈 행을 추가하지 않는다.
- [x] [Makefile](../Makefile)의 ddb 소스 자동 수집과 [Visual Studio 프로젝트](../ddb/ddb.vcxproj) 및 필터 등록을 확인한다. C++17 경로 API를 도입하면 모든 ddb 구성의 언어 표준도 확인한다.
- [x] 짧은 파일, 빈 파일, 첫 행, 마지막 행, 마지막 개행이 없는 파일, 공백 경로와 중복 후보를 검증한다.

### 2단계 · 명령 처리와 실행 상태 분리

- [x] [DebugCommander.h](../ddb/DebugCommander.h)에 LIST 명령과 선택적 파일명·행 번호를 추가한다. [DebugCommander.cpp](../ddb/DebugCommander.cpp)의 Parse에서 첫 토큰 전체를 비교하고 Execute에서 조회를 호출한다.
- [x] 마지막으로 표시한 파일과 다음 시작 행을 별도로 저장한다. 출력에 성공한 경우만 갱신한다. 명령 처리 중 VM 레지스터, 중단점, 호출 스택과 변수 조회용 ObjDatabase 상태를 수정하지 않는다.
- [x] PrintBreakPoints에서 중단과 종료에 맞춰 조회 위치를 초기화한다. `p`와 중단점 설정만으로는 페이지를 초기화하지 않는다.
- [x] 진입 파일에서 import 파일로 이동한 경우와 같은 줄에 다시 멈춘 경우를 확인한다.

### 3단계 · 자동 검사와 배포 문서

[driver_test.py](../test/frontend/driver_test.py)에 표준 입력으로 ddb 세션을 실행하는 회귀 검사를 추가한다. 출력 중 명령어를 그대로 되풀이하는 부분과 실제 소스 행을 구분해 행 번호, 화살표, 원문을 함께 검증한다.

| 검사 | 통과 기준 |
|---|---|
| 기본 중단과 재개 | arr_01.dum 10행에만 화살표가 있고 `p`에서 변수 a, `n`에서 11행, `c`에서 100을 확인한다. |
| 페이지 이동 | 25행 이상인 임시 소스로 처음, 중간, 마지막 페이지와 EOF를 검사한다. 잘못된 명령 뒤에도 다음 행이 유지된다. |
| 파일 전환 | hello.dum 5행에서 멈춰 import_04.dum을 조회해도 해당 파일에 화살표가 생기지 않는다. 계속 실행 결과는 hello100이다. |
| 경로와 인코딩 | 한글, 공백, BOM, CRLF, 다른 작업 디렉터리, 원본 누락, 동일 이름의 복수 후보를 검사한다. |
| 호환성 | 새 옵션 없이 기존 디버깅 세션이 동작한다. 원본이 없어도 중단과 재개가 가능하다. |

- [x] [디버깅 안내의 중단점 사용법](2026-12-24_Dumlet_빌드와_실행_안내_completed.md#중단점-사용)에 Linux·Windows 사용 예와 탐색 규칙, 오류 복구 방법을 추가한다.
- [x] 아래 검증을 실행하고 커밋, 환경, 결과, 미실행 항목을 기록한다. 기존 Linux 언어 검사 9건의 알려진 실패와 새 실패를 구분한다.
- [x] 1차 완료 시 문서 상태와 파일명을 `completed`로 갱신한다. 2차 선택 과제의 진행 여부는 별도로 기록한다.

## 5. 검증 재현 명령

Linux에서는 RapidJSON을 시스템에 설치하거나 make에 `RAPIDJSON_INCLUDE=/path/to/include`를 지정한다.

```bash
make -j2
python3 test/frontend/driver_test.py out/dumletc
out/dumletc -d -I test/test_import -o out/ddb-import.vm test/import_04.dum
printf 'b hello.dum 5\nr\nl\nlist import_04.dum:7\nc\nexit\n' | out/ddb --source-dir test --source-dir test/test_import out/ddb-import.vm
make -j2 test-linux
```

Windows에서는 Visual Studio Developer PowerShell에서 다음을 실행한다.

```powershell
msbuild dumlet.sln /m /p:Configuration=Debug /p:Platform=x64 /p:PlatformToolset=v143 /p:RapidJsonIncludeDir=C:\rapidjson\include
python test\frontend\driver_test.py x64Debug\dumlet.exe
.\x64Debug\dl.exe -d test\arr_01.dum -o x64Debug\arr
.\x64Debug\ddb.exe --source-dir test x64Debug\arr.vm
```

## 6. 2차 선택 과제 · 빌드 시점의 경로 기록

검색 경로를 매번 지정하는 불편을 줄이려면 [컴파일러 진입점](../dumlet/main.cpp)의 `frontend.Sources().Files()`에서 원본 경로를 얻고 [DebugInfo.h](../dumlet/backend/lowering/DebugInfo.h)에서 선택적 경로 정보를 직렬화한다. [ObjDatabase.cpp](../ddb/ObjDatabase.cpp)는 경로 정보가 없는 구버전 JSON도 계속 읽어야 한다.

도입 전 절대 경로 노출, 프로젝트 이동 시 상대 경로 기준, 소스 변경 감지 방법을 결정한다. 동일 파일명이 서로 다른 경로에서 들어오는 경우에는 [Dvm.cpp](../dumlet/backend/dvm/Dvm.cpp)의 파일명 중복 제거와 프런트엔드 식별 방식까지 검토한다. 경로를 하나로 확정할 수 없다면 자동 선택하지 않는다.

## 7. 1차 완료 기록

- 기준 커밋은 `cb39d92d3fc69ca2ebe5411bb19e2fb416d5f12b`이다. 기존 Linux 빌드·테스트 변경이 있는 작업 트리에서 구현하고 검증했다.
- Ubuntu 24.04.5, GCC/G++ 13.3, C++17에서 `make -j2 test-linux RAPIDJSON_INCLUDE=../caanoo/vendor/rapidjson/include`가 종료 코드 0으로 완료됐다. 드라이버 연동 14건에 소스 표시 검사 5건이 포함된다. 언어 예제 159건 중 150건 통과, 기존 9건의 실패 진단과 출력이 기준에 일치했다. 새 실패는 없다.
- ASan·UBSan 내장 검사, 문법 189건, 렉서·파서·실행 36건, 검사 도구 13건, 백엔드 396건, 리플렉션 630건, 문자열 702건, 표준 라이브러리 450건이 통과했다. Linux에서는 Windows ARC 힙 probe를 실행하지 않았다.
- 실제 세션에서 import_04.dum 7행에서 hello.dum 5행으로 재개할 때 표시 파일과 화살표가 갱신되고 최종 출력이 hello100임을 확인했다.
- Visual Studio 프로젝트와 필터 XML에서 파일 등록과 네 구성의 C++17 설정을 검사했다. MSBuild와 Windows SDK가 없는 환경이라 5절의 Windows 빌드와 실행 검증은 남아 있다.
- 2차 선택 과제는 보류했다. 기존 VM과 디버그 JSON 형식을 유지하고 현재 디스크의 소스를 읽는다. 빌드 당시 원문과의 일치 여부는 검사하지 않는다.
