# Dumlet String 1.0 검증 결과

[개발 계획](2026-12-15_Dumlet_String_1.0_개발계획_completed.md) · [문자열 사용법](stdlib/2026-12-16_문자열_사용법_completed.md) · [이전 표준 라이브러리 결과](stdlib/2026-12-15_표준_라이브러리_1.0_검증_결과_completed.md)

검증 환경은 Windows, Visual Studio 2022 v143, Python 3.12다. 비교 기준은 `661dd07`에 Standard Library 1.0을 반영한 작업 트리다.

## 구현 전후

| 입력 | 변경 전 관찰 | 현재 검사 |
| --- | --- | --- |
| [함수 반환과 연결](../test/string/core/greet.dum) | `+=`에서 숫자 대상이 필요하다는 진단. `+`만 사용하면 IR 검증에서 `expected numeric type` | `Hello, Dumlet \| Hello, Dumlet!` |
| [배열 복합 대입](../test/string/core/append.dum) | `items[next()] += "!"` 컴파일 거부 | `HelloWorldHelloWorld!`, 호출 1회 |
| [다른 표기의 동등 비교](../test/string/core/equal.dum) | `same / same / different` | `same / same / equal` |
| [정수 직접 대입](../test/string/negative/assignment.dum) | `42`를 주소로 취급해 컴파일 후 빈 출력 | 대입 위치에서 컴파일 거부, [명시적 변환](../test/string/core/conversions.dum) 가능 |
| [리스트](../test/string/core/list.dum) | `AB` | 이전 VM 파일과 새 빌드 모두 `AB`. [동적 값](../test/string/core/lifetime.dum)도 확장, 원소 교체와 삭제 후 유지 |

`test/string`의 입력은 기존 159건과 분리했다. 기존 회귀 입력의 기대값은 수정하지 않았다. 새 리터럴에서 허용하지 않는 내부 NUL과 잘못된 UTF-8 때문에 거부된 기존 정상 입력은 없었다.

## 구현과 수명

1. [타입 검사](../dumlet/TypeChecker.cpp)에서 숫자 연산과 문자열 연산을 구분한다. [IR 생성](../dumlet/backend/lowering/AstLowerer.cpp)은 기존 포인터 슬롯과 부수 효과가 있는 호출을 사용한다. 숫자 덧셈에 대한 IR 검증 규칙은 유지했다. [리터럴 두 개](../test/string/core/fold.dum)의 연결은 컴파일 중 처리하며 이 예제의 동적 할당은 0건이다.
2. [정적 문자열](../dvm/dvm_parser.c)은 `ds1lit_` 레이블로 구분하고, 길이를 별도로 등록한다. 새 코드에서 0은 빈 값이다. 구형 정적 데이터의 첫 오프셋 0은 기존 방식으로 읽는다. 새 바이트코드와 함께 DVM 및 `dvm_ffi.dll`을 업데이트해야 한다.
3. [문자열 저장소](../dvm/dvm_string.inc)는 VM별로 기존 메모리 뒤에 1 MiB를 둔다. 16바이트 헤더, 내용과 종료 바이트를 4바이트로 정렬한다. 빈 공간을 재사용하며 인접한 빈 블록을 병합한다. 빈 저장소에서 한 번에 담을 수 있는 내용은 최대 1,048,559바이트다. 새 값과 원래 값, 빌더 버퍼가 동시에 살아 있으면 실제 한도는 더 작다.
4. 문자열 수명은 `-r`과 독립적이다. 대입 시 새 참조를 확보하고 이전 참조를 놓는다. 인자는 호출 중 보존하고 반환값 한 개를 호출자에게 넘긴다. 임시 값은 호출별로 표시한 지점까지 정리한다. 필드와 배열은 소유 블록이 해제될 때, 전역 값은 재초기화 또는 VM 종료 때 정리한다. [클로저](../test/string/integration/closure.dum)가 사용하는 `String.v_`는 마지막 캡처가 사라질 때까지 유지된다.
5. [내장 FFI](../dvm/dvm_ffi.c)의 문자열 연산은 64번부터 등록한다. 63번 `ds_host`는 호스트의 NUL 종료 반환 버퍼를 즉시 복사한다. 이미지 생성은 기존 34번을 사용한다. 호스트는 `dvm_string_data`가 돌려준 포인터를 호출 중에만 빌려 쓴다. 길이가 있는 외부 입력은 `dvm_string_copy`로 검증하고 복사한다. 이때 얻은 참조는 소유권을 넘기거나 `dvm_string_release`로 반납한다. 별도 보관 시 `dvm_string_retain`으로 참조를 추가한다.

## 검증 행렬

x64와 Win32의 Debug, Release에서 각각 기본 모드 및 O0, SSA 왕복, O1, O2의 stack과 linear를 실행한다. 합계 36개 조합이다. 문자열 입력은 소스 38개와 Python에서 생성한 입력 1개를 수동 관리와 ARC로 실행한다. 시드 704의 유니코드 입력은 12개 문자열의 부분 추출, 길이, 바이트 수, 검색 결과를 Python과 비교한다.

| 검사 | 실행 조합당 통과 | 전체 통과 |
| --- | ---: | ---: |
| 문자열 정상 실행 및 이중 힙 검사 | 36/36 | 1,296/1,296 |
| 문자열 컴파일 오류 진단 | 24/24 | 864/864 |
| 문자열 실행 오류 진단 | 18/18 | 648/648 |
| 표준 라이브러리 | 50/50 | 1,800/1,800 |
| 교차 문법 | 24/24 | 864/864 |
| 기존 개발 계획 검수 | 20/20 | 720/720 |
| 기존 회귀 | 151/159 | 5,436/5,724 |
| 추가 ABI 등 | 20/20 | 720/720 |

총 2,808건의 문자열 검사가 통과했다. 정상 실행 1,296건에서 문자열 저장소와 기존 객체 힙 모두 할당 및 반납 건수가 같았다. 종료 시 남은 문자열 바이트, 생존 객체와 잘못된 해제는 모두 0이었다. 실제 동적 문자열 또는 빌더 할당이 있었던 실행은 1,080건이다. [사용 안내](stdlib/2026-12-16_문자열_사용법_completed.md)의 독립 프로그램 3개도 수동 관리와 ARC에서 각각 출력과 잔여 문자열 바이트를 확인했다.

[전체 회귀 감사](../test/backend/audit_matrix.py)에서 36개 조합 모두 직전 기준과 비교해 새 실패가 0건이었다. 이전부터 실패한 8건은 컴파일 거부 3건(`error_03`, `return_01`, `lib_list_01`), 출력 차이 4건(`lib_engine_01`, `lib_list_05`, `new_01`, `new_02`), 기대값 부재 1건(`test_fail_test`)이다. [이전 결과](stdlib/2026-12-15_표준_라이브러리_1.0_검증_결과_completed.md#이전-기준과의-비교)에 원인과 별도 검사가 있다. 네 구성 모두 프런트엔드 스냅샷, ARC 수명, 연산자와 최적화 검사를 통과했다.

[문자열 검사](../test/string/run.py)는 정상 종료와 전체 출력을 대조한 뒤 성공 입력의 VM 파일을 [계측기](../test/backend/arc/probe.c)로 다시 실행한다. `STRING_HEAP`은 전역 참조를 정리한 뒤 저장소를 일괄 해제하기 전에 측정한다. 실패 예상 입력은 별도로 검사한다. 컴파일 오류는 위치, 진단, 종료 코드 1과 VM 파일 미생성을 확인한다. 실행 오류는 별도 프로세스에서 빈 표준 출력, 오류 문구와 종료 코드 72를 확인한다.

- [같은 VM에서 두 번 실행](../test/string/integration/repeat_once.dum) 시 컴파일러 `-c`와 VM `-t` 조합은 `ABABB`, [재초기화](../test/string/integration/repeat_reset.dum) 시 `-t` 단독은 `v1xv1x`를 출력했다.
- [호스트 검사](../test/string/host/host.c)에서 두 VM이 같은 버퍼를 번갈아 써도 `Aimg1/Atmp Bimg1/Btmp Aimg142 Bimg142`가 유지됐다. 최대 크기와 1바이트 초과, 해제 공간 병합, 잘못된 UTF-8, 내부 NUL, 음의 0, 양·음의 무한대와 NaN도 확인했다. `"a\000b"` 리터럴은 별도 x64 Debug 검사에서 양쪽 메모리 모드 모두 컴파일 오류였다.
- [빈 폴더 배포](../test/backend/cutover.py)는 실행 파일과 라이브러리 20개, Static 구성 매핑 40개, 표준 모듈 15개를 검사했다. 문자열 예제 7개를 두 메모리 모드에서 실행했다. 클로저는 기존 `script/lib`, 나머지는 `script/stdlib`에서 모듈을 찾았다.
- [Windows PR 검사](../.github/workflows/compiler.yml)에 추가한 x64 Debug 부분집합은 로컬에서 40/40을 통과했다. 전체 행렬과 성능 측정은 로컬에서 실행하며 별도 러너를 추가하지 않았다.

## 반복 연결 측정

[측정 스크립트](../test/string/bench.py)는 x64 Release O2/linear에서 ASCII `x`와 한글 `한`을 반복해 같은 출력인지 먼저 확인한다. 동적 할당 횟수와 복사량은 문자열과 빌더 버퍼만 포함한다. 최대 사용량은 16바이트 헤더와 정렬을 포함한 동시 사용 바이트다. 복사량은 버퍼 확장과 `ToString()` 결과 복사를 포함한 내용 바이트 수다.

| 입력 | 반복 | 방식 | 할당 | 복사(B) | 최대(B) | 수동 중앙값 / p95(ms) | ARC 중앙값 / p95(ms) |
| --- | ---: | --- | ---: | ---: | ---: | ---: | ---: |
| ASCII | 10 | `+=` | 9 | 54 | 68 | 11.009 / 11.741 | 11.097 / 12.030 |
| ASCII | 10 | `Append` | 2 | 20 | 64 | 11.612 / 12.351 | 11.845 / 12.933 |
| ASCII | 100 | `+=` | 99 | 5,049 | 236 | 11.142 / 11.954 | 11.117 / 11.802 |
| ASCII | 100 | `Append` | 5 | 337 | 296 | 11.755 / 12.486 | 11.850 / 12.604 |
| ASCII | 1,000 | `+=` | 999 | 500,499 | 2,036 | 11.319 / 11.905 | 11.383 / 12.341 |
| ASCII | 1,000 | `Append` | 8 | 3,254 | 2,316 | 12.034 / 12.680 | 12.277 / 13.040 |
| 한글 | 10 | `+=` | 9 | 162 | 92 | 11.018 / 11.914 | 11.092 / 11.845 |
| 한글 | 10 | `Append` | 3 | 78 | 104 | 11.658 / 12.403 | 11.784 / 12.542 |
| 한글 | 100 | `+=` | 99 | 15,147 | 636 | 10.820 / 11.893 | 11.331 / 12.073 |
| 한글 | 100 | `Append` | 6 | 894 | 656 | 11.758 / 12.176 | 12.082 / 12.742 |
| 한글 | 1,000 | `+=` | 999 | 1,501,497 | 6,036 | 11.254 / 11.733 | 11.458 / 11.933 |
| 한글 | 1,000 | `Append` | 10 | 11,088 | 8,156 | 11.935 / 12.856 | 12.178 / 13.025 |

두 메모리 모드의 할당 횟수와 복사량, 최대 사용량은 같았다. 한글 1,000회에서 빌더는 할당을 999회에서 10회로, 복사를 1,501,497바이트에서 11,088바이트로 줄였다. 대신 버퍼를 확장하는 순간의 최대 사용량은 6,036바이트에서 8,156바이트로 늘었다. 모든 측정 크기에서 빌더 복사량은 최종 바이트 수의 4배 이내였다. 측정한 모든 조건에서 실행 시간 중앙값은 `+=` 쪽이 짧았다. 한글 1,000회 수동 모드에서 `+=`는 11.254ms, 빌더는 11.935ms였다. 짧은 연결에는 `+`와 `+=`가 간단하고, 많은 조각을 이어 붙이면서 할당과 복사량을 줄이려면 빌더를 권한다.

컴파일과 계측을 제외하고 VM 프로세스 시작부터 출력과 종료까지 측정한다. 시작 순서를 바꿔 가며 각 조건을 3회 예열하고 30회 측정한다. p95는 오름차순 29번째다. 작은 작업은 프로세스 시작과 시스템 부하의 영향이 크다.

## 제한

- 문자열은 UTF-8 스칼라 단위로 처리한다. 유니코드 정규화와 문자소 단위 편집, 문화권별 정렬은 제공하지 않는다. `Trim`은 ASCII 공백류만 처리한다.
- `Split`은 남은 부분 문자열을 매번 만들며 `Format`은 문자 위치를 반복 탐색한다. 긴 데이터에서는 시간과 임시 메모리 비용을 고려한다. 빌더도 확장할 때 이전 버퍼와 새 버퍼가 함께 필요하다.
- 문자열 오류는 해당 프로세스를 종료한다. VM별 저장소와 교차 실행을 검사했으며, 공유 FFI의 동시 스레드 실행이나 실제 게임 엔진의 화면 렌더링은 검증 범위에 포함하지 않았다.

## 재현 방법

저장소 루트에서 [빌드 안내](../README.md#빌드와-실행)에 따라 네 구성을 준비한다. 솔루션의 `x86`이 출력 경로의 `Win32`에 대응한다. 각 실행은 새 결과 경로를 지정한다. x64 Native Tools 명령 프롬프트에서 다음 명령을 실행한다.

```bat
call test\backend\arc\build_probe.cmd x64Debug
call test\backend\arc\build_probe.cmd x64Release
python test\string\host\run.py --out test\tmp\string-host
python test\backend\cutover.py --root . --report test\tmp\string-tools.json
```

x86 Native Tools 명령 프롬프트에서 Win32 계측기를 준비한다.

```bat
call test\backend\arc\build_probe.cmd Win32Debug
call test\backend\arc\build_probe.cmd Win32Release
```

PowerShell에서 빠른 검사, 전체 행렬과 성능 측정을 실행한다.

```powershell
python test/backend/acceptance_tests.py
python test/string/run.py --bin x64Debug --out test/tmp/string-quick --probe test/tmp/arc-probe/x64Debug/probe.exe
$builds = 'x64Debug','x64Release','Win32Debug','Win32Release'
foreach ($b in $builds) {
    $probe = "test/tmp/arc-probe/$b/probe.exe"
    python test/string/run.py --bin $b --out "test/tmp/strings/$b" --probe $probe --all-modes --seed 704 --jobs 2
    python test/stdlib/run.py --bin $b --out "test/tmp/string-stdlib/$b" --probe $probe --all-modes --jobs 2
    python test/backend/acceptance.py --bin $b --group all --all-modes --arc-probe $probe --out "test/tmp/string-cross/$b"
}
python test/string/bench.py --out test/tmp/string-bench --samples 30 --warmup 3
```

기존 회귀는 [이전 기준 생성 방법](stdlib/2026-12-15_표준_라이브러리_1.0_검증_결과_completed.md#재현-방법)에 따라 문자열 변경 **전**의 O0/stack 결과와 프런트엔드 스냅샷을 준비한다. 이 검사에서는 기존 표준 라이브러리 검사에서 만든 `test/tmp/std1/base`와 `test/tmp/std1/syntax`를 사용했다.

```powershell
python test/backend/suite.py --bin $builds --baseline test/tmp/std1/base --reference dvm/0-stack --snapshots test/tmp/std1/syntax --out test/tmp/string-full --jobs 3
python test/backend/audit_matrix.py --full test/tmp/string-full --toolset v143 --report test/tmp/string-audit.json
```

`manifest.json`에서 입력과 도구의 해시, 시드, 옵션을 확인한다. `summary.json`에서 실패한 항목을 찾은 뒤 해당 폴더의 `result.json`, `heap.json` 또는 `runtime.json`과 원시 출력을 확인한다. 예를 들어 `--case unicode --seed 704`는 생성 입력을 재현한다. O0/stack에서는 IR을 덤프하고 다른 모드의 예상 밖 실행 실패는 진단용 덤프를 추가로 시도한다.
