# 02. 의미 분석을 거친 AST에서 타입이 있는 IR 생성하기

[전체 계획](../2026-12-12_Dumlet_C++_백엔드_개발계획_completed.md) · [이전 단계](2026-12-12_01_타입이_있는_중간_표현과_제어_흐름_그래프_completed.md) · [다음 단계](2026-12-12_03_QBE_비교_출력기와_컴파일_경로_선택_completed.md)

이 단계의 목표는 의미 분석을 통과한 프로그램을 C++17의 `Module`로 옮기고, 실행 순서와 메모리 접근을 IR만으로 검사할 수 있게 만드는 것이다. 다음 단계에서 같은 모듈을 QBE로 출력할 수 있도록 변환기와 출력기를 분리한다.

## 1. 입력과 출력의 경계

- [현재 컴파일 순서](../../dumlet/main.cpp#L54)를 유지한다. `GenericsInstantiator::Instantiate()`, `CreateGlobalVarInitFunc(init_once)`, `Sema::Analyze()`가 모두 성공한 뒤에만 `AstLowerer`를 호출한다.
- [Sema](../../dumlet/Sema.cpp#L110)가 변수와 캡처, 타입, 호출 대상, 암시적 변환을 결정한다. 변환기는 [구체화된 선언](../../dumlet/Generics.cpp)과 삽입된 노드를 사용한다. 제네릭 원형을 다시 순회하거나 오버로드를 다시 찾지 않는다.
- `dumlet/backend/lowering/`에 `AstLowerer`를 두고 `dumlet/backend/ir/`의 `IRBuilder`를 통해 `Module → Function → BasicBlock → Instruction`을 만든다. QBE 문자열 생성, `.ssa` 재파싱, DVM 레지스터 배정은 여기서 수행하지 않는다.
- 변환 중에만 AST 포인터를 조회 키로 사용한다. 모듈에는 `SymbolId`, 함수 내부에는 `SlotId`, `ValueId`, `BlockId`를 남긴다. 모듈이 심벌 이름과 타입 정보를 소유한다.
- 미해결 타입, 호출 대상 누락, 지원하지 않는 노드가 발견되면 가장 가까운 원본 `SourceSpan`과 노드 종류를 진단한다. 실패한 모듈은 폐기하고 다음 단계로 넘기지 않는다.

## 2. 모듈과 함수 구성

1. [현재 생성기](https://github.com/seaeast2/dumlet/blob/d704aa6cea6f42f5ed52cfc51512b6b7b6087deb/dumlet/QBEIRGen.cpp#L152)의 파일 방문 순서를 기준으로 전역 변수, 함수, 메서드, 외부 함수와 합성 심벌을 먼저 등록한다. 역순 순회가 필요한 경우 별도 뷰를 사용해 `imported_files()`의 순서를 유지한다. 모든 심벌이 준비된 뒤 본문을 채우면 전방 참조와 상호 재귀를 처리할 수 있다.
2. 구체화한 함수의 `GetMangledName()`, 메서드의 `GetMethodName()`과 시그니처를 보존한다. 본문 없는 외부 함수는 선언만 등록한다. 생성자, 소멸자, 가상 호출용 보조 함수도 각각 고유한 심벌을 받는다.
3. [전역 초기화](../../dumlet/ASTContext.cpp#L697)에서 생성한 `__global_var_init` 호출과 `-init_once` 조건문을 그대로 변환한다. 정적 초기값, 문자열 상수, 가상 함수표는 `DataObject`로 만들고 다른 심벌을 가리키는 항목에는 재배치 정보를 둔다. 동적 초기화를 중복 생성하지 않는다.
4. 각 함수의 시작 블록에서 매개변수와 지역 변수에 슬롯을 배정한다. 가려진 동명 변수는 선언별로 구분한다. [기존 슬롯 초기화](https://github.com/seaeast2/dumlet/blob/d704aa6cea6f42f5ed52cfc51512b6b7b6087deb/dumlet/QBEIRGen.cpp#L270)와 같이 지역 슬롯을 0으로 초기화하고, 매개변수 슬롯에는 전달받은 값을 쓴다. 실제 초기화 식은 [블록에서 분리된 실행문](../../dumlet/frontend/ParseStmt.cpp) 위치에서 처리한다.

| 원본 타입 | `ValueType` | 변환 규칙 |
| --- | --- | --- |
| `void` | `Void` | 반환값이 없는 호출에는 결과 `ValueId`를 만들지 않는다. |
| `int`, enum, `bool` | `I32` | enum 상수는 확정된 정수값을 쓴다. 비교와 논리 연산의 결과는 0 또는 1로 정규화한다. |
| `float` | `F32` | 실수 연산과 비교를 구분하고 [타입 검사기](../../dumlet/TypeChecker.cpp)가 삽입한 캐스트를 유지한다. |
| 문자열, 객체, 배열, 인터페이스, 클로저 | `Ptr` | DVM 메모리 안의 32비트 오프셋이다. 널은 0이며 호스트 포인터 크기와 무관하다. |

## 3. 식과 저장 위치

`AstLowerer`의 내부 연산을 값 계산, 저장 위치 계산, 조건 분기의 세 가지로 나눈다. [현재 대입 처리](https://github.com/seaeast2/dumlet/blob/d704aa6cea6f42f5ed52cfc51512b6b7b6087deb/dumlet/QBEIRGen.cpp#L464)가 문자열 끝의 타입 문자를 읽고 제거하는 부분을 이 경계에서 대체한다.

- `LowerPlace(expr)`는 슬롯 또는 계산한 주소와 저장할 값의 타입을 반환한다. 슬롯은 `LoadSlot`과 `StoreSlot`을 사용하고 실제 주소가 필요할 때만 `AddressOfSlot`을 만든다. 전역, 필드, 배열 원소는 `PtrAdd`로 구한 주소에 `Load`와 `Store`를 적용한다.
- `LowerValue(expr)`는 한 번만 정의되는 임시값을 반환한다. 포인터를 담은 슬롯의 주소와 그 안에 저장된 참조값을 구분한다. 가변 지역과 분기 합류 결과는 슬롯에 둔다. 07단계에서 승격 가능한 슬롯을 SSA로 바꾼다.
- 이항식은 왼쪽 값을 읽은 다음 오른쪽을 평가한다. 대입은 좌변 위치를 한 번 구한다. 복합 대입은 그 위치의 기존 값을 읽고 우변을 계산해 같은 위치에 저장한다. 후위 증감은 저장 직전의 원래 값을 반환한다. `a[i++] += f()`에서 `i++`와 `f()`는 각각 한 번 실행돼야 한다.
- [호출부](https://github.com/seaeast2/dumlet/blob/d704aa6cea6f42f5ed52cfc51512b6b7b6087deb/dumlet/QBEIRGen.cpp#L858)는 인자 식을 순서대로 방문하지만 [EmitFuncCall](https://github.com/seaeast2/dumlet/blob/d704aa6cea6f42f5ed52cfc51512b6b7b6087deb/dumlet/QBEIRGen.cpp#L2208)은 일부 주소의 값을 나중에 읽는다. `f(i, i++)`처럼 관찰 가능한 차이가 생긴다. 기존 출력을 먼저 기록하고, 호환 경로에서는 주소 계산과 최종 읽기의 시점을 각각 보존한다.

기존 x64 Debug 도구로 아래 두 경우를 확인했다. 두 번째 경우에는 첫 인자의 주소를 구한 뒤 두 번째 인자가 `i`를 증가시키고, 그 후에야 첫 인자의 값을 읽는다. 이 순서를 IR의 명시적인 읽기·쓰기로 표현한다. 이후 SSA 승격과 상수 전파를 켠 상태에서도 같은 결과를 검사한다.

| 각각 `i = 3`에서 시작 | 확인한 결과 |
| --- | --- |
| `int b = i++` | `b = 3`, `i = 4` |
| 인자 두 개를 순서대로 출력하는 `pair(i, i++)` | 첫 인자 4, 두 번째 인자 3 |

## 4. 제어 흐름과 합류

- `LowerCond(expr, yes, no)`는 [기존 단락 평가](https://github.com/seaeast2/dumlet/blob/d704aa6cea6f42f5ed52cfc51512b6b7b6087deb/dumlet/QBEIRGen.cpp#L2061)처럼 `&&`의 왼쪽이 참이거나 `||`의 왼쪽이 거짓일 때만 오른쪽 블록으로 간다. `!`은 두 목적지를 교환한다. 값이 필요한 논리식과 삼항식은 선택된 경로에서만 결과 슬롯을 쓰고 합류점에서 읽는다.
- `if`의 각 갈래가 이미 종료됐다면 합류점으로 점프를 덧붙이지 않는다. 도달 가능한 블록은 정확히 한 개의 `Jump`, `Branch`, `Return`으로 끝낸다. 암시적 반환은 반환값이 필요 없는 정상 종료 경로에만 둔다. 반환값이 필요한 함수에서 끝에 도달할 수 있다면 함수 위치에 진단을 남긴다.
- [반복문](https://github.com/seaeast2/dumlet/blob/d704aa6cea6f42f5ed52cfc51512b6b7b6087deb/dumlet/QBEIRGen.cpp#L1728)은 종료 대상과 반복 재개 대상을 별도 스택으로 관리한다. `for`의 `continue`는 갱신 블록, `while`과 `do while`은 조건 블록으로 이동한다. 조건 없는 `for`는 본문으로 직접 이동한다.
- [switch](https://github.com/seaeast2/dumlet/blob/d704aa6cea6f42f5ed52cfc51512b6b7b6087deb/dumlet/QBEIRGen.cpp#L1546)의 피연산자는 한 번 평가한다. 연속 레이블은 같은 본문으로 보내고, 일치하지 않으면 `default`나 종료 블록으로 보낸다. 별도 저장된 `default`를 원문 순서에 끼워 넣어 다음 그룹으로 이어지는 실행을 보존한다. `switch`는 `break` 대상만 추가한다.

### 예시

`int pick(bool ok, int[] a, int i) { return ok && i >= 0 ? a[i] : fallback(); }`를 다음과 같이 변환한다. 매개변수 저장은 생략했고, `sResult`는 두 경로가 공유하는 `I32` 슬롯이다. 표기는 설명용이며 별도 입력 문법을 만들지 않는다.

```text
entry
  v0 = LoadSlot I32 sOk
  Branch v0 check miss
check
  v1 = LoadSlot I32 sI
  v2 = Compare(ge) I32 v1 0
  Branch v2 hit miss
hit
  v3 = LoadSlot Ptr sA
  v4 = Mul I32 v1 4
  v5 = PtrAdd v3 v4
  v6 = Load I32 v5
  StoreSlot sResult v6
  Jump join
miss
  v7 = Call I32 fallback()
  StoreSlot sResult v7
  Jump join
join
  v8 = LoadSlot I32 sResult
  Return v8
```

`ok`가 거짓이면 인덱스와 배열을 읽지 않는다. `hit`은 반드시 `check`를 거치므로 `v1`을 다시 쓸 수 있다. 합류점의 모든 진입 경로는 `sResult`를 먼저 쓴다. 이 예시의 상한 검사는 원본에도 없으므로 새로 추가하지 않는다.

## 5. 객체, 배열, 호출과 수명

- **배열**은 [ArrayRefNode](https://github.com/seaeast2/dumlet/blob/d704aa6cea6f42f5ed52cfc51512b6b7b6087deb/dumlet/QBEIRGen.cpp#L934)의 `GetStep(dimension) × 4`를 바이트 간격으로 사용한다. 중간 차원에서는 주소만 계산하고 마지막 차원에서 원소 타입에 맞게 읽거나 쓴다. [중첩 초기화](https://github.com/seaeast2/dumlet/blob/d704aa6cea6f42f5ed52cfc51512b6b7b6087deb/dumlet/QBEIRGen.cpp#L2274)도 같은 간격을 써서 연속 메모리에 순서대로 저장한다. 동적 길이 식의 평가 횟수를 검사한다.
- **클래스**는 [객체 생성](https://github.com/seaeast2/dumlet/blob/d704aa6cea6f42f5ed52cfc51512b6b7b6087deb/dumlet/QBEIRGen.cpp#L1193)의 할당 크기와 가상 함수표 개수, 테이블 주소 저장, 생성자 호출 순서를 따른다. 상속된 필드의 위치는 `GetFieldOffset()`을 쓴다. [BuildVTableInfo](https://github.com/seaeast2/dumlet/blob/d704aa6cea6f42f5ed52cfc51512b6b7b6087deb/dumlet/QBEIRGen.cpp#L2121)가 선언에 추가하던 정보를 모듈별 표에 한 번만 계산한다.
- **호출**은 일반 함수와 생성자에 `Call`, 가상 메서드와 인터페이스에 `CallIndirect`를 사용한다. 수신자를 한 번 계산하고 메서드 인덱스로 가상 함수표의 슬롯을 찾는다. 간접 호출에는 대상 값과 시그니처를 함께 기록한다. 슬롯 주소와 실제 함수 주소를 구분해 중복 역참조를 막는다. 암시적 `this`와 [인터페이스 thunk의 수신자 보정](https://github.com/seaeast2/dumlet/blob/d704aa6cea6f42f5ed52cfc51512b6b7b6087deb/dumlet/QBEIRGen.cpp#L2319)을 보존한다. 실제 호출 규약과 디버그 파일 출력은 05단계에서 검증한다.
- **클로저**는 [LocalResolver](../../dumlet/LocalResolver.cpp#L985)와 [ClosureResolver](../../dumlet/ClosureResolver.cpp)가 만든 객체 생성식 `GetNewClosureExpr()`과 캡처 필드를 사용한다. 공유되는 가변 캡처의 박싱 객체를 복제하지 않는다. 중첩 클로저가 변경한 값을 다른 호출에서 관찰할 수 있어야 한다.
- **ARC**는 `-r`과 `DoArc()` 조건을 따른다. 현재 대입 순서인 기존 참조 감소, 우변 평가, 새 참조 증가, 저장을 유지한다. 자기 대입과 같은 객체를 가리키는 두 변수의 수명 문제는 별도 회귀 사례로 기록한다. 참조 수 갱신과 할당, 해제, 외부 호출에는 부작용을 표시한다.
- **종료 처리**는 [delete](https://github.com/seaeast2/dumlet/blob/d704aa6cea6f42f5ed52cfc51512b6b7b6087deb/dumlet/QBEIRGen.cpp#L1306)의 소멸자 호출, `vmfree`, 후처리 순서와 [return](https://github.com/seaeast2/dumlet/blob/d704aa6cea6f42f5ed52cfc51512b6b7b6087deb/dumlet/QBEIRGen.cpp#L1814)의 반환값 계산, 후처리, 반환 순서를 구분한다. 정상 종료는 블록의 `GetFinalizeActions()`를, 조기 종료는 해당 제어문의 목록을 한 번만 실행한다. 이미 생성된 널 대입과 참조 감소를 덧붙이지 않는다.

## 6. 위치 정보와 검증

각 명령에 [SourceSpan](../../dumlet/frontend/SourceManager.h)을 연결하고 `DebugInfo`에 파일, 함수, 매개변수와 슬롯의 원래 이름·범위를 보관한다. 현재 `SourceSpan`은 `SourceFile*`과 UTF-8 바이트 범위 `[begin, end)`를 담는다. 세션보다 오래 보관할 경우 파일 ID와 범위를 복사하고, 세션 해제 후 원본 포인터를 따라가지 않는다.

합성 명령은 원인이 된 식이나 제어문의 위치를 이어받는다. [현재 디버그 출력](https://github.com/seaeast2/dumlet/blob/d704aa6cea6f42f5ed52cfc51512b6b7b6087deb/dumlet/QBEIRGen.cpp#L2602)의 같은 행 생략은 출력 단계에서만 적용한다. IR에 남은 위치로 같은 줄의 여러 연산도 구분할 수 있어야 한다.

| 검사할 입력 | 02단계에서 확인할 IR | 다음 단계의 실행 비교값 |
| --- | --- | --- |
| [generics_04.dum](../../test/generics_04.dum), [generics_07.dum](../../test/generics_07.dum) | 구체 타입별 호출 대상, 인터페이스 메서드 순서와 thunk | 각각 `hello0990.000000world02.000000`, `hello10world99` |
| [arr_06.dum](../../test/arr_06.dum), [arr_10.dum](../../test/arr_10.dum) | 다차원 간격, 객체 원소 접근과 삭제 후 널 대입 | 각각 `19`, `99` |
| [class_05.dum](../../test/class_05.dum), [closure_11.dum](../../test/closure_11.dum) | 상속 필드 위치, 두 클로저가 참조하는 동일한 박싱 객체 | 각각 `18`, `world99hello99world100hello100` |
| [refcnt_03.dum](../../test/refcnt_03.dum), [global_var_03.dum](../../test/global_var_03.dum) | ARC 후처리 순서와 최초 실행 조건 | `-r`에서 `hello`, `dl -c`와 `dvm -t`에서 `hello99` 한 번 |
| [debug_01.dum](../../test/debug_01.dum), [switch_02.dum](../../test/switch_02.dum) | 파일별 행·열, 지역 슬롯, 그룹 분기와 종료 경로 | 기존 디버그 위치와 `switch`의 출력 `hello` |

### 완료 기준

1. 매 테스트마다 01단계 검증기가 심벌·슬롯 참조, 피연산자 타입, 임시값 정의와 사용, 분기 대상과 종결 명령을 검사한다. 오류 입력은 위치를 포함해 실패하고 부분 모듈을 출력하지 않는다.
2. 같은 분석 결과를 두 번 변환해 심벌 순서, 가상 함수표 길이, 블록 구조, 소스 위치가 같음을 확인한다. AST에 변환기의 상태를 남기지 않는다.
3. 예시의 두 분기, 호출 인자 읽기 시점, 복합 대입의 단일 평가, 루프 안의 `switch`, 조기 반환 시 ARC 후처리를 자동 검사한다. 지원하는 기능부터 [03단계](2026-12-12_03_QBE_비교_출력기와_컴파일_경로_선택_completed.md)의 실행 비교를 병행한다. 02단계를 마칠 때는 기존 의미 분석을 통과한 입력을 모두 변환하거나 잘못된 반환 타입처럼 더 일찍 진단한 근거가 있어야 한다.
