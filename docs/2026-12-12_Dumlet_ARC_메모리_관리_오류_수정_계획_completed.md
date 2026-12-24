# Dumlet ARC 메모리 관리 오류 수정 계획

2026년 12월 12일 · 재현 기준 `13c830d` · 구현 및 회귀 검사 커밋 `1d673063dc994141e2f45f6568b0b87578b64e6b`

## 1. 목표와 범위

**마지막 소유자가 참조를 놓을 때까지 객체를 살려 두고, 수거할 때 소멸자 호출과 힙 반납을 각각 한 번만 수행한다.** 우선 함수 인자를 계산하는 도중의 중복 해제와 반환 객체의 조기 소멸을 막는다. 이후 대입, 분기, 배열, 클로저에서 누락되거나 중복된 참조 연산을 고친다.

[조사 보고서](2026-12-12_Dumlet_대입식과_ARC_조사_completed.md)의 실행 기준은 `24d93ba`다. `13c830d`에서 재현 코드와 검사 도구를 추가했으며 컴파일러와 DVM은 동일하다.

| 검사 | 수정 전 | 완료 기준 |
| --- | --- | --- |
| [ARC 수명 샘플](../test/backend/arc/README.md) | 구성마다 55개 중 40개 통과, 같은 15개 실패 | 기존 55개 전부 통과, 추가 사례도 모두 통과 |
| x64·Win32 × Debug·Release × 기본·`2-linear` | 440건 중 320건 통과, 120건 실패 | 기존 440건 전부 통과, 시간 초과·누락 0건 |
| [VM 힙 계측](../test/backend/arc/probe.c) | Debug에서 컴파일이 멈춘 4건을 제외한 436건 측정. 조합마다 중복 반납 요청 1건 | 모든 수명 샘플에서 `alloc == free`, `live == 0`, `invalid == 0` |
| [대입 문법](../test/backend/arc/conditions.py) | 18개 × 4개 빌드 × ARC 켬·끔. 각각 3개 실행, 15개 구문 오류 | 현행 문법의 실행 결과와 오류 위치를 144건 모두 유지 |

이번 작업은 `-r`과 `clearmem()`을 사용하는 기존 ARC의 정확성을 다룬다. 순환 참조 자동 수집, 약한 참조 도입, 조건식에서의 대입 허용은 별도 과제로 둔다. `if`와 `for`의 대입식은 이 계획의 완료 기준을 충족한 후 진행한다.

## 2. 수정 원칙

- 지역 변수, 값으로 받은 객체 매개변수, 객체 필드, 참조 배열의 각 슬롯은 보유한 참조를 한 번씩 반납한다. 같은 객체를 두 슬롯이 가리키면 소유권도 두 개다. `null`에 대한 증감은 아무 동작도 하지 않는다.
- 식을 계산하는 동안 아직 사용하는 값은 다른 함수가 `clearmem()`을 호출해도 살아 있어야 한다. 임시 보호 때문에 사용자가 관찰하는 `refcnt()`가 달라지지 않도록 한다.
- 참조 수가 0이 된 객체는 수거 후보가 된다. 다시 보유한 객체는 후보에서 제외한다. 소멸자가 다른 객체의 마지막 참조를 놓으면 그 객체도 수거하며 같은 블록에 두 번 진입하지 않는다.
- `-r`을 끈 프로그램의 명시적 `delete`와 `local` 정리, 기존 호출 규약과 객체 헤더를 유지한다. 참조 수 오류를 0으로 보정하거나 소멸자 호출을 생략해 통과시키지 않는다.

## 3. 단계별 구현

### 0단계 · 재현 기준 고정

- [x] 수정 전 네 구성을 빌드하고 6절의 명령으로 기준 결과를 별도 폴더에 보존한다. 4절의 실패 목록 및 기존 40개 통과 사례와 대조한다.
- [x] [테스트용 DVM](../test/backend/arc/probe.c)에 진단 옵션을 추가한다. 오류가 난 블록의 할당 순번, 주소, 참조 수 변화, 수거 예약·취소·반납 순서를 기록한다. 주소가 재사용되면 새 할당으로 구분한다.
- [x] 각 실패에서 `ir/lowered.txt`의 참조 연산을 실제 출력과 대조한다. Debug의 `call_closure_receiver`는 컴파일 단계 실패로 따로 집계한다.

수정 전 결과는 `test/tmp/arc-pre-<구성>`, `arc-pre-conditions-<구성>`, `arc-reference`, `arc-pre-syntax`에 보관했다. 8개 조합에서 모두 40건 통과, 같은 15건 실패를 재현했다. Debug의 클로저 4건은 `invalid child` 단언으로 컴파일이 중단됐다. 나머지 436건의 힙 측정에서 조합마다 `call_temporary_sibling`의 중복 반납이 한 건씩 발생했다. 해당 프로그램에서는 `sweep` 앞에 임시 보호가 없었고 출력은 `D17S0C1D17E0`이었다.

### 1단계 · 수거 대기열과 참조 수 보호

대상은 [DVM 내장 함수](../dvm/dvm_ffi.c), [큐와 객체 관련 선언](../dvm/include/dvm.h), [힙 할당과 반납](../dvm/dvm_memory.c), [수거 루프](../test/lib/refcnt.dum)다.

- [x] `cv_incref`가 큐 끝만 직접 확인하는 코드를 제거한다. 할당별로 임시 등록, 수거 대기, 수거 진행 상태를 관리하고, 다시 보유하면 위치와 관계없이 기존 예약을 취소한다. 빈 큐와 원형 큐의 경계를 처리하며 살아 있는 다른 후보의 순서를 유지한다.
- [x] `cv_reg_deadmem`은 보호되지 않은 임시 객체만 한 번 등록한다. `cv_deadmem`은 할당이 여전히 유효한지 먼저 검사하고 참조 수가 0인 후보만 꺼낸다. 반납 시 임시 목록과 예약 정보를 지워 같은 주소의 새 객체에 이전 예약이 적용되지 않게 한다.
- [x] `clearmem()` 내부의 `deadmem()` 결과 대입, `setref`, `delete`, 슬롯 초기화를 함께 검증한다. 수거 루프의 임시 보유와 일반 코드의 재취득을 구분한다. 소멸자에서 다시 수거를 요청해도 지금 소멸 중인 객체를 꺼내지 않는다.
- [x] 객체 헤더 상위 16비트의 0에서 감소하거나 65,535에서 증가하려 하면 갱신 전에 VM 오류를 보고한다. 하위 16비트의 가상 함수 테이블 정보는 보존한다. 큐 용량을 넘을 때는 항목을 유실하지 않도록 확장하거나 명시적인 오류를 낸다.

**검증** 빈 큐, 가운데 항목 재취득, 수거 전 `0 → 1 → 0`, 큐 순환, 주소 재사용, 중첩 수거를 단위 검사한다. 참조 수 경계의 의도적인 오류는 정상 수명 샘플과 분리한다. 다음 단계의 보호 코드 없이 큐만 고친 상태에서 임시 인자 문제가 해결됐다고 판정하지 않는다.

### 2단계 · 대입, 호출 인자와 반환값의 수명

대상은 [AstLowerer.cpp](../dumlet/backend/lowering/AstLowerer.cpp)의 `Body::expression`, 인자 평가와 호출·반환 처리, [LocalResolver.cpp](../dumlet/LocalResolver.cpp)의 매개변수 참조 관리다.

- [x] 대입 대상을 한 번 계산하고 수신 객체와 인덱스를 보존한다. 오른쪽 식을 평가하고 변환한 뒤 새 값을 보유한다. 그 시점에 슬롯에 있는 값을 읽어 두고 새 값을 저장한 다음 이전 값을 반납한다. 오른쪽 식이 같은 슬롯을 변경한 경우도 검사한다.
- [x] 먼저 계산한 인자와 수신 객체를 뒤의 인자 평가 중에 보호한다. 호출된 함수가 객체 매개변수를 보유할 때 보호를 넘겨 이중 증가를 막는다. `this`처럼 빌려 쓰는 값은 사용이 끝날 때까지 보호한다. 구현안은 VM에 임시 보호 횟수를 따로 두고 1단계의 수거 판정에 포함하는 방식이다.
- [x] 반환할 객체를 지역 변수 정리 전에 보호한다. 호출자가 저장하거나 다음 인자로 넘기거나 반환값을 버릴 때 보호를 해제한다. 중첩 호출, 생성자, 연산자 함수, 조건식에서 선택된 경로에도 같은 규칙을 적용한다.
- [x] 최적화 뒤에도 참조 연산이 함수 호출과 저장을 건너 재배치되지 않는지 확인한다. 새 내부 함수가 필요하면 기존 FFI 번호를 유지하고 컴파일러와 DVM의 버전 호환성을 검증한다.

**검증** `consume(new Cell(17), sweep())`에서 `sweep()`이 수거해도 호출이 끝난 뒤에만 `D17`이 한 번 출력돼야 한다. `item = echo(item)`의 함수 안에서는 참조 수가 2, `item = item.identity()`에서는 1이어야 한다. 4절의 2단계 대상 5건이 모두 통과해야 한다.

### 3단계 · 분기와 함수 종료 시 참조 정리

[Scope.cpp](../dumlet/Scope.cpp)와 [LocalResolver.cpp](../dumlet/LocalResolver.cpp)에서 분기가 실제로 빠져나가는 범위를 구한다. [Stmt.h](../dumlet/Stmt.h)의 구문 노드에 정리 정보를 남기고 [Body::loop](../dumlet/backend/lowering/AstLowerer.cpp)의 분기 목적지에 맞춰 실행한다.

| 경로 | 정리 규칙 |
| --- | --- |
| `for`의 조건이 처음부터 거짓이거나 반복 후 거짓 | 공통 종료 블록 `done`에서 초기화 변수를 한 번 반납한다. |
| `for`의 `continue` | 본문에서 벗어나는 범위만 정리하고 `step`으로 간다. 초기화 변수는 유지한다. |
| `while`·`do`의 `continue` | 현재 반복의 지역 변수를 정리하고 다음 조건 검사로 간다. |
| 루프의 `break` | 본문을 정리한 뒤 공통 종료 블록으로 간다. `for` 초기화 변수는 그 블록에서만 반납한다. |
| `switch`의 `break` | 해당 `switch`에서 벗어나는 범위만 정리한다. 바깥 루프의 지역 변수는 유지한다. |
| `return` | 반환값을 확보하고 실제로 벗어나는 모든 범위를 정리한다. 공통 종료 블록을 거치지 않는 경로에서는 초기화 변수도 직접 반납한다. |

- [x] 반복마다 재사용하는 참조 슬롯은 정리 후 `null`로 비운다. 같은 변수의 정리가 분기와 정상 종료 양쪽에서 실행되지 않게 한다.
- [x] `main`의 명시적 반환, 중첩된 조기 반환, `void main()` 자연 종료 모두 마지막 지역 변수 정리 뒤에 자동 `clearmem()`을 실행한다.

**검증** 4절의 3단계 대상 6건과 기존 [루프 중단](../test/backend/arc/flow/for_init_break.dum), [루프에서 반환](../test/backend/arc/flow/for_init_return.dum)을 함께 실행한다. 중첩 루프 안의 `switch`, `switch` 안에서 바깥 루프로 이어지는 `continue`, `main`의 조기 반환을 추가한다.

### 4단계 · 참조 배열의 원소 해제

- [x] [배열 생성과 초기화](../dumlet/backend/lowering/AstLowerer.cpp)에서 참조 원소 여부와 전체 슬롯 수를 구한다. 현행 배열은 원소당 4바이트를 사용하며 수거 시 정적 타입을 잃을 수 있다. DVM이 할당별로 이 정보를 보관해 기존 인덱싱과 배열 주소를 유지하는 방식을 우선 검증한다.
- [x] 초기화 목록과 원소 대입에서 각 참조를 보유한다. 배열의 최종 반납 직전에 유효한 슬롯을 비우고 슬롯마다 한 번씩 참조를 줄인다. 같은 객체가 여러 칸에 있어도 주소로 중복을 제거하지 않는다. 기본 타입 배열은 건너뛴다.
- [x] 명시적 삭제와 자동 수거가 한 블록을 중복 정리하지 않도록 하고, 배열이 반납될 때 할당 정보도 함께 지운다. 계측용 DVM과 일반 DVM에 동일한 경로를 적용한다.

**검증** 빈 슬롯과 중복 참조가 있는 배열은 3개 블록 모두 반납한다. 외부에 별칭이 있는 원소는 배열 반납 뒤 참조 수가 1이며 별칭이 사라진 후 한 번만 소멸한다. 다차원 배열, 초기화 목록, 기본 타입 배열, 원소 교체도 검사한다.

### 5단계 · 클로저 반환식과 캡처 필드

- [x] [ClosureResolver.cpp](../dumlet/ClosureResolver.cpp)의 `ReplaceChild`에서 반환식 자식을 교체할 때 [ReturnNode::SetExpr](../dumlet/Stmt.h)를 사용한다. `this` 캡처를 ARC 양쪽에서 먼저 검증해 변환 오류와 해제 오류를 구분한다.
- [x] [LocalResolver.cpp](../dumlet/LocalResolver.cpp)에서 캡처 필드를 확정한 뒤 소멸자의 참조 정리를 생성한다. 생성자가 보유한 각 참조 필드를 정확히 한 번 반납하고 일반 클래스에 이미 생성한 정리와 겹치지 않게 한다.

**검증** Debug와 Release, ARC 켬·끔에서 `this`를 캡처한 함수의 반환값은 12다. ARC를 켰을 때는 4절의 두 출력과 힙 반납까지 일치해야 한다. 한 객체를 공유하는 두 클로저를 서로 다른 시점에 해제하는 사례를 추가한다.

## 4. 실패 샘플별 완료 판정

아래 15개는 동일 원인이 겹칠 수 있는 재현 사례다. 단계는 해당 샘플이 통과해야 하는 시점이다. 2단계는 1단계의 수거 대기열 수정에 의존한다. 기대 출력은 각 `.dum` 파일의 `>>> … <<<`를 기준으로 한다.

| 단계 | 재현 샘플 | 확인할 동작 | 기대 출력 |
| --- | --- | --- | --- |
| 2 | [call_temporary_sibling](../test/backend/arc/calls/call_temporary_sibling.dum) | 다음 인자 평가 중 앞선 임시 객체 보호 | `S0C1D17E0` |
| 2 | [call_return_choose](../test/backend/arc/calls/call_return_choose.dum) | 선택한 객체를 호출자가 놓을 때까지 보존 | `D2M0D1S0D1M0D2E0` |
| 2 | [rhs_reads_old](../test/backend/arc/basics/rhs_reads_old.dum) | 오른쪽 식에서 전역 변수의 기존 참조 유지 | `R1I5C2S9` |
| 2 | [call_parameter_reassign](../test/backend/arc/calls/call_parameter_reassign.dum) | 호출 중 원본과 매개변수가 함께 보유 | `P2R1D16` |
| 2 | [call_receiver_reassign](../test/backend/arc/calls/call_receiver_reassign.dum) | 메서드의 수신 객체를 호출 중 유지 | `P1R1D15` |
| 3 | [for_zero_trip](../test/backend/arc/flow/for_zero_trip.dum) | 본문이 실행되지 않아도 초기화 변수 반납 | `D6Z0` |
| 3 | [for_init_alias](../test/backend/arc/flow/for_init_alias.dum) | 루프 정상 종료 후 외부 참조만 유지 | `V6R2V6R2R1D6` |
| 3 | [for_init_continue](../test/backend/arc/flow/for_init_continue.dum) | 다음 반복까지 초기화 변수 유지 | `R2R2V9R1D9` |
| 3 | [while_continue_alias](../test/backend/arc/flow/while_continue_alias.dum) | 반복 지역 변수의 중복 감소 방지 | `R2R2R2V4R1D4` |
| 3 | [switch_in_loop](../test/backend/arc/flow/switch_in_loop.dum) | 바깥 루프의 지역 변수 유지 | `R3R2R1D2` |
| 3 | [main_fallthrough](../test/backend/arc/basics/main_fallthrough.dum) | 지역 변수 정리 후 자동 수거 | `A1D8` |
| 4 | [array_element_cleanup](../test/backend/arc/owners/array_element_cleanup.dum) | 비어 있지 않은 슬롯마다 참조 반납 | `R2D3D3` |
| 4 | [array_surviving_alias](../test/backend/arc/owners/array_surviving_alias.dum) | 외부 참조를 놓은 뒤에만 원소 소멸 | `R2R1D0V1D1` |
| 5 | [call_closure_local](../test/backend/arc/calls/call_closure_local.dum) | 지역 캡처 객체 반납 | `V11D11E0` |
| 5 | [call_closure_receiver](../test/backend/arc/calls/call_closure_receiver.dum) | 반환식의 수신 객체 참조와 소멸 순서 | `V12D12E0` |

## 5. 단계별 회귀 관리

- [x] 각 변경 후 x64 Debug에서 관련 그룹을 먼저 검사한다. 2단계부터 기존 55개를 전부 실행해 `matrix.json`의 실패 **이름**을 비교한다. 2단계 종료 시 최대 10개, 3단계 최대 4개, 4단계 최대 2개, 5단계 0개가 남아야 한다. 이미 통과한 사례가 다시 실패하면 총수가 줄어도 해당 단계를 완료하지 않는다.
- [x] 추가한 정상 수명 샘플도 8개 조합에서 모두 검사한다. 기존 기대 출력, 15초 컴파일 제한, 힙 검사 기준은 유지한다. 실패를 건너뛰거나 `--candidate`로 만든 실험용 실행 파일의 결과를 정식 결과에 포함하지 않는다.
- [x] [반복 할당 테스트](../test/backend/arc/basics/heap_reuse.dum)에서 `alloc = free = 1024`, `peak = 1`을 유지한다. [공유 객체](../test/backend/arc/owners/shared_parents.dum), [명시적으로 끊은 순환](../test/backend/arc/owners/cycle_pair.dum), [자기 대입](../test/backend/arc/basics/self_assign_single.dum)도 계속 통과해야 한다.
- [x] 새 VM 보조 자료구조의 할당과 해제는 별도로 검사한다. VM 힙 계수기는 호스트의 메모리 누수를 측정하지 않으므로 동일 프로세스에서 VM을 초기화하고 종료하는 검사를 추가한다.

## 6. 실행 순서와 최종 완료 조건

저장소 루트에서 `dumlet.sln` 네 구성을 빌드한다. [검사 도구 사용법](../test/backend/arc/README.md)에 따라 DVM 변경 때마다 각 아키텍처의 Visual Studio 개발자 명령 프롬프트에서 계측용 실행 파일도 다시 만든다.

```bat
rem x64
test\backend\arc\build_probe.cmd x64Debug
test\backend\arc\build_probe.cmd x64Release
rem x86
test\backend\arc\build_probe.cmd Win32Debug
test\backend\arc\build_probe.cmd Win32Release
```

다음은 수정 후 검사 예시다. 수정 전과 각 단계에서 `--out`에 서로 다른 새 폴더를 지정한다.

```powershell
python test/backend/arc/run.py --bin x64Debug --groups basics calls --probe --out test/tmp/arc-focus
python test/backend/arc/run.py --bin x64Debug x64Release Win32Debug Win32Release --modes default 2-linear --probe --out test/tmp/arc-final
python test/backend/arc/conditions.py --bin x64Debug x64Release Win32Debug Win32Release --out test/tmp/arc-syntax
```

- [x] 1절의 수명·힙·문법 기준을 전부 충족하고, 추가한 사례 및 VM 단위 검사를 통과한다. `matrix.json`, `summary.json`, 사례별 `result.json`과 `heap.json`으로 누락 여부까지 확인한다.
- [x] [백엔드 전체 차등 검사](../test/backend/README.md)의 절차에 따라 수정 전 `compare.py`와 프런트엔드 스냅숏을 보존하고 수정 후 `suite.py`로 네 구성을 비교한다. 문법, 연산자, 호출 규약, 디버거, 기존 `refcnt` 및 수동 해제 사례에 예상하지 않은 차이가 없어야 한다.
- [x] [프로젝트 README](../README.md)와 [ARC 테스트 안내](../test/backend/arc/README.md)의 알려진 문제를 실제 통과 결과에 맞춰 갱신한다. 수정 커밋과 구성별 검사 건수, 힙 계측 결과를 이 문서에 기록한다.
- [x] 전체 통과 이후 ARC 검사를 [백엔드 검사](../test/backend/suite.py)에 연결한다. 수명 검사 실패나 계측 결과 누락이 성공으로 처리되지 않는지 확인한다.

## 7. 구현과 검증 기록

### 수명 관리

- 고정 힙의 각 블록에 별도 상태를 연결했다. 임시 목록과 수거 대기열은 블록별 링크를 사용하므로 각 블록은 한 목록에만 들어가며 최대 길이는 힙 블록 수로 제한된다. 재취득과 반납은 해당 블록만 목록에서 제거한다. 수거 대상으로 전달된 상태와 소멸 중인 상태를 구분해 중첩 수거를 처리한다.
- 새 내장 함수는 `arc_pin`(10), `arc_unpin`(11), `arc_array`(12), `arc_delete`(13)다. 기존 번호와 객체 헤더는 유지했다. `-r`로 만든 파일은 `!arc_v2`로 시작한다. 수정 전 DVM 네 개 모두 이 파일을 실행 전에 종료 코드 1로 거부했고, 새 DVM에서는 기존 형식의 `heap_reuse`도 실행됐다.
- 인자 계산 중 임시 보호를 사용하며 값 매개변수는 함수 진입 직후 보유한다. 그 사이에는 수거 호출이 없다. 빌린 수신 객체는 호출이 끝날 때까지 보호한다. 반환값은 지역 정리 동안 보호하며 호출자가 이후 인자를 계산하면 다시 보호한다. 대입할 때는 우변을 확보한 뒤 그 시점의 슬롯을 읽고 저장 후 이전 값을 놓는다.
- `delete`는 대상 슬롯을 한 번만 계산해 비운다. 공유 소유자가 있으면 그 슬롯의 참조만 놓는다. 배열에는 참조 원소 수를 등록하며 초기화 목록과 배열 반납 시 같은 객체도 슬롯별로 처리한다. 직접 `setref`·`decref`를 호출하는 지역 변수에는 자동 정리가 맡은 참조를 별도로 기록한다.
- `for` 초기화 변수는 공통 종료 블록 또는 직접 반환 경로에서 정리한다. 클로저는 캡처가 확정된 뒤 소멸자를 처리한다. 캡처한 기본 타입을 담는 객체도 정리하며 함수 외부에서 보이는 매개변수 타입은 유지한다.

### 중간 검사

VS 2022 v143으로 빌드했다. 각 단계의 x64 Debug 기본 모드에서 기존 55건 중 통과 수는 다음과 같다. 기존 통과 사례의 회귀는 없었다.

| 단계 | 기존 통과 | 남은 기존 실패 | 기록 |
| --- | ---: | --- | --- |
| 수정 전 | 40 | 4절의 15건 | `test/tmp/arc-pre-x64Debug` |
| 2 | 45 | 분기·종료 6, 배열 2, 클로저 2 | `test/tmp/arc-stage2` |
| 3 | 51 | 배열 2, 클로저 2 | `test/tmp/arc-stage3` |
| 4 | 53 | 클로저 2 | `test/tmp/arc-stage4` |
| 5 | 55 | 없음 | `test/tmp/arc-stage5` |

새로 추가한 검사 중 다차원 배열 크기의 지역 변수를 해석하지 못하는 오류도 4단계에서 수정했다. 임시 인자 사례의 추적 결과는 `S0C1D17E0`이며, 할당 순번 1에 대해 수거 전달·삭제·반납이 한 번씩 기록됐다.

### 정식 빌드 검사

구성별 수명 검사는 기본과 `2-linear` 두 모드를 합산했다. 문법 검사는 ARC를 켠 경우와 끈 경우의 합계다.

| 구성 | 기존 수명 | 추가 수명 | VM 할당 / 반납 | 미반납 / 잘못된 반납 | 대입 문법 |
| --- | ---: | ---: | ---: | ---: | ---: |
| x64 Debug | 110/110 | 34/34 | 2,482 / 2,482 | 0 / 0 | 36/36 |
| x64 Release | 110/110 | 34/34 | 2,482 / 2,482 | 0 / 0 | 36/36 |
| Win32 Debug | 110/110 | 34/34 | 2,482 / 2,482 | 0 / 0 | 36/36 |
| Win32 Release | 110/110 | 34/34 | 2,482 / 2,482 | 0 / 0 | 36/36 |
| 합계 | 440/440 | 136/136 | 9,928 / 9,928 | 0 / 0 | 144/144 |

- `test/tmp/arc-final`의 `matrix.json`, 8개 `summary.json`, 576개 사례의 `result.json`, `heap.json` 및 IR을 대조했다. 시간 초과와 누락은 없었다. 모든 조합에서 `heap_reuse`는 할당과 반납 각 1,024회, 최대 동시 사용량 1을 기록했다.
- `test/tmp/arc-syntax`의 결과는 수정 전과 동일하다. 각 구성에서 ARC 설정마다 3건 실행, 15건 구문 오류로 오류 종류와 위치도 유지됐다.
- 네 계측기에서 `--self-test`가 통과했다. 각 검사에서 같은 프로세스 내 VM 초기화와 종료를 32회 반복했고, Debug에서는 CRT 힙 차이가 없었다. [검사 도구 테스트](../test/backend/runner_test.py) 10건은 누락된 힙 보고서, 잘못된 반납과 출력 실패를 포함해 통과했다.

### 백엔드 차등 검사 결과

`test/tmp/arc-full/<구성>`에 [suite.py](../test/backend/suite.py)의 결과를 저장했다. 네 구성 모두 종료 코드 0이며 아래 수치는 구성 하나당 결과다.

- 토큰과 AST 스냅숏 각각 159개에서 변경 0건, 프런트엔드 42건과 문법 189건 통과. 연산자는 9개 모드에서 각각 22건 통과했다. 디버거와 옵션 검사, ARC를 끈 `this` 캡처 출력 `V12E0`도 확인했다.
- 기존 입력 159개 × 9개 모드, 총 1,431건에서 예상 밖의 차이와 누락은 0건이다. 호출 규약 및 생성 입력 20개 × 9개 모드의 180건도 모두 통과했다. 이 집계에는 별도로 실행한 위의 수명·힙 검사 수를 더하지 않았다.
- 기존 입력의 기대 출력 기준으로는 모드마다 수정 전 150건에서 151건으로 통과 수가 늘었다. [refcnt_08](../test/refcnt_08.dum)의 배열 원소가 순서대로 소멸해 빈 출력이 `01234`로 바뀌었다. 이 변경만 기준과의 의도된 차이로 분류했다.
- 수정 전과 같은 8건은 `failed`에 유지했다. 컴파일 단계의 `error_03`, `lib_list_01`, `return_01`, 출력 불일치인 `lib_engine_01`, `lib_list_05`, `new_01`, `new_02`, 기대값이 없는 `test_fail_test`다.
