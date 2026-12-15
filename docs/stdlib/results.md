# 1.0 검증 결과

2026-12-15 · Windows · Visual Studio 2022 v143 · Python 3.12 · [개발 계획](../dumlet-standard-library-1.0-plan.md)

## 출시 검사

빌드 구성은 x64 Debug·Release와 Win32 Debug·Release다. 각 구성에서 기본 모드와 O0, SSA 왕복, O1, O2 각각의 stack 및 linear 조합을 실행했다. 총 36개 조합이다.

| 검사 | 모드당 | 36개 조합 합계 |
| --- | ---: | ---: |
| 표준 라이브러리 정상 실행과 힙 검사 | 46/46 | 1,656/1,656 |
| 표준 라이브러리 오류 진단 | 4/4 | 144/144 |
| 교차 문법 | 24/24 | 864/864 |
| 기존 개발 계획 검수 | 20/20 | 720/720 |
| 기존 회귀 | 151/159 | 5,436/5,724 |
| 기존 ABI 등 추가 검사 | 20/20 | 720/720 |

- [표준 검사](../../test/stdlib/run.py)의 기본 시드는 704다. 원본 18개와 Python 생성 입력 8개를 사용했다. ARC 전용 수명 검사 2개를 제외한 모든 입력을 수동 관리와 ARC 양쪽에서 실행했다. x64 Debug는 첫 423건에 인터페이스·확장 수명 27건을 추가해 450건을 확인했다. 다른 세 구성은 각각 450건을 함께 실행했다.
- 정상 입력은 종료 코드와 전체 출력을 확인한 뒤 같은 바이트코드를 계측기로 다시 실행했다. 수거 후 남은 블록과 잘못된 반납은 모두 0개였다. 오류 입력은 잘못된 `List` 타입 인자 수와 찾을 수 없는 모듈이다. 각 입력에서 해당 줄의 진단, 종료 코드 1, VM 파일 미생성을 확인했다.
- Python의 `list`, `deque`, 정렬, 합계와 첫 일치 위치를 기준으로 크기 0, 1, 7, 8, 9, 16, 17, 20에서 고정 시드 연산을 대조했다. [1,024개 검사](../../test/stdlib/collections/pages.dum)는 합계 523,776과 저장소 경계에서의 삭제를 확인한다.
- 빈 폴더에 배포해 실행 파일과 라이브러리, 표준 모듈 13개의 이름과 SHA-256을 검사했다. 대소문자만 다른 중복 파일은 복사 전에 거부됐다. 표준 예제 5개를 두 메모리 모드에서 실행하고 기존·신규 리스트를 쓴 엔진 샘플을 각각 초기화했다. 엔진 전용 네이티브 장면 실행은 검사 범위 밖이다.
- [PR 검사](../../.github/workflows/compiler.yml)는 기존 Windows 러너와 이벤트 설정을 유지하고 x64 Debug에서 두 모드 100건만 추가한다. 전체 행렬과 성능 측정은 로컬에서 실행한다.

## 이전 기준과의 비교

[기존 159건](../dumlet-next-development-results.md)의 입력과 기대값은 유지했다. 이전 실행과 비교해 새로 발생한 실패와 설명되지 않은 차이는 0건이다. 기존 8건은 아래와 같다.

| 입력 | 결과 및 원인 |
| --- | --- |
| `lib_list_01` | 이전 `test/lib/List.dum`의 15행 26열 `delete items_[i]`에서 정수 원소 타입 오류가 재현됐다. 표준 [20개 삽입 예제](../../test/stdlib/collections/list_growth.dum)는 0부터 19까지 순서대로 출력한 다음 `cap32`를 출력했다. |
| `lib_list_05` | 기존 기대는 `010123`이다. 실제 세 번씩 순회한 전체 출력 `010101012301230123`은 [별도 검사](../../test/stdlib/integration/repeat_once.dum)로 확인했다. |
| `lib_engine_01` | `app.Run()`이 주석 처리되어 출력이 비어 있다. 기존 기대는 `hello`다. |
| `error_03`, `return_01` | 의도한 타입 오류로 컴파일이 거부된다. 별도 진단 검사도 수행했다. |
| `new_01`, `new_02` | 절대 주소 출력 기대값이 다르다. 별도 검사로 주소 정렬과 간격을 확인했다. |
| `test_fail_test` | 비교할 기대값이 없다. |

기존 프런트엔드 입력 159개의 토큰은 동일했다. 가져온 모듈을 포함한 AST는 `lib_engine_01`, `lib_list_03`, `lib_list_05`에서 달라졌다. 엔진의 직접 배열 접근을 `GetOr`로 옮기고 호환 `list_arc`에 같은 메서드를 추가한 영향이다. 이 변경을 반영한 스냅샷으로 네 구성의 회귀를 검사했다.

## 리스트 확장 비용

[측정 코드](../../test/stdlib/growth.py)는 x64 Release의 O2/linear에서 동일한 `List<int>`로 두 정책을 비교한다. 고정 증가는 꽉 찰 때 `Reserve(기존 용량 + 8)`을 호출하고 두 배 증가는 `Add`에 맡긴다. 최초 8칸은 확장 횟수에서 제외한다. 매 삽입 전후의 실제 용량 변화를 세고 확장 직전 원소 수의 합으로 복사량을 계산했다. 모든 원소를 다시 읽어 순서를 검증했다.

| 관리 | 원소 | 확장 | 횟수 | 복사 원소 | 최대 용량 | 힙 블록 | 중앙값(ms) | p95(ms) |
| --- | ---: | --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 수동 | 20 | +8 | 2 | 24 | 24 | 5 | 15.228 | 22.135 |
| 수동 | 20 | ×2 | 2 | 24 | 32 | 9 | 14.433 | 24.694 |
| 수동 | 1,024 | +8 | 127 | 65,024 | 1,024 | 161 | 90.704 | 132.536 |
| 수동 | 1,024 | ×2 | 7 | 1,016 | 1,024 | 121 | 19.306 | 25.141 |
| ARC | 20 | +8 | 2 | 24 | 24 | 5 | 16.112 | 27.736 |
| ARC | 20 | ×2 | 2 | 24 | 32 | 9 | 16.428 | 31.840 |
| ARC | 1,024 | +8 | 127 | 65,024 | 1,024 | 161 | 137.007 | 191.450 |
| ARC | 1,024 | ×2 | 7 | 1,016 | 1,024 | 121 | 20.860 | 32.914 |

힙은 게스트의 최대 동시 사용 블록 수다. 바이트 수와 호스트 프로세스 메모리는 측정하지 않았다. 시간은 컴파일과 별도 힙 계측을 제외한 VM 프로세스 시작부터 결과 출력과 종료까지다. 각 조합을 3회 예열한 뒤 측정 시작 순서를 바꿔 가며 30회 실행했다. p95는 오름차순 29번째 값이다. 작은 입력은 프로세스 시작 비용과 시스템 부하에 영향을 받는다.

20개 입력에서는 두 정책 모두 2회 확장하고 24개를 복사한다. 1,024개에서 두 배 증가는 확장 횟수를 127회에서 7회로, 복사량을 65,024개에서 1,016개로 줄였다. 큰 입력을 다룰 때는 [DVM 힙 제한](collections.md#용량과-비용)을 함께 고려한다.

## 재현 방법

저장소 루트에서 [네 가지 빌드](../../README.md#빌드와-실행)를 준비한다. 각 명령의 결과 디렉터리는 새 경로를 사용한다. x64 Native Tools 명령 프롬프트에서는 다음을 실행한다.

```bat
call test\backend\arc\build_probe.cmd x64Debug
call test\backend\arc\build_probe.cmd x64Release
python test\backend\cutover.py --root . --report test\tmp\tools.json
```

x86 Native Tools 명령 프롬프트에서 Win32 계측기를 빌드한다.

```bat
call test\backend\arc\build_probe.cmd Win32Debug
call test\backend\arc\build_probe.cmd Win32Release
```

PowerShell에서 빠른 검사, 전체 검사, 성능 측정을 실행한다.

```powershell
python test/stdlib/run.py --bin x64Debug --out test/tmp/quick --probe test/tmp/arc-probe/x64Debug/probe.exe
$builds = 'x64Debug','x64Release','Win32Debug','Win32Release'
foreach ($b in $builds) {
    $probe = "test/tmp/arc-probe/$b/probe.exe"
    python test/stdlib/run.py --bin $b --out "test/tmp/std/$b" --probe $probe --all-modes --seed 704
    python test/backend/acceptance.py --bin $b --group all --all-modes --arc-probe $probe --out "test/tmp/cross/$b"
}
python test/stdlib/growth.py --out test/tmp/growth
```

`manifest.json`에는 도구·모듈·입력 해시와 시드가, `inputs`에는 실행한 원본과 옵션이 남는다. `summary.json`에서 실패한 항목을 찾고 메모리 모드와 컴파일 모드별 `result.json`, `heap.json`, 원시 출력 파일을 확인한다. 예를 들어 `--case size_17 --seed 704`로 생성 입력 하나를 재실행할 수 있다.

기존 회귀는 변경 전의 구성별 O0/stack 결과를 `test/tmp/before/<구성>/dvm/0-stack`에 보관한 뒤 비교한다. 기준 자료가 없다면 변경 전 체크아웃에서 `python test/backend/compare.py --bin <구성> --out test/tmp/before`로 먼저 생성한다. 기준 없이 실행하면 기존 8개 실패도 차이로 보고하므로 목록을 확인한다.

```powershell
python test/frontend/snapshots.py x64Debug/dumlet.exe test/tmp/syntax --jobs 4
foreach ($b in $builds) {
    python test/backend/compare.py --bin $b --out test/tmp/base --baseline "test/tmp/before/$b/dvm/0-stack" --jobs 4
}
python test/backend/suite.py --bin $builds --baseline test/tmp/base --reference dvm/0-stack --snapshots test/tmp/syntax --out test/tmp/full --jobs 4
python test/backend/audit_matrix.py --full test/tmp/full --toolset v143 --report test/tmp/audit.json
```
