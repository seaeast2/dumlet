# 00. 기존 동작 고정과 비교 도구

[전체 계획](../dumlet-backend-plan.md) · [다음 단계](01-ir.md)

**목표**  기존 컴파일러를 다시 빌드할 수 있고, 어떤 입력에서 어느 단계가 달라졌는지 한 번에 확인할 수 있게 한다. 이 작업은 첫 IR 명령을 구현하기 전에 끝낸다.

## 00.1 기준 빌드 보존

[첫 커밋 d704aa6](https://github.com/seaeast2/dumlet/tree/d704aa6cea6f42f5ed52cfc51512b6b7b6087deb)의 실행 경로를 기준으로 삼는다. 실제 착수 시 소스가 더 진행됐다면 해당 커밋도 기록하고 차이를 먼저 판정한다. 전환 전 실행 파일을 보관하는 폴더는 새 빌드가 덮어쓰지 못하게 분리한다.

| 보관할 것 | 재현에 필요한 정보 |
| --- | --- |
| 도구 | `dl.exe`, `dumlet.exe`, `qbe.exe`, `dvm.exe`, `ddb.exe`, `dvm_ffi.dll`과 각각의 SHA-256 |
| 빌드 | 커밋, 로컬 수정 여부, 구성, 플랫폼, 도구 집합, Windows SDK, RapidJSON 버전, 실행한 명령 |
| 입력 | `test/*.dum`, 하위 라이브러리와 import 파일, 드라이버와 VM 옵션, 실제 작업 디렉터리 |
| 출력 | 입력별 종료 코드와 표준출력·오류, SSA, VM, 디버그 JSON, 컴파일과 실행 시간, 파일의 유무 및 크기 |

[README의 빌드 방법](../../README.md#빌드와-실행)으로 먼저 x64 Debug를 준비한다. 아래는 **현재 도구로 실행 가능한 명령**이다. 저장소 루트에서 실행하며 `test/tmp`는 버전 관리에서 제외된다.

```powershell
git rev-parse HEAD
git status --short
python run_test.py x64Debug --output-dir test\tmp\backend\legacy\x64Debug --jobs 4
python test\frontend\lexer_test.py x64Debug\dumlet.exe
python test\frontend\parser_test.py x64Debug\dumlet.exe
python test\frontend\execution_test.py x64Debug\dumlet.exe
python test\frontend\driver_test.py x64Debug\dumlet.exe
```

## 00.2 최초 판정표

[이전 검증 기록](../dumlet-top-down-parser-plan.md#검증-결과)의 x64 Debug 결과는 159개 중 150개 통과다. 42개의 별도 테스트는 네 빌드 구성에서 각각 통과했다. 전체 스크립트 실행은 알려진 실패가 있으므로 종료 코드 1이 예상된다. 새 작업에서는 같은 개수뿐 아니라 각 파일의 상태와 출력을 대조한다.

| 기존 사례 | 첫 실패와 판단 기준 |
| --- | --- |
| `error_03.dum`, `lib_list_01.dum` | 의미 분석이 각각 `error_03.dum` 22행 11열, `List.dum` 15행 26열에서 중단된다. 실패한 입력으로 새 VM을 만들지 않는다. |
| `return_01.dum` | `float` 함수가 `void` 호출 결과를 반환해 QBE가 거부한다. 새 경로는 반환 타입 검증에서 더 일찍 거부할 수 있다. 이때 원인과 위치를 비교한다. |
| `lib_engine_01.dum`, `refcnt_08.dum` | 빌드 성공 후 출력이 비어 있다. 기대값 `hello`, `01234`와의 차이와 실제 프로세스 상태를 남긴다. |
| `lib_list_05.dum` | 기존 출력 `010101012301230123`과 기대값 `010123`을 구분한다. |
| `new_01.dum`, `new_02.dum` | x64 출력은 각각 `32 72 112`와 `24`다. Win32 기준은 별도로 채집한다. 포인터를 모두 같은 기호로 치환하면 배치 오류가 숨겨진다. |
| `test_fail_test.dum` | 기대 출력 블록 누락을 검출하는 실행기 자체의 테스트다. 컴파일 단계에 진입하지 않아야 한다. |

입력과 기대값은 보존한다. 기존 실패가 사라지면 수정 근거와 새 기대값을 별도 회귀 사례로 남긴다. 매 실행에서 9개를 무조건 통과로 바꾸거나 무시하지 않는다.

## 00.3 비교 실행기 구현

1. [test_core.py](../../test_core.py)의 옵션 추출을 재사용한다. `@>> … @<<`는 드라이버, `>>@ … <<@`는 VM, `>>> … <<<`는 기대 출력이다. 공백을 포함한 파일 경로는 프로세스 인자 배열의 한 원소로 전달한다.
2. 새 `test/backend/compare.py`는 빌드 경로, 백엔드, 최적화 수준, 할당기, 반복 횟수, 결과 루트를 받는다. **지원하지 않는 옵션을 기존 실행 파일에 전달하지 않는다.** legacy 실행 파일에는 원래 옵션만 준다.
3. 출력 경로는 `<run>/<platform-config>/<backend>/<mode>/<fixture>/`로 분리한다. 비교 전에 빈 폴더를 만들고 모든 프로세스에 시간 제한을 설정한다. 실행하지 못한 단계와 출력이 빈 단계를 구별한다.
4. `result.json`에 `input, sourceHash, argv, target, stage, exitCode, stdout, stderr, artifacts, elapsedMs`를 기록한다. 로그는 원본 바이트를 함께 보존하고 비교를 위한 복사본에서만 절대 경로와 개행을 정규화한다. 토큰의 열, 출력 공백, 호출 순서, 부호는 유지한다.
5. 기존 드라이버는 실패한 자식 프로세스 정보를 일부만 전달한다. 실패 건은 `dl -v`로 확인한 경로와 인자 순서로 별도 폴더에서 컴파일러, QBE, DVM을 분리 실행한다. 앞 단계 실패 시 다음 단계는 `not-run`이다.
6. 비교 표는 `동일 / 의도한 변경 / 신규 실패 / 미구현 / 실행 환경 오류`로 구분한다. `미구현`은 진행 도중의 상태로만 쓰고 전환 직전에는 0건으로 만든다.

## 00.4 작은 검증 세트부터 고정

| 예제 | 검사 목적 |
| --- | --- |
| [산술 예제](../../test/frontend/parser_test.py) | `printf("%d", 2+3*4)`가 `14`를 출력한다. 입력, IR, VM, 실행 결과를 한 묶음으로 저장한다. |
| [arr_01.dum](../../test/arr_01.dum) | 배열 원소의 주소와 10행 중단점, 재개 후 `100`을 함께 확인한다. |
| [global_var_03.dum](../../test/global_var_03.dum) | `dl -c`와 `dvm -t` 조합에서 전역 초기화가 한 번만 실행된다. |
| [closure_11.dum](../../test/closure_11.dum), [interface_02.dum](../../test/interface_02.dum) | 캡처, 가상 호출, 간접 호출과 반환 직후 값 보존을 확인한다. |
| [refcnt_03.dum](../../test/refcnt_03.dum) | `-r`, `-I test/lib`, VM의 `-r`을 분리해 전달하고 소멸자 출력 횟수를 확인한다. |

## 완료 조건

- [x] 기존 159개를 두 번 실행한 결과에서 달라진 항목을 모두 설명할 수 있다. 누락된 입력, 타임아웃, 실행기 오류가 성공으로 표시되지 않는다.
- [x] 고의로 이전 VM 파일을 남겨 둔 뒤 구문 오류를 발생시키면 그 파일은 실행되지 않는다.
- [x] 새 비교 도구로 같은 빌드를 자기 자신과 비교했을 때 의미상 차이가 0건이다. 한 결과를 복사본에서 변조하면 정확한 파일과 실패 단계가 검출된다.
