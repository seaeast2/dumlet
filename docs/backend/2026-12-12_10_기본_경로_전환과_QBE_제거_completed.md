# 10. 기본 경로 전환과 QBE 제거

[전체 계획](../2026-12-12_Dumlet_C++_백엔드_개발계획_completed.md) · [이전 단계](2026-12-12_09_회귀_차등_검사와_성능_측정_completed.md)

**목표**  사용자가 `dl.exe 입력.dum -o 기본명`으로 만든 파일을 그대로 실행·디버깅할 수 있게 한다. 기본값 변경과 기존 코드 삭제를 별도 변경으로 나누어 문제 발생 시 원인을 좁힐 수 있게 한다. 이 문서의 삭제와 배포 작업은 향후 구현 단계의 계획이다.

## 10.1 전환 전 점검

- [x] [00](2026-12-12_00_기존_동작_고정과_비교_도구_completed.md)의 기준 도구와 입력별 실행 결과를 보관했다. [09](2026-12-12_09_회귀_차등_검사와_성능_측정_completed.md)의 네 구성에서 모든 기존 정상 사례와 새 회귀 검사를 통과했다.
- [x] [05](2026-12-12_05_DVM_호출_규약과_런타임_호환성_completed.md)의 초과 인자, FFI, 참조 횟수, 디버거와 전역 초기화를 확인했다. 기존 성공 입력이 새 경로에서 미지원 진단으로 바뀌는 경우 전환을 보류한다.
- [x] 기존 실행과 달라진 진단·출력마다 근거와 재현 사례가 있다. 성능 기록과 함께 첫 기본값을 정했다. 각 도구의 도움말, 예제와 파일 확장자 변경 안내를 준비했다.

## 10.2 변경 A — 새 백엔드를 기본으로 설정

[컴파일러](../../dumlet/main.cpp)와 [드라이버](../../ddriver/ddriver_cpp/ddriver_cpp.cpp#L147-L179)의 기본 경로를 동시에 `dvm`으로 바꾼다. 이 변경에서는 `--backend=legacy`와 `--backend=qbe-ir`를 명시한 비교 실행을 유지한다.

| 사용법 | 전환 후 동작 |
| --- | --- |
| `dl.exe input.dum -o out` | `dumlet.exe`에 `-o out.vm`을 전달한다. 성공 시 `out.vm` 하나를 생성한다. |
| `dl.exe -d input.dum -o out` | `out.vm`과 `out.obj.json`을 만든다. 기본값과 무관하게 `0 stack`을 사용한다. |
| `dumlet.exe input.dum -o out.vm` | DVM 파일을 직접 쓴다. `-o out.ssa`는 전환 중 QBE 모드에서만 허용하고 DVM 모드에서는 변경된 사용법을 안내한다. |
| `--parse-only`, `--dump-tokens`, `--dump-ast` | 프런트엔드에서 종료한다. VM이나 디버그 파일을 만들지 않는다. |
| `--verify-ir`, `--dump-ir=<폴더>` | 검증과 진단용 덤프를 제공한다. 덤프 파일이 없어도 다음 단계가 동작한다. |

일반 실행은 `1 linear`를 우선 검토하고 측정 근거가 부족하면 `0 stack`으로 시작한다. `--opt=2`는 명시한 경우에만 선택한다. `-d`와 충돌하는 명시적 옵션은 [03의 규칙](2026-12-12_03_QBE_비교_출력기와_컴파일_경로_선택_completed.md)에 따라 오류로 처리한다. 새 경로가 실패하면 진단과 종료 상태를 그대로 반환한다.

기본 실행을 `-v`로 기록해 `dumlet.exe`가 한 번만 호출되고 `qbe.exe` 탐색과 `.ssa` 읽기·쓰기가 없음을 확인한다. 기존 `.ssa`가 같은 폴더에 있어도 변경하거나 읽지 않는다. 빈 VM, 쓰기 실패, 의미 오류, 디버그 파일 생성 실패 시 이전 결과가 성공으로 표시되지 않아야 한다.

## 10.3 검사와 문서 전환

| 기존 의존 지점 | 교체 작업 |
| --- | --- |
| [test_core.py](../../test_core.py), [run_test.py](../../run_test.py) | 도구 존재 검사, 파일 목록, 도움말과 로그를 기본 DVM 경로에 맞춘다. `.vm`과 요청한 `.obj.json`을 검사한다. |
| [파서 회귀](../../test/frontend/parser_test.py#L362-L395) | `.ssa` 안의 연산 문자열 검사를 낮춘 IR과 실행 결과 검사로 옮긴다. `qbe.exe` 부재로 실행 검사가 생략되는 조건을 없앤다. |
| [드라이버 회귀](../../test/frontend/driver_test.py#L30-L88) | `dbgloc`은 IR 원본 위치, `.file`·`.loc`, 실제 중단점으로 대체한다. 부분 출력과 QBE 실패 검사는 직접 VM 쓰기·닫기 실패, 오류 진단과 이전 파일 보존 검사로 옮긴다. |
| [실행 검사](../../test/frontend/execution_test.py), [스냅숏](../../test/frontend/snapshots.py) | 새 기본값과 `0 stack`을 실행하고 토큰·AST 스냅숏은 별도 비교한다. 백엔드 교체만으로 프런트엔드 기대값을 바꾸지 않는다. |
| [README](../../README.md), [드라이버 안내](../../ddriver/README.md) | 새 도구 구성, 빌드와 실행 예, `.ssa` 사용자의 이행 방법, `-d` 제약, 최적화 선택과 문제 재현 방법을 갱신한다. |

변경 A에서 QBE 전용 검사를 별도 비교 그룹에 남긴다. 변경 B에서는 새 검사와 연결된 항목만 정리한다. 새 비교 도구는 이후에도 `0 stack`을 기준으로 최적화 유무를 비교하고, 보관한 예전 결과도 읽을 수 있게 한다.

## 10.4 변경 B — 사용하지 않는 경로 제거

1. 변경 A의 새 기본 빌드를 QBE 없는 독립 폴더에서 먼저 확인한다. 기존 도구가 필요한 마지막 커밋과 [00의 기준 빌드](2026-12-12_00_기존_동작_고정과_비교_도구_completed.md)를 기록해 둔다. 이 계획서 등에서 삭제 예정 소스를 가리키는 링크는 먼저 [기준 커밋의 파일 링크](https://github.com/seaeast2/dumlet/blob/d704aa6cea6f42f5ed52cfc51512b6b7b6087deb/dumlet/QBEIRGen.cpp) 형태로 바꾸고 행 번호를 보존한다.
2. `RunQBE`와 전환용 옵션 분기, 임시 `backend/qbe/`, [기존 생성기 헤더](https://github.com/seaeast2/dumlet/blob/d704aa6cea6f42f5ed52cfc51512b6b7b6087deb/dumlet/QBEIRGen.h)와 [구현](https://github.com/seaeast2/dumlet/blob/d704aa6cea6f42f5ed52cfc51512b6b7b6087deb/dumlet/QBEIRGen.cpp)을 정리한다. `--backend=dvm`은 기존 자동화 호환을 위해 허용한다. 폐기한 선택값은 오류와 대안을 표시한다. [QIRPrinter](https://github.com/seaeast2/dumlet/blob/d704aa6cea6f42f5ed52cfc51512b6b7b6087deb/dumlet/QIRPrinter.cpp)는 호출처와 [헤더](https://github.com/seaeast2/dumlet/blob/d704aa6cea6f42f5ed52cfc51512b6b7b6087deb/dumlet/QIRPrinter.h)를 확인해 사용처가 사라진 부분만 정리한다.
3. [컴파일러 프로젝트](../../dumlet/dumlet-vs2019.vcxproj)와 [필터](../../dumlet/dumlet-vs2019.vcxproj.filters)에서 옛 소스 항목을 정리한다. [솔루션](../../dumlet.sln)에서 QBE 프로젝트 `{3226CC44-B2A6-4420-9B1C-9ACC73D03375}`와 해당 종속성, 구성 매핑을 제거한다. DVM·FFI·ddb 간 종속성은 유지한다.
4. [드라이버 전용 솔루션](../../ddriver/ddriver.sln)에는 [testapp2](https://github.com/seaeast2/dumlet/blob/d704aa6cea6f42f5ed52cfc51512b6b7b6087deb/ddriver/testapp2/testapp2.c)가 [qbe.exe라는 이름](https://github.com/seaeast2/dumlet/blob/d704aa6cea6f42f5ed52cfc51512b6b7b6087deb/ddriver/testapp2/testapp2.vcxproj)으로 빌드되는 별도 경로가 있다. 컴파일러 한 번에 전달되는 인자를 검증하도록 바꾸고 두 번째 도구 전용 대상만 정리한다.
5. 더 이상 참조하지 않는 `qbe/` 원본과 [.gitignore](../../.gitignore)의 전용 항목을 정리한다. 재사용한 코드와 [원 라이선스](https://github.com/seaeast2/dumlet/blob/d704aa6cea6f42f5ed52cfc51512b6b7b6087deb/qbe/LICENSE)를 대조해 남는 코드에 필요한 저작권·라이선스 표기를 보존한다. 이력 문서와 제품 의존성을 구분해 검토한다.
6. [엔진 복사 스크립트](../../copy_to_engine.bat)의 실행 파일 와일드카드를 배포 목록으로 바꾼다. 이전 빌드의 `qbe.exe`와 테스트용 실행 파일이 섞이지 않도록 빈 준비 폴더에서 목록을 확인한다. 실제 엔진 폴더에 설치하는 일은 별도 배포 작업이다.

## 10.5 새 환경에서 재검증

기존 빌드 출력이 없는 체크아웃을 준비한다. [빌드 안내](../../README.md#빌드와-실행)에 따라 설치된 도구 집합과 RapidJSON 경로를 사용한다. 아래는 VS 2022 Developer PowerShell에서 v143을 사용하는 예다.

```powershell
msbuild dumlet.sln /m /p:Configuration=Debug /p:Platform=x64 /p:PlatformToolset=v143 /p:RapidJsonIncludeDir=C:\rapidjson\include
msbuild dumlet.sln /m /p:Configuration=Release /p:Platform=x86 /p:PlatformToolset=v143 /p:RapidJsonIncludeDir=C:\rapidjson\include
git grep -n -i -E 'qbe|\.ssa|3226CC44' -- ':!docs'
New-Item -ItemType Directory -Force test\tmp\cutover
.\x64Debug\dl.exe -v -d test\arr_01.dum -o test\tmp\cutover\arr
.\x64Debug\dvm.exe test\tmp\cutover\arr.vm
.\x64Debug\ddb.exe test\tmp\cutover\arr.vm
```

- 예제의 반대 조합인 x64 Release, x86 Debug도 빌드한다. 솔루션의 `x86`은 프로젝트의 `Win32`에 연결된다. `Debug Static`과 `Release Static`은 프로젝트별 실제 매핑을 확인한다. 검색 결과 중 과거 형식 안내와 거부 테스트는 의도한 참조로 기록한다.
- 출력 폴더와 `PATH`에 QBE가 없는 상태에서 실행한다. `dumpbin /dependents`로 DLL 참조를 검사하고, 자식 프로세스 호출은 드라이버 로그와 실제 독립 실행으로 따로 확인한다. 산출물은 `arr.vm`과 `arr.obj.json`이고 VM 출력은 `100`이다. ddb에서 `b arr_01.dum 10`, `r`, `c`로 중단과 재개를 확인한다.
- [09의 전체 검사](2026-12-12_09_회귀_차등_검사와_성능_측정_completed.md)를 기본값과 강제 `0 stack`에서 반복한다. 제출용 기록에는 빌드별 도구 목록, 회귀 차이, 성능 표, 알려진 한계와 재현 명령을 남긴다.

## 장애 대응과 완료 조건

최적화에서만 재현되는 문제는 `--opt=0 --regalloc=stack`으로 분리하고 원인 패스를 끈 뒤 같은 사례를 재검증한다. 공통 코드 생성 문제면 전환을 중단하고 직전 검증 빌드 전체를 사용한다. 변경 B 이후 과거 동작이 필요할 때는 보관한 버전을 별도 폴더에서 실행한다. 실행 중 서로 다른 버전의 도구를 섞지 않는다.

- [x] 기본 빌드·실행·디버깅·테스트·배포 준비의 어느 단계도 QBE 파일이나 프로세스를 요구하지 않는다.
- [x] 새 경로의 IR 덤프에서 소스 위치부터 최종 DVM 명령까지 추적할 수 있다. 실패한 입력과 원인을 독립적으로 재현할 수 있다.
- [x] 새 체크아웃에서 문서의 명령을 그대로 따라갈 수 있고, 삭제 뒤에도 [전체 계획](../2026-12-12_Dumlet_C++_백엔드_개발계획_completed.md)과 세부 문서의 링크가 유효하다.
