# Dumlet 내장 DVM의 main 통합

2026-12-20 · 완료 (Linux 통합, Windows 검증 보류) · 대상 저장소 `~/works/dumlet`

## 목표

`origin/studio-embedded-dvm`의 Linux 내장 실행 기능을 Dumlet `main`에 통합한다. 독립 실행형 DVM과 내장 DVM이 컴파일러, 바이트코드 형식, 명령어 실행 루프를 공유하도록 유지한다. 기존 사용자는 같은 명령으로 빌드하고 Studio는 같은 C API로 연결할 수 있어야 한다.

Godot 노드, 장면별 실행 예산, GDExtension과 카누 패키징은 DumletStudio에서 관리한다. Dumlet 빌드에 Godot이나 GPH SDK 의존성을 추가하지 않는다. Windows에서는 기존 독립 실행형 도구의 호환성을 확인한다. 내장 API의 Windows 이식은 이번 범위에서 제외한다.

## 출발점

| 항목 | 작성 시점의 Git 참조 |
|---|---|
| Dumlet 기준 | `origin/main` · `1da005ce182f24404d93eba982c8d23c6e46b0fc` |
| 통합 대상 | `origin/studio-embedded-dvm` · `fbb6f640071235ffd5b168da642e4971528266ab` |
| 소비자 | `~/works/caanoo`의 DumletStudio `b7f9d50`이 위 대상 커밋을 서브모듈로 고정 |

작성 당시 main에만 있는 커밋은 0개, 통합 대상에만 있는 커밋은 6개다. 변경된 22개 파일 중 8개는 신규 `embed/` 파일이다. 대상 커밋에서 Linux 기본 검사와 내장 검사는 통과했다. 통합 후에는 최종 소스로 다시 검증한다.

## 1. 이력 확인과 통합

저장소 루트에서 기존 작업을 보존하고 두 원격 브랜치의 최신 상태를 확인한다.

```bash
git status --short --branch
git fetch origin
git rev-list --left-right --count origin/main...origin/studio-embedded-dvm
git log --oneline origin/main..origin/studio-embedded-dvm
git diff --stat origin/main...origin/studio-embedded-dvm
git merge-base --is-ancestor origin/main origin/studio-embedded-dvm
```

- [x] 대상에 위 6개 커밋이 포함되는지 확인한다. 추가 변경이 있으면 범위를 검토한다. 이미 main에 포함된 커밋은 다시 적용하지 않는다.
- [x] 최신 main을 기준으로 통합을 검증한다. main이 대상의 조상이면 `git merge --ff-only origin/studio-embedded-dvm`으로 이력을 유지한다. 양쪽에 새 커밋이 있으면 별도 통합 브랜치에서 병합하고 충돌을 검토한다.
- [x] 검증한 결과를 main에 반영한다. 강제 푸시, 원격 브랜치 삭제, Studio 서브모듈 변경은 수행하지 않는다.

## 2. 공통 코드와 빌드 검토

- [x] `vm.mk`의 `DVM_SRC`와 `dvm/dvm.c`의 실행 루프를 공유한다. `embed/build.mk`의 `EMBED_FLAGS`와 `DVM_EMBEDDED`는 내장용 오브젝트에만 적용한다. 독립형 빌드에 내장 심볼이나 Linux 전용 의존성이 유입되지 않는지 확인한다.
- [ ] `dumlet/ASTContext.cpp`의 import 경로 변경을 Linux와 Windows에서 확인한다. `--depfile`을 생략한 기존 명령과 디버그 정보 생성을 유지한다. 옵션 사용 시 직접·간접 import 경로가 파싱 순서대로 NUL 문자로 구분되는지 검사한다.
- [x] 공통 경로의 파서 길이·피연산자 수 검사와 FFI 출력 변경을 검토한다. 유효한 경계값, 문자열, 타입 정보, 외부 함수 및 기존 출력에 회귀가 있으면 수정하고 재현 테스트를 추가한다.
- [x] `embed/dvm_embed.h`의 C API와 반환 규약을 유지한다. 프로그램을 공유하는 인스턴스 사이의 데이터·힙·스택·레지스터 격리, 중단 후 재개, 출력과 오류 전달, 자원 해제를 확인한다. 명령어 한도와 호출 스레드 CPU 시간 한도를 각각 검증한다.
- [x] 루트 README에 독립형과 내장형 빌드 방법, 검사 명령, `--depfile` 형식과 `embed/README.md` 링크를 추가한다. 신뢰하는 컴파일러 출력만 허용하며 단일 스레드, 재진입 금지, 호스트 콜백의 실행 시간 제약이 있음을 명시한다.

## 3. 검증 및 완료 기준

깨끗한 빌드 디렉터리에서 실행한다. RapidJSON이 시스템 경로에 없으면 두 make 명령에 `RAPIDJSON_INCLUDE=/실제/include/경로`를 전달한다.

```bash
make -j2 test
make -f embed/test.mk test
out/dumletc --verify-ir -I test/test_import --depfile out/import.deps -o out/import.vm test/import_04.dum
out/dvm out/import.vm
tr '\000' '\n' < out/import.deps
```

- [x] 독립형 기본 예제의 결과는 `100`, import 예제는 `hello100`이다. 의존성 목록에서 입력 파일과 `hello.dum`을 확인한다. 간접 import 사례는 별도로 검사한다.
- [x] ASan·UBSan 내장 테스트에서 격리, 재개, 한도 초과, 오류 후 복구와 자원 해제가 통과한다. 의도한 오류 진단과 sanitizer 실패를 구분한다.
- [ ] 루트 README의 Windows 빌드 및 테스트 절차로 Visual Studio x64, 기존 드라이버, 전체 언어 회귀 검사와 프런트엔드 검사를 확인한다. 실패는 기준 커밋과 비교한다. 실행하지 못한 항목은 이유와 재현 명령을 남긴다.
- [x] Studio 연동을 확인할 때는 임시 체크아웃의 `vendor/dumlet`을 **최종 통합 커밋**으로 맞춘 뒤 Studio 루트에서 `make test-dvm-embed`와 `make test-dumlet-godot`을 실행한다. 기존 작업 폴더의 서브모듈은 그대로 둔다. 최종 커밋이 기존 고정값과 다르면 Studio 담당자에게 갱신할 SHA를 전달한다.
- [x] 최종 SHA, 변경 요약, 환경별 검사 명령과 결과, 미검증 범위 및 후속 작업을 이 문서에 기록한다. 통합을 마치면 상태를 완료로 바꾸고 파일명을 `2026-12-20_Dumlet_내장_DVM_main_통합_completed.md`로 변경한다.

## 4. 최종 통합 기록

- 로컬 `main`의 통합 코드와 Studio 갱신 대상은 `cb39d92d3fc69ca2ebe5411bb19e2fb416d5f12b`이다. fetch 후 기준과 대상이 위 표와 일치했다. 6개 커밋을 fast-forward한 뒤 README, 내장 printf 수정과 재현 검사를 한 커밋으로 추가했다. GitHub 게시 시 동일한 트리로 커밋을 재생성했다. Studio 포인터는 변경하지 않았다.
- `DVM_SRC`와 실행 루프를 공유하고 내장 플래그는 별도 빌드에만 적용한다. 독립형에서 `nm out/dvm`으로 내장 API 및 트랩 심볼이 없음을 확인했다. C API와 반환값은 그대로다.
- 정수 인자 5개 뒤에 리터럴 `%%`가 오면 내장 실행만 오류로 끝났다. 실제 인자를 읽는 변환에만 한도를 적용했다. 수정 전 재현한 테스트가 수정 후 독립형과 같은 `12345%%`를 확인한다. 인자 2개 명령, 509바이트 문자열과 타입 이름 출력 `Type123`도 확인했다.

### Linux 검사 결과

새 out 디렉터리에서 위 3절 명령을 실행했다. 두 make 명령에 `RAPIDJSON_INCLUDE="$PWD/../caanoo/vendor/rapidjson/include"`를 지정했다.

- 독립형 `100`, 중복 import `hello100` 통과. 직접 의존성은 `test/import_04.dum`, `test/test_import/hello.dum` 순이다. 중간 모듈을 추가하고 `-d -I out -I test/test_import`로 컴파일해 입력 → middle → hello 순서와 마지막 NUL까지 바이트 비교했다. VM의 .loc 및 .obj.json 생성도 확인했다.
- ASan·UBSan 격리, 재개, 명령어 및 CPU 시간 한도, 오류 복구, 해제 통과. 잘못된 문자열 주소와 200바이트 할당 오류는 의도한 검사다. 최초 ptrace 환경에서 LeakSanitizer가 종료돼 외부에서 누수 검사를 활성화한 채 재실행했다.
- Windows 실행 파일을 전제로 한 검사에는 임시 Linux 어댑터를 사용했다. `out/linux.sh`에서 dl의 경로 구분자, -c와 출력 확장자를 dumletc에 맞추고 dvm.exe를 dvm에 연결했다. `test_core.run_test`에 test 직속 .dum 전부를 넘겼다. 원본 테스트와 기대값은 유지했다.

| 검사 | 기준 1da005c | 최종 코드 |
|---|---:|---:|
| 전체 언어 예제 159개 | 133 통과 | 150 통과 |
| python3 test/grammar/run.py out/dumletc | import 실패로 중단 | 189/189 |
| test/frontend의 lexer_test.py, parser_test.py, execution_test.py | 6/6, 19/21, 9/9 | 6/6, 21/21, 9/9 |
| driver_test.py (어댑터) | 3/7 | 3/7 |
| python3 test/backend/acceptance.py --bin out --group all --all-modes --out out/acceptance | 360/396 | 396/396 |

전체 언어 검사에서 새로 실패한 파일은 없다. 남은 9개는 다음과 같다.

- 컴파일 실패 4개는 error_03, import_02, lib_list_01, return_01이다. import_02에는 검색 경로가 없다.
- 출력 차이 4개는 lib_engine_01, lib_list_05, new_01, new_02다.
- test_fail_test에는 기대값이 없다.
- 기준에서 import 단계에 막혔던 lib_list_01과 lib_list_05는 임시 기준 체크아웃에 역슬래시 경로 별칭을 둬 같은 타입 오류와 출력 차이를 재현했다.
- driver_test의 test_breakpoint에는 ddb.exe가 필요하다. test_failed_output, test_init_once, test_multiple_inputs_and_arc는 실제 dl.exe의 명령행 로그를 검사한다. Linux 어댑터로는 이 동작을 검증할 수 없다.

### Windows 후속 검증

이 환경은 Linux이며 Visual Studio, MSBuild, Windows SDK, 실제 dl.exe와 ddb.exe가 없다. Windows 경로의 import, 디버거, 드라이버와 DLL, Windows 전용 단위 검사 및 ARC 힙 probe는 미검증이다. 두 커밋의 별도 체크아웃에서 Developer PowerShell로 아래를 실행하고 실패 목록과 진단을 비교한다.

```powershell
msbuild dumlet.sln /m /p:Configuration=Debug /p:Platform=x64 /p:PlatformToolset=v143 /p:RapidJsonIncludeDir=C:\rapidjson\include
.\x64Debug\dl.exe -I test\test_import test\import_04.dum -o x64Debug\imported
.\x64Debug\dvm.exe x64Debug\imported.vm
python run_single_test.py x64Debug class_04.dum
python run_test.py x64Debug --output-dir test\tmp\comparison --jobs 4
python test\grammar\run.py x64Debug\dumlet.exe
python test\frontend\lexer_test.py x64Debug\dumlet.exe
python test\frontend\parser_test.py x64Debug\dumlet.exe
python test\frontend\execution_test.py x64Debug\dumlet.exe
python test\frontend\driver_test.py x64Debug\dumlet.exe
.\test\backend\unit.cmd x64Debug
.\test\backend\arc\build_probe.cmd x64Debug
```

### 추가 Linux 검사와 Studio 인계

- `python3 test/backend/runner_test.py` 10/10, `python3 test/backend/acceptance_tests.py` 3/3 통과.
- `PYTHONPATH=. python3 out/extra.py`에서 기존 reflection, string, stdlib의 run.py 입력 생성기와 check_reject, capture를 사용했다. 수동 관리와 ARC, 9개 모드의 출력과 진단을 검사했다. 리플렉션 630/630, 문자열 702/702, 표준 라이브러리 450/450 통과. Windows probe 기반 힙 감사는 제외했다. out 아래의 어댑터와 로그는 임시 빌드 산출물이다.
- Studio `b7f9d50` 임시 체크아웃에서 기존 Godot 4.4.1과 godot-cpp 바인딩 캐시를 사용했다. vendor/dumlet을 아래 SHA로 체크아웃한 후 Studio 루트에서 `make test-dvm-embed`와 `make test-dumlet-godot` 모두 종료 코드 0을 확인했다. worker 6개와 embedded 8개 모드 및 Starcatch, Movers 실행이 통과했다.
- Studio 담당자에게 전달할 SHA는 `cb39d92d3fc69ca2ebe5411bb19e2fb416d5f12b`이다. Studio에서 서브모듈 갱신이 가능하다. 기존 작업 폴더는 `fbb6f64` 그대로다.

## 5. Linux 테스트 추가 검증

통합 후 임시 어댑터 없이 Linux 바이너리를 직접 실행하도록 검사 도구를 확장했다. 별도 체크아웃에서 아래 명령으로 검증했다. 앞 절의 어댑터 결과는 최초 통합 시점의 기록이다.

```bash
make -j2 test-linux RAPIDJSON_INCLUDE=/home/seaeast2/works/caanoo/vendor/rapidjson/include
python3 run_single_test.py out class_04.dum
python3 run_test.py out --output-dir out/strict --jobs 4
```

- test-linux 종료 코드 0. 독립형, ASan·UBSan 내장 검사, 간접·중복 import와 디버그 정보 검사가 통과했다.
- 문법 189건, 프런트엔드 43건(렉서 6, 파서 21, 실행 9, 컴파일러·VM 연동 7), 검사 도구 자체 테스트 13건이 통과했다.
- 백엔드 396건, 리플렉션 630건, 문자열 702건, 표준 라이브러리 450건이 모두 통과했다. Linux에서는 Windows용 dl 명령행, ddb 및 ARC 힙 probe를 검사하지 않는다.
- class_04 단일 검사 통과. 엄격한 전체 예제 검사는 150/159 통과로 위 9건이 남았다. test-linux는 알려진 진단이나 출력 차이를 대조하며 다른 실패는 오류로 처리한다.

## 6. Linux 디버거 지원 후 재검증

이후 Linux 빌드에 out/ddb를 추가해 5절에서 제외했던 디버거 검사도 실행했다. `make -j2 test-linux RAPIDJSON_INCLUDE=../caanoo/vendor/rapidjson/include`가 종료 코드 0으로 완료됐다. 프런트엔드는 45건으로 늘었다. 중단점 설정과 해제, 호출 스택, 변수 표시, 단계 실행과 재개, EOF, 누락된 디버그 정보 처리를 확인했다. 5절의 다른 검사 결과는 동일하다. Windows 빌드는 실행하지 않았다. 소스 표시 명령은 [list 조사](2026-12-20_ddb_list_조사_completed.md)에 정리했다.
