# Dumlet async/await 개발 계획 — 공통 IR의 Stackless Coroutine과 다중 백엔드

2026-12-24 · **completed** · 비동기 실행과 다중 대상 1차 구현

설계 기준은 `1302fc3`, 구현을 시작한 기준은 `72f3975`다. **[12절의 단계별 구현·검증 기록](#12-진행-기록과-완료-판정)** 에서 현재 지원 범위와 테스트 결과, 보드와 운영체제별 후속 확인 항목을 볼 수 있다. 앞부분은 개발 순서와 설계 근거를 남긴 기록이다.

## 1. 구현자가 먼저 읽을 결정 사항

**공통 IR에서 비동기 함수를 Stackless Coroutine으로 변환한다.** 컴파일러가 중단 지점별 상태, 보존할 값, 재개 코드와 정리 코드를 만든다. 각 런타임이 저장 공간, 실행 순서, 시간과 외부 이벤트를 관리한다. DVM에서 실행 중인 함수는 기존 호출 스택을 사용하고, 미완료 작업을 만나면 재개 함수가 반환한다. 대기 중인 작업은 전용 호출 스택을 점유하지 않는다.

이 결정은 이전 문서의 Stackful 우선 실험과 A/B 선택 단계를 대체한다. WebAssembly, 네이티브 CPU, Vulkan으로 이식할 때 DVM의 레지스터나 호출 규약을 다른 백엔드에 복제할 필요가 없다. 이후 성능을 비교할 때도 같은 언어 규칙과 관찰 가능한 실행 순서를 기준으로 삼는다.

| 구분 | 이번 설계에서 고정하는 것 | 플랫폼마다 정하는 것 |
|---|---|---|
| 언어 | 명시적 `async`와 `await`, 호출 시 예약, 완료 결과, FIFO 순서 | 시간과 이벤트의 공급자 |
| 컴파일러 | 대기 지점 분할, 생존 분석, 상태 번호, 논리 필드, 소유권, 생성·재개·정리 경로 | 주소 공간, 필드 정렬, 호출 규약, 분기와 데이터의 실제 표현 |
| 실행기 | 불투명한 정수 핸들, 대기자 명단, 완료 통지, 한 번만 정리하는 규칙 | DVM 전용 풀, Wasm 선형 메모리, 네이티브 할당기, GPU 버퍼 |
| GPU | 호스트에서 제출한 연산의 완료 대기와 GPU 내부 상태 갱신을 분리 | Vulkan 동기화와 리소스 관리, 제한된 셰이더 코드 생성 |

**구현 범위의 경계**

- 공통 변환에서 작업별 `ESP/EBP/EIP`, 범용·XMM 레지스터 저장, 네이티브 스택 복사, OS 스레드 생성, `dvm_instance` 복제를 도입하지 않는다. 일반 함수 안에서 임의로 호출 체인 전체를 멈추는 `sleep`, `spawn`, 공개 `yield/resume`도 이 문법의 범위 밖이다.
- 기존 동기 프로그램의 문법·진입점·ABI·디버그 형식과 내장 API를 보존한다. 기존 프로그램을 모두 스케줄러에서 실행하도록 바꾸지 않는다.
- 첫 실행 대상은 DVM이다. Wasm과 Native는 공통 변환을 직접 소비하는 별도 코드 생성기다. Vulkan은 CPU에서 작업 완료를 기다리는 기능을 먼저 구현한다. GPU에서 여러 프레임에 걸쳐 실행하는 기능은 제한된 별도 단계로 둔다.
- 스크립트의 `Task`, 루트 실행 단위, GPU의 셰이더 호출을 구분한다. 타이머와 GPU 완료 신호는 대기할 수 있는 작업이지만 실행할 Dumlet 본문이 없다.

### 구현 순서와 완료 범위

| 단계 | 선행 조건 | 산출물과 판정 |
|---|---|---|
| P0 | 현재 작업 트리 | 기존 동작과 재현 환경 기록 |
| P1 → P2 | P0 | 파서, AST, 타입 규칙, 거부 진단 |
| P3 → P4 | P2 | 검증 가능한 비동기 IR, 공통 상태 머신 변환과 단위 검사 |
| P5 | P3의 타입과 5.3절의 연산 계약 | 독립적으로 검사 가능한 단일 스레드 스케줄러와 핸들 저장소 |
| P6 → P7 | P4와 P5 | DVM의 첫 실행, 독립형·내장형 프레임 실행, 가상 시계 |
| P8 → P9 | P7 | 수명·오류·종료 처리, 디버거와 회귀 검사, DVM 1차 완료 |
| W1 → W2 | P4, P5, P7의 공통 테스트 | Wasm 모듈 생성과 호스트 실행 |
| N1 → N2 | P4, P5, P7의 공통 테스트 | 네이티브 CPU 출력과 ARM 메모리 측정 |
| V1 → V2 | P5, P7, Vulkan 호스트 | 검증된 SPIR-V의 완료 대기, Dumlet Compute Shader 출력 |
| G1 | V2와 P4 | GPU 내부에서 프레임마다 재개하는 제한된 상태 머신 |
| E1 → E2 | P9 | 결과 타입과 참조 수명 확장, 메서드·클로저·취소 등 후속 언어 기능 |

구현 요청이 특정 단계만 가리키면 해당 단계와 필요한 선행 작업을 수행한다. 전체 계획을 요청받으면 P0부터 각 대상의 실제 실행 검증까지 이어 간다. 중간 산출물만으로 다음 단계를 완료 처리하지 않는다. 단계마다 변경 파일, 명령, 결과, 남은 제약을 12절에 기록한다.

**후속 작업**은 12절의 검증 기록과 현재 코드를 비교하고 해당 기능의 최소 검사를 재현한 뒤 시작한다.

| 찾아볼 내용 | 본문 | 함께 확인할 항목 |
|---|---|---|
| 언어 동작과 AST | 2–3절 | T01–T05, T11 |
| 공통 변환과 스케줄러 | 4–5절 | T01–T10 |
| DVM과 디버거 | 6–7절 | P9의 디버거 세션, T01–T11 |
| Wasm·네이티브·GPU | 8–9절 | T12–T13과 대상별 미지원 진단 |
| 확장과 재현 | 10–12절 | 테스트 입력, 실행 환경과 검증 결과 |

## 2. 공통 언어 계약과 기준 프로그램

### 2.1 첫 프로그램

```dum
void printf(string format, int value);

async Task<int> attack(int damage) {
    await delay(1000);
    damage += 50;
    await delay(500);
    return damage;
}

async Task main() {
    Task<int> a = attack(100);
    Task<int> b = attack(20);
    int first = await a;
    int second = await b;
    await nextFrame();
    printf("%d", first + second);
}
```

첫 예제의 `delay`와 `nextFrame`은 1차 런타임 내장 함수다. `printf`는 기존처럼 선언한다. 두 번의 `attack` 호출은 본문을 즉시 재귀 실행하지 않고 큐에 등록한다. `await`를 처음 만날 때까지 호출을 지연시키지도 않는다.

| 프레임 | 게임 시각(ms) | 해당 입력을 처리하고 준비 큐가 비었을 때의 상태 | 새 출력 |
|---:|---:|---|---|
| 0 | 0 | 루트가 a, b 순서로 예약한 뒤 a를 기다린다. 두 공격 모두 첫 타이머를 등록했다. | 없음 |
| 1 | 999 | 두 공격 모두 대기 중이다. | 없음 |
| 2 | 1000 | a, b가 순서대로 재개해 각각 150, 70을 보존하고 1500 ms까지 기다린다. | 없음 |
| 3 | 1499 | 두 번째 타이머가 만료되지 않았다. | 없음 |
| 4 | 1500 | a 완료 후 큐에 있던 b가 먼저 완료한다. 루트가 두 결과를 얻고 다음 프레임을 기다린다. | 없음 |
| 4 재호출 | 1500 | 같은 프레임에서는 `nextFrame`이 풀리지 않는다. | 없음 |
| 5 | 1500 | 게임 시각이 그대로여도 프레임 번호가 증가했으므로 루트가 출력 후 완료한다. | `220` 한 번 |

이 표는 예산이 충분한 경우의 공통 판정 기준이다. 출력만 검사하면 두 공격의 시작 순서와 중복 실행 오류를 놓친다. 생성·대기·재개·완료 이벤트, 시각과 소스 행도 기록한다.

### 2.2 1차 문법과 타입의 범위

다음은 구현 중 선택이 갈리지 않도록 정한 **1차 기본안**이다. 변경할 때는 해당 테스트와 문법 문서를 함께 수정한다.

| 항목 | 허용 | 거부 또는 후속 단계 |
|---|---|---|
| 선언 | 본문이 있는 전역 `async Task f(...)`, `async Task<int> f(...)` | `async void`, 일반 반환 타입, 생성자·소멸자, 연산자, 외부 선언, 메서드, 제네릭 함수·클로저의 비동기 선언 |
| 진입 | 매개변수 없는 `async Task main()` 하나. 기존 `int main()`, `void main()`은 동기 경로 유지 | 진입점 중복, 루트의 직접 호출, `async Task<int> main()`. 비동기 본문을 실행하려면 비동기 루트가 필요하다. |
| 비동기 호출 | 비동기 본문에서 직접 호출. 인자를 기존 Dumlet 평가 순서대로 한 번만 평가하고 복사한 뒤 작업을 예약한다. 동기 보조 함수 호출은 허용한다. | 동기 함수·전역 초기화식에서 작업 시작, 함수 포인터를 통한 비동기 호출, 암묵적인 블로킹 대기 |
| 인자와 지역 핸들 | 비동기 함수의 `int`, `Task`, `Task<int>` 값 인자. 지역에서 핸들 초기화·복사·재대입·반복 대기 허용 | 미초기화 읽기, `null`, 정수 캐스트, 직접 생성·삭제, 산술, 전역·필드·배열·캡처로의 핸들 유출 |
| 반환 | `Task` 본문은 `return;` 또는 자연 종료. `Task<int>` 본문은 도달 가능한 모든 종료 경로에서 `int`를 반환한다. | `return someTask;`로 중첩 핸들을 반환하거나 `Task<void>`, `Task<Task<int> >`를 사용하면 진단한다. |
| 대기 | `await task` 또는 `await call()`. `Task` 결과는 값 없는 식 문장, `Task<int>` 결과는 `int`다. 값이 준비됐으면 현재 실행에서 바로 읽는다. | `await 1`, 동기 본문에서의 대기 연산, 값 없는 대기 결과를 대입·인자·반환에 사용 |
| 중단 시 보존 | `int`, `bool`, `float` 값과 지원하는 작업 핸들. 리터럴 문자열 출력과 대기 전후에 수명이 끝나는 동기 계산은 허용한다. | 소유 문자열, 객체, 배열, 클로저, 내부 포인터가 중단을 넘어야 하는 경우 E1까지 명시적으로 진단한다. 자동 정리가 필요한 값도 생존값이다. |

- `async`와 `await`는 문맥 키워드다. 비동기 수식어와 대기 연산자가 될 수 없는 기존 식별자 위치를 보존한다. `await`는 호출·멤버·인덱스보다 약하고 곱셈·덧셈보다 강한 전위 연산자다. `await f() + 1`은 `(await f()) + 1`이다.
- `Task`와 `Task<int>`는 컴파일러가 식별하는 타입이다. 비동기 선언이 없는 프로그램은 기존 이름 해석을 그대로 유지한다. 비동기 프로그램에 사용자 정의 `Task` 또는 내장 함수와 동일한 `delay(int)`, `nextFrame()` 선언이 있으면 양쪽 위치를 알려 충돌을 해결하게 한다. 다른 이름과 무관한 오버로드는 보존한다.
- `delay(ms)`의 기준은 호출 시 전달된 게임 시각이다. 양수는 기한 이상인 첫 실행 기회에 완료한다. 0은 `nextFrame()`과 같다. 음수 상수는 컴파일 오류, 동적으로 들어온 음수와 기한 오버플로는 실행 오류다. `nextFrame()`은 등록 시점보다 큰 프레임 번호에서 완료한다.
- `await`에서 실제로 중단되는 경우에만 다른 준비 작업에 실행권을 넘긴다. 이미 완료된 작업에 여러 번 대기해도 본문을 다시 실행하지 않는다. 사용자가 핸들을 버린 작업도 실행을 마친다. 루트와 예약한 자식 작업, 등록한 대기 연산이 모두 끝나야 인스턴스가 정상 종료한다.
- 하나의 작업에서 처리하지 못한 실행 오류는 1차에서 인스턴스 전체의 실패로 전파한다. 오류를 성공값 0으로 바꾸지 않는다. 개별 취소, 예외 복구, 작업 분리는 E2에서 별도로 정의한다.

## 3. P0–P2 · 기존 동작 고정과 프런트엔드

### P0 · 기준 자료와 검사 도구

- [x] 작업 시작 시 `git status --short --branch`, `git rev-parse HEAD`, 컴파일러·링커 버전, RapidJSON 경로, OS와 아키텍처를 기록한다. 문서명 정리와 미커밋 변경이 있을 수 있으므로 실제 작업 트리를 확인한다. 기존 결과를 삭제하거나 덮어쓰지 않는다.
- [x] 11절의 기존 검사를 먼저 실행한다. `test/arr_01.dum`, `embed/isolation.dum`, 동기 `main`, ARC, 문자열, 리플렉션의 대표 입력에 대해 토큰·AST·IR·VM·실행 출력·종료 코드를 저장한다. 이전 결과와 같은 입력·옵션·도구 경로로 재검사한다.
- [x] `test/async/`에 `ok/`, `invalid/`, `runtime/`, `traces/`와 `run.py`를 만든다. 입력마다 새 임시 경로를 사용한다. 예상 출력, 진단 위치, 이벤트 순서와 시간 제한을 코드 변경 전에 고정한다. 성공하지 않은 출력물을 다음 테스트가 읽지 않게 한다.
- [x] 새 C++ 파일은 [Makefile](../Makefile)의 자동 수집, [컴파일러 프로젝트](../dumlet/dumlet-vs2019.vcxproj)와 필터, [Windows 단위 검사](../test/backend/unit.cmd)의 수동 오브젝트 목록을 확인한다. C 런타임은 [vm.mk](../vm.mk), [내장 빌드](../embed/build.mk), [DVM](../dvm/dvm.vcxproj)·[ddb](../ddb/ddb.vcxproj) 프로젝트와 필터에 반영한다. 실행 파일에 들어가는 `main`은 라이브러리 소스에 추가하지 않는다.

**통과 기준** — 동기 기준 결과를 재현할 수 있고, 기존 실패와 새 실패를 파일·옵션별로 식별할 수 있다. 2절의 비동기 예제는 구현 전에 구문 오류가 나야 한다.

### P1 · 토큰, 구문 분석, AST 복제

1. [Lexer.cpp](../dumlet/frontend/Lexer.cpp)와 [Token.h](../dumlet/frontend/Token.h)에서 기존 `Identifier` 토큰을 유지한다. [Parser.h](../dumlet/frontend/Parser.h)와 [Parser.cpp](../dumlet/frontend/Parser.cpp)에 토큰 문자열과 선언 형태를 함께 확인하는 함수를 둔다. `async` 다음에 반환 타입·함수 이름·여는 괄호가 있을 때만 수식어로 소비한다. `async f()`처럼 `async` 자체가 타입인 기존 선언을 보존한다.
2. [ParseDecl.cpp](../dumlet/frontend/ParseDecl.cpp)의 `ParseMember`에서 전역 함수와 클래스 멤버를 모두 살핀다. 허용 여부는 P2에서 진단할 수 있게 수식어 위치를 기록한다. 함수 본문을 파싱할 때 비동기 문맥을 스택에 넣고 종료·오류 복구 시 반드시 복원한다. 클로저는 새 함수 문맥으로 시작한다.
3. [ParseStmt.cpp](../dumlet/frontend/ParseStmt.cpp)의 `ParseBlockItem`과 `for` 초기부에서 비동기 문맥의 `await a;`가 `IsLocalDeclaration()`으로 빠지지 않게 한다. 기존 AST에서 이 토큰열은 `await` 타입의 변수 a로 해석된다. 동기 문맥의 합법적인 선언은 그대로 둔다. 동기 문맥에서 명백한 `await f()`에는 비동기 함수가 필요하다는 진단을 준다.
4. [ParseExpr.cpp](../dumlet/frontend/ParseExpr.cpp)의 `ParseUnary`에서 대기 식을 만들고 피연산자를 단항식으로 읽는다. `obj.await()` 같은 멤버 이름을 보존한다. 형변환 판별, 괄호, 후위 호출, 조건 연산자, 식 시작 토큰 검사와 동기화 지점을 갱신한다. [ParseType.cpp](../dumlet/frontend/ParseType.cpp)의 실제 타입 읽기와 `ScanType`의 미리 읽기 결과를 맞춘다.
5. [Decl.h](../dumlet/Decl.h)에 함수 비동기 여부와 수식어의 `SourceSpan`, [Expr.h](../dumlet/Expr.h)에 `AwaitNode`와 피연산자를 추가한다. [Decl.cpp](../dumlet/Decl.cpp)의 `CloneToFunctionDecl` 및 복제 함수, [Expr.cpp](../dumlet/Expr.cpp), [enums.h](../dumlet/enums.h), [ASTVisitor.h](../dumlet/ASTVisitor.h), [Visitor.cpp](../dumlet/Visitor.cpp), [ASTPrinter.cpp](../dumlet/ASTPrinter.cpp), [AstDump.cpp](../dumlet/frontend/AstDump.cpp)를 함께 갱신한다. 동기 AST에 불필요한 `async=false` 필드를 추가하지 않는다.
6. [실제 문법 문서](../GRAMMAR.md)의 함수 선언, 단항식, 문맥 키워드 절과 [선언 검사](../test/grammar/declarations.py)·[식 검사](../test/grammar/expressions.py)를 함께 변경한다. [문법 실행기](../test/grammar/run.py)는 EBNF 규칙명을 직접 읽는다. 이 단계에서는 C++ 파서와 EBNF를 함께 수정했고 당시의 `dumlet.g4`는 변경하지 않았다.

- [x] [파서 검사](../test/frontend/parser_test.py)에서 식별자 토큰, `await f() + 1`의 왼쪽 피연산자, `await (f())`, `await a;`, 다음 동기 함수의 문맥을 검사한다. 초기값은 정상 예제로 확인한다.
- [x] `--parse-only`와 `--dump-ast`는 의미 분석 전에 끝난다. 이 단계의 성공을 타입 검사·실행 성공으로 집계하지 않는다. P2–P4가 준비되기 전에는 일반 컴파일에서 미지원 상태를 분명히 진단한다.

### P2 · 타입과 의미 검사

1. [Type.h](../dumlet/Type.h)·[Type.cpp](../dumlet/Type.cpp)에 결과 타입을 갖는 작업 타입을 정의하고 [ASTContext](../dumlet/ASTContext.cpp)에서 동일 타입을 재사용한다. `Task`는 결과 없음, `Task<int>`는 정수 결과다. 핸들이 정수로 표현되더라도 소스 수준에서는 서로 다른 타입이다.
2. [main.cpp](../dumlet/main.cpp)는 파싱 뒤 [제네릭 구체화](../dumlet/Generics.cpp), `CreateGlobalVarInitFunc`, [Sema::Analyze](../dumlet/Sema.cpp)를 순서대로 부른다. 전체 import를 읽은 뒤 구체화 전에 비동기 선언·충돌을 수집한다. `Task<int>`를 미등록 사용자 제네릭으로 조회하기 전에 특수 타입으로 해석하고 [TypeReplacer.cpp](../dumlet/TypeReplacer.cpp)에도 반영한다.
3. [LocalResolver.cpp](../dumlet/LocalResolver.cpp)에서 변수·호출 이름과 내장을 바인딩한다. [ClosureResolver.cpp](../dumlet/ClosureResolver.cpp)에서 금지한 캡처를 검사하고 [TypeResolver.cpp](../dumlet/TypeResolver.cpp)에서 피연산자 타입을 확정한다. 함수의 외부 시그니처 `Task<T>`와 본문에서 기대하는 `T`를 별도 조회 함수로 분리한다.
4. [SemanticChecker.cpp](../dumlet/SemanticChecker.cpp)는 허용 위치와 루트를 검사한다. [TypeChecker.cpp](../dumlet/TypeChecker.cpp)·[TypeEvaluator.cpp](../dumlet/TypeEvaluator.cpp)는 호출·대기·대입·반환을 같은 규칙으로 처리한다. 실제 모든 경로의 반환 여부는 P3의 도달 가능한 CFG에서도 확인한다. `Task` 타입을 `IsObjectTy`로 우회해 일반 ARC를 삽입하지 않는다.
5. `Task`를 반환하는 함수의 조기 반환, 값 없는 함수의 자연 종료와 핸들 대입 시 필요한 소유권 연산을 표시한다. `await`는 지역 범위를 끝내지 않는다. 일반 반환·스코프 이탈 정리를 대기 경로에 복제하지 않는다.

| 오류 그룹 제안 | 재현 입력 | 오류 위치 |
|---|---|---|
| `ASYNC_DECL` | `async void f()`, 생성자·소멸자·외부 선언 등 | 수식어 또는 반환 타입 |
| `ASYNC_CONTEXT` | 동기 함수의 `await f()`, 동기 초기화식에서 비동기 호출 | 연산자 또는 호출식 |
| `ASYNC_TYPE` | `await 1`, `int x = await nextFrame();`, 서로 다른 작업 타입 대입 | 피연산자 또는 대입식 |
| `ASYNC_RETURN` | `Task<int>`의 값 없는 반환이나 분기 누락, `Task`의 값 반환 | 해당 `return` 또는 함수 끝 |
| `ASYNC_LIFETIME` | 중단을 넘는 미지원 참조·주소, 핸들 유출 | 대기 위치와 값의 정의 위치 |
| `ASYNC_ENTRY` | 중복 루트, 잘못된 루트 인자, 내장 심벌 충돌 | 선언 위치와 충돌 상대 |

- [x] 각 오류 그룹에 독립 입력을 둔다. 전체 컴파일은 실패 코드, 파일명·행·열, 원인, 새 산출물 미생성을 모두 확인한다. 이전에 성공한 `.vm`과 `.obj.json`을 같은 출력 경로에 두고 실패시켜도 원본이 보존돼야 한다.

## 4. P3–P4 · 공통 IR과 상태 머신 변환

### P3 · 변환 전 IR 계약

[IR.h](../dumlet/backend/ir/IR.h)의 `ValueType`은 `Void/I32/F32/Ptr`다. 작업의 물리 표현은 1차에서 `I32`로 하되 함수 시그니처, 슬롯, 값, 반환 결과에 논리 타입과 소유권을 별도로 연결한다. 사용자 정수와 작업 ID를 구별할 정보를 타입 소거 전에 남긴다. `Task<T>`의 T, `async` 여부, 함수 역할, 원본 심벌과 `SourceSpan`은 덤프와 검증기에서 조회 가능해야 한다.

[AstLowerer.cpp](../dumlet/backend/lowering/AstLowerer.cpp)에서 비동기 함수마다 공개 호출용 함수와 내부 본문 심벌을 먼저 선언한 뒤 본문을 정의한다. 상호 참조가 선언 순서에 의존하지 않게 한다. 호출자는 기존 함수 호출처럼 인자를 평가하고 생성 함수를 부른다. 비동기 본문은 사용자 코드에서 직접 호출할 수 없다.

| 새 연산 제안 | 변환 전 위치와 의미 | 검증 조건 |
|---|---|---|
| `TaskCreate(body, args...) → handle` | 생성 함수의 일반 명령. 실행할 본문과 인자를 결합한다. | 본문 심벌이 존재하고 인자의 개수·타입·소유권, 반환 핸들의 결과 타입이 일치한다. |
| `Await(handle) → T 또는 Void` | 비동기 본문의 일반 명령. 이 지점에서 중단할 수 있다. | 비동기 본문 안에서만 허용한다. 피연산자는 작업 하나이고 결과 없음에는 `ValueId`를 발급하지 않는다. |
| `TaskComplete([value])` | 내부 본문의 종료 명령. `T`를 결과로 내거나 값 없이 완료한다. | 후속 블록이 없고 본문 결과 타입이 맞아야 한다. 동일 경로에 두 번 완료할 수 없다. |

1. [IR.cpp](../dumlet/backend/ir/IR.cpp)와 [Verify.cpp](../dumlet/backend/ir/Verify.cpp)는 현재 `op >= Op::Jump`와 `term.op != Op::Return` 등을 가정한다. 일반 명령·종료 명령·후속 간선 수를 명시적인 함수로 분류한다. `IRBuilder`, `ControlFlow`, `redirect`, 연산 이름표와 출력, `analysisFingerprint`, 오류 위치를 일괄 갱신한다. 다른 패스의 enum 순서 비교도 검색한다.
2. `Instruction::effects()`에서 생성·대기·완료를 제거·재배치할 수 없는 부수 효과로 취급한다. 대기 전후에 전역·힙의 관찰 결과가 바뀔 수 있다. 변환 후에도 런타임 호출에 같은 제약을 유지한다. 사용자 함수 이름 문자열만 보고 내부 연산으로 승격하지 않는다.
3. 기존 `Body::finishText`는 `Op::Return`을 찾는다. 본문에서 먼저 일반 반환과 어휘 범위 정리를 생성하고 정상 종료 경로의 반환만 `TaskComplete`로 바꾼다. P4가 나중에 만든 대기 반환을 완료로 바꾸지 않는다. 루트의 `clearmem()`은 P8의 종료 경로로 이관한다.
4. 새 `verifyAsync`에서 일반 IR의 지배 관계 검사와 위 조건을 모두 실행한다. 잘못된 핸들 타입, 다른 함수의 값 ID, 완료 뒤에 붙인 명령, 잘못된 본문 참조와 미지원 주소 노출을 [IR 단위 검사](../test/backend/ir_tests.cpp)에서 직접 구성해 거부한다.

**통과 기준** — 2절 예제의 `attack`은 본문 심벌 하나, 대기 두 곳, 값 있는 완료 한 곳을 가진다. 두 호출이 만드는 작업은 서로 다른 핸들을 갖는다. `main`에는 a, b, 다음 프레임을 기다리는 대기 식 세 개가 있다.

### P4 · 필수 변환의 위치

새 파일 후보는 `dumlet/backend/passes/AsyncLowering.h/.cpp`와 `AsyncLiveness.h/.cpp`다. [컴파일 진입점](../dumlet/main.cpp)의 `compile`에서 다음 순서를 보장한다.

```text
lower(sema)
  → 비동기 구문이 있으면 verifyAsync와 async-before 덤프
  → lowerAsync(module)와 async-frames, async-after 덤프
  → verify(module, "lowered")
  → 기존 optimize(module, passes)
  → 대상별 코드 생성과 publish
```

[Pipeline.cpp](../dumlet/backend/passes/Pipeline.cpp)의 `optimize`는 O0에서 바로 반환할 수 있다. 비동기 변환은 이 함수 진입 전에 정확히 한 번 호출한다. `--disable-pass=ssa-opt`, `-d`, `--ssa-roundtrip`에서도 빠지지 않는다. 덤프 초기화는 첫 스냅숏보다 앞으로 옮긴다. 동기 프로그램은 기존 덤프 이름·순서, 심벌과 출력이 유지돼야 한다.

#### P4.1 중단 지점과 생존값 계산

1. 변환 전에 본문 CFG와 원본 값·슬롯 ID를 고정한다. 함수별 최초 진입은 상태 0, 각 `Await`는 안정적인 소스 순서와 동률 해소용 원본 명령 순번으로 1부터 부여한다. 실행 중인 루프의 같은 `await`는 매번 같은 상태 번호를 사용한다.
2. `Await`마다 앞부분, 준비 여부 검사, 대기 등록 및 반환, 재개 진입, 공통 결과 처리, 뒷부분으로 분할한다. 분기·단락·삼항식의 실행되지 않는 경로에서는 Task를 만들거나 대기하지 않는다. 한 식에 대기가 여러 개 있어도 앞에서 평가한 함수 호출이나 인자를 반복하지 않는다.
3. [Machine.cpp](../dumlet/backend/dvm/Machine.cpp)의 레지스터 할당용 생존 분석은 너무 늦게 실행된다. 공통 IR에서 `ValueId`와 `SlotId`를 구분하여 `use/def`를 계산한다. `LoadSlot`은 읽기, `StoreSlot`은 새 정의다. 블록별 `out[B] = union(in[S])`, `in[B] = use[B] ∪ (out[B] − def[B])`를 후속 블록 S에 대해 고정점까지 반복한 뒤 명령 역순으로 각 대기의 직후 생존 집합을 구한다. 1차 입력에는 SSA 승격 전의 IR만 허용하고 예상 밖의 phi·병렬 복사는 검증기에서 거부한다.
4. 대기 식의 결과는 재개 시 생성하므로 저장 목록에서 뺀다. 대기 대상 핸들, 완료 후 정리가 필요한 자원, 분기 조건과 식 중간값은 포함한다. 상수는 부수 효과가 없을 때만 재생성한다. 값이 필요 없어도 소멸 의무가 있으면 정리 목록에 남긴다.
5. `AddressOfSlot`과 파생 포인터를 추적한다. 재개 후에도 필요한 스택 주소는 원래 필드와 오프셋으로 안전하게 복구할 수 있을 때만 다시 계산한다. 증명할 수 없으면 진단한다. 스필 슬롯 번호나 물리 레지스터 번호를 영속 상태에 기록하지 않는다.

#### P4.2 프레임과 재개 코드 생성

- 모듈에 작업 종류별 `functionId`를 할당하고 생성·재개·정리 심벌과 묶는다. `FrameLayout`은 [기존 DVM 함수 프레임](../dumlet/backend/dvm/Machine.h)에도 쓰이는 이름이므로 새 논리 구조는 `AsyncFrameLayout`으로 구분한다. 각 필드에 종류, 논리 타입, 소유권, 원본 ID, 유효 상태, 소스 위치를 기록한다. 1차에서는 서로 다른 생존값의 필드 공유를 하지 않는다.
- `create(args)`는 레코드·프레임을 확보하고 인자와 상태 0을 저장한 후 마지막에 준비 큐에 공개한다. 인자는 첫 실행까지 반드시 보존한다. 할당이나 인자 복사 실패 시 부분 초기화만 역순으로 해제한다.
- `resume(handle)`은 상태에 따라 진입 블록을 선택한다. 현재 공통 IR에는 switch가 없으므로 `Compare/Branch/Jump`로 먼저 구현한다. 대기 대상이 이미 완료된 경로와 재개된 경로가 같은 결과 처리 블록으로 합류한다. 두 경로 모두에서 값 정의가 사용을 지배하도록 새 지역 슬롯을 두고 필요하면 기존 SSA 패스가 승격하게 한다.
- 미완료 경로에서는 생존값과 대기 대상, 다음 상태를 저장하고 대기자를 등록한 뒤 `WAITING`을 반환한다. 재개 경로는 필요한 필드만 새 지역으로 옮기고 저장한 핸들의 완료를 확인한다. 잘못된 상태 번호·결과 태그는 런타임 오류다. 완료된 본문은 결과를 전달하고 `DONE`을 반환한다.
- `destroy(handle)`는 이미 초기화된 소유 필드만 해제한다. 취소·실패·정상 완료가 동일 필드를 두 번 만지지 않게 소유권 비트를 둔다. 완료 결과는 본문 프레임과 수명이 다르므로 별도의 작업 레코드에 둔다.

```text
attack.resume(h)                            개념적 제어 흐름
  state 0 → 인자 damage 읽기 → t = delay(1000) → check1
  check1  → ready이면 after1, 아니면 {damage,t,pc=1} 저장 → 등록 → WAITING
  state 1 → {damage,t} 복원 → after1
  after1  → t 결과 확인·해제 → damage += 50 → t = delay(500) → check2
  check2  → ready이면 after2, 아니면 {damage,t,pc=2} 저장 → 등록 → WAITING
  state 2 → {damage,t} 복원 → after2
  after2  → t 결과 확인·해제 → 결과로 damage 전달 → DONE
```

- [x] `--dump-ir`에 `async-before.txt`, `async-frames.txt`, `async-after.txt`를 추가한다. `attack`의 상태 1과 2에 `damage`가 남고 `main`이 b를 기다릴 때 `first`를 복원하는지 검사한다.
- [x] 변환되지 않은 `TaskCreate/Await/TaskComplete`가 하나라도 남아 있으면 코드 생성 전에 실패한다. 이 시점에는 일반 블록과 검증된 런타임 호출만 남는다. [lowering 검사](../test/backend/lowering_tests.cpp)에 조건부 대기, 루프, 조기 반환, `sideEffect() + await f()`와 다중 대기를 추가한다.
- [x] [MemorySSA](../dumlet/backend/passes/MemorySSA.cpp), [인라이닝](../dumlet/backend/passes/Inline.cpp), [ARC 최적화](../dumlet/backend/passes/ArcOpt.cpp), [스택 객체 할당](../dumlet/backend/passes/StackObjects.cpp), [루프 전개](../dumlet/backend/passes/Unroll.cpp) 뒤에도 등록·완료·정리 횟수와 공유 메모리 관찰 순서가 같다. 보존 근거가 없는 변환만 해당 함수에서 제한하고 전체 최적화를 끄지 않는다.

## 5. P5 · 공통 작업 모델과 스케줄러

### P5.1 핸들, 레코드, 풀

DVM용 첫 구현은 `dvm/dvm_task.h`, `dvm/dvm_task.c`에 둔다. 공개 언어 규칙과 런타임 연산의 의미는 다른 대상에서도 동일하게 유지한다. 스케줄러 핵심은 명령어 해석기, 시스템 시계, Vulkan 헤더 없이 C 단위 테스트에서 호출할 수 있게 한다.

| 저장 대상 | 필수 정보 | 해제 시점 |
|---|---|---|
| 모듈 기술자 | `functionId`, 프레임 기술자, 결과 태그, 재개·정리 진입점 | 프로그램의 마지막 참조가 사라질 때 |
| 인스턴스 | 준비 FIFO, 다음 프레임 목록, 타이머, 외부 완료 큐, 작업 표, 풀, 현재 시각·프레임, 예산 | 인스턴스 파괴 시 |
| 작업 레코드 | 세대, 종류, 상태, 결과·오류, 소유 참조 수, 대기자 FIFO, 대기 대상, 프레임 인덱스 | 종료했고 소유 참조와 대기자가 모두 없을 때 |
| 실행 프레임 | `functionId`, 재개 상태 `pc`, 인자·지역값·임시값, 초기화 비트 | 정상 완료·실패·파괴 시 정리 직후 |
| 타이머·이벤트 | 만료 시각 또는 요청 ID, 등록 순번, 소속 인스턴스와 작업 식별자 | 완료하거나 등록을 해제할 때 |

- [x] 1차 핸들은 32비트 불투명 값으로 한다. 기본안은 하위 16비트 슬롯 번호와 상위 16비트 세대다. 0은 무효다. 분해·결합은 부호 없는 연산으로 처리한다. 재사용 때 세대를 증가시키고 순환 직전인 슬롯은 해당 인스턴스에서 폐기한다. 날짜·시각·함수 주소를 핸들에 인코딩하지 않는다.
- [x] 핸들은 인스턴스 안에서만 유효하다. 외부에는 인스턴스 세대와 요청 ID를 포함한 등록 토큰을 전달한다. 인스턴스 파괴 뒤 돌아온 이벤트가 같은 주소를 재사용한 인스턴스의 작업을 깨우지 못하게 한다.
- [x] 작업 레코드 수, 프레임 바이트, 대기자 수, 외부 이벤트 큐 크기에 각각 설정 가능한 상한을 둔다. 확보 전에 곱셈·덧셈 오버플로와 정렬을 검사한다. 용량 부족은 명시적 실패다. 가장 오래된 작업이나 완료 이벤트를 덮어쓰지 않는다.
- [x] 예약 시 실행기가 소유 참조 하나를 보유한다. 핸들 복사·매개변수 전달·대기 등록은 필요한 참조를 얻고, 이동은 소유권을 넘긴다. 대입은 새 값을 먼저 보호한 뒤 이전 값을 놓는다. 자기 대입, `await f()`의 임시 핸들, 결과를 무시한 호출도 검사한다. 작업 핸들의 수명은 `-r` 옵션과 독립적이다.

### P5.2 상태 전환과 실행 순서

| 현재 | 사건 | 다음 | 수행할 일 |
|---|---|---|---|
| 생성 중 | 인자 저장 성공 | READY | 큐 뒤에 한 번 추가 |
| READY | 큐에서 선택 | RUNNING | 실행 중인 핸들을 지정하고 `resume` 호출 |
| RUNNING | 이미 완료된 대상에 대기 | RUNNING | 결과 읽기, 큐 이동 없음 |
| RUNNING | 미완료 대상에 대기 | WAITING | 프레임 저장, 대기자 등록, 실행기 복귀 |
| WAITING | 해당 등록의 완료 통지 | READY | 등록을 제거하고 큐 뒤에 한 번 추가 |
| RUNNING | 본문 정상 종료 | DONE | 결과 게시, 정리, 대기자 깨우기 |
| 외부 연산 대기 중 | 기한·프레임·이벤트 충족 | DONE | 본문 실행 없이 결과 게시와 대기자 깨우기 |
| 실행 중인 인스턴스 | 치명적 오류·한도 초과 | 종료 | 새 작업과 외부 신호 차단, 실패 위치 보존, P8 정리 |

`pc`는 함수 내부의 재개 지점, `status`는 스케줄러의 상태다. `pc=0`을 완료 표시로 재사용하지 않는다. `RUNNING` 중에는 한 인스턴스에서 다른 `resume`을 재귀 호출하지 않는다.

1. `tick(frameNo, gameTimeMs, events, budget)` 입력을 검증한다. 프레임과 시각은 각각 단조 비감소 64비트 값이다. 역행 입력은 큐 변경 전에 거부한다. 같은 입력이 반복돼도 이미 소비한 완료 이벤트는 재사용하지 않는다.
2. 실행 시작 시 외부 입력을 한 번만 가져온다. 기존 준비 큐 뒤에 다음 프레임 대기자, 만료 타이머, 외부 완료 이벤트 순으로 추가한다. 같은 부류에서는 등록 순서, 타이머에서는 만료 시각 후 등록 순서로 정렬한다. 실행 도중 도착한 외부 신호는 다음 호출에서 처리한다.
3. 준비 작업을 하나씩 실행한다. 자식 생성과 완료로 깨어난 대기자는 현재 큐의 뒤에 추가한다. 미완료 대상 확인과 등록은 중간에 사용자 코드를 실행하지 않는 한 연산으로 처리한다. 한 작업은 한 대상에만 등록할 수 있다. 자기 대기와 `waitingFor` 체인의 순환을 등록 전에 거부한다.
4. 작업이 끝나면 프레임 정리와 결과 보호를 마친 뒤 등록 순서로 대기자를 깨운다. 대기자 한 명이 읽어도 결과를 소모하지 않는다. 대기자가 다시 실행될 때 결과 참조를 인계하고 등록용 참조를 반환한다.
5. 큐가 비면 외부 대기가 있는지 검사한다. 타이머·프레임·이벤트가 남으면 호스트로 돌아간다. 미완료 작업만 남고 깨어날 원인이 없으면 교착 오류와 관련 핸들을 보고한다. 모든 작업이 끝난 경우에만 정상 완료한다. 대기 중 같은 작업을 반복해서 호출하는 바쁜 루프를 만들지 않는다.

### P5.3 공통 런타임 연산과 단위 검사

다음 이름은 공통 IR에서의 논리 연산이다. 외부 C API 이름이나 DVM FFI 슬롯 번호를 고정하는 용도로 쓰지 않는다.

| 연산 | 입력과 결과 | 불변 조건 |
|---|---|---|
| `create / publish` | 함수 종류와 프레임 크기 → 핸들, 초기화 완료 → READY | 미완성 레코드는 조회·실행 불가 |
| `read / write` | 핸들, 필드 번호, 타입이 맞는 값 | 현재 상태와 필드 범위 검증, 임의 주소 노출 금지 |
| `retain / release` | 핸들 한 개 | 세대·종류·참조 수 검사 |
| `delay / nextFrame` | 밀리초 또는 현재 프레임 → 값 없는 핸들 | 본문 프레임 할당 없음 |
| `tryAwait / result` | 현재 핸들과 대상 → 준비 여부, 완료 핸들 → 타입별 결과 | 확인·등록 중복 금지, 미완료 결과 접근 거부 |
| `finish / fail` | 실행 중인 핸들과 결과 또는 오류 | 종료 전환 한 번, 결과 공개 후 대기자 통지 |
| `takeReady / describe` | 준비 큐 → 핸들 또는 없음, 핸들 → 함수 종류 | 선택할 때만 READY에서 RUNNING으로 이동 |

- [x] 새 `test/async/runtime/scheduler.c`에서 가짜 작업과 수동 시계를 주입한다. 같은 시각 3개 타이머, 신호 중복, 지연 신호, 무효 세대, 이중 완료, 용량 경계, 여러 대기자와 파괴 중 등록 해제를 검사한다.
- [x] 같은 슬롯을 반복 사용해 오래된 핸들을 거부한다. 정상 종료 시 작업·프레임·대기자·등록 수를 검사하고 치명적 실패는 인스턴스 파괴 후 누수 검사로 확인한다.

## 6. P6–P7 · DVM과 호스트 연결

### P6 · 코드 생성과 로더

1. [Dvm.cpp](../dumlet/backend/dvm/Dvm.cpp)에서 비동기 모듈에만 `main.v` 드라이버를 하나 만든다. [DVM 파서](../dvm/dvm_parser.c)는 `main.` 접두어로 진입점을 선택한다. 루트 본문, 상태별 레이블, 생성·재개·정리 함수의 이름은 이 접두어를 피하고 기존 70바이트 심벌 제한과 충돌 검사를 지킨다. 긴 맹글링 이름 대신 모듈 내 고유 ID를 사용하고 원래 이름은 디버그 정보에 남긴다.
2. 드라이버는 첫 호출에만 전역 초기화와 루트 생성을 수행한다. 이후에는 `takeReady`가 준 핸들의 `functionId`를 분기해 생성된 `resume(h)`를 일반 `CALL`로 호출한다. 각 재개 함수는 기존 프롤로그·에필로그와 `RET`로 드라이버에 돌아온다. 실행할 작업이 없을 때 드라이버가 반환한다. 이 반환은 **한 tick의 끝**이다. 프로그램 종료 판정은 P5의 작업 표로 한다.
3. 선택한 구현안은 DVM의 데이터 주소와 분리된 인스턴스별 C 풀이다. [dvm.h](../dvm/include/dvm.h)의 `dvm_ctx` 또는 소유하는 `dvm_mem`에 실행기 포인터를 둔다. 공유 프로그램 이미지와 `g_vm` 전역에 작업 상태를 보관하지 않는다. 프레임의 읽기·쓰기는 검증한 핸들과 필드 번호로만 수행한다. 호스트 포인터를 DVM의 32비트 값으로 잘라 전달하지 않는다.
4. [내부 FFI](../dvm/dvm_ffi.c)의 기존 0–17, 호스트 32–62, 문자열 63과 64 이상을 보존한다. 1차안은 빈 슬롯 18 하나에 연산 번호와 정수 인자를 받는 내부 진입점을 두는 것이다. 실제 슬롯 사용 여부와 [MAX_FFI](../dvm_ffi/include/dvm_external_ffi.h)를 빌드 시 검사한다. [내장형](../embed/dvm_embed.c)의 `dvm_external`도 같은 내부 경로를 인식하게 한다. 기존 `slot < 18`만 두면 호스트 호출로 잘못 분류된다.
5. 특수 심벌은 비동기 형식을 읽을 때만 해석한다. `check_ext_func`는 원래 함수명으로 비교하므로 등록·해제 순서와 사용자 이름 충돌을 검사한다. 연산별 인자 수, 태그, 반환 레지스터, 필드 한계를 문서화한다. 인자가 많은 비동기 함수는 인자를 필드별로 기록한 뒤 공개한다. FFI 인자 제한을 넘기지 않는다.
6. 새 비동기 VM에만 첫 줄 `!async_v1`을 붙이는 안을 사용한다. 그 뒤 기존 `!arc_v2`가 있으면 유지하고 리플렉션 표와 본문을 잇는다. 독립형 [dvm.c](../dvm/dvm.c)와 내장형 `dvm_program_load`가 공통 헤더 검사기를 거쳐 비동기 표식을 소비한 다음 `dvm_load_types`와 [기존 렉서](../dvm/dvm_lexer.c)를 호출한다. 길이, 줄 번호, 잘린 헤더, 중복·미지원 버전을 검사한다. 구형 DVM은 새 형식을 실행 전에 거부해야 한다.
7. [dvm_program.c](../dvm/dvm_program.c)의 프로그램 수명과 인스턴스 수명을 구분한다. 프로그램에 있는 레지스터 주소는 파싱된 피연산자가 참조하므로 기존 레지스터 뱅크 복사를 인스턴스 실행 경계에서만 유지한다. 작업이 바뀔 때 레지스터 전체를 저장하지 않는다.

- [x] `int main()`과 `void main()` 소스는 새 표식·드라이버 없이 기존 결과를 낸다. 비동기 모듈과 동기 모듈을 양쪽 순서로 로드하고 `-r`, 리플렉션 조합과 구형 VM의 거부 동작을 검사한다.
- [x] 빈 루트와 한 번 대기하는 루트의 종료 시점을 내장 검사에서 확인한다. 생성과 완료, 남은 핸들과 프레임 수는 공통 스케줄러의 C 단위 검사에서 확인한다.

### P7 · 독립 실행, 내장 API, 시간과 예산

[기존 API](../embed/dvm_embed.h)의 `dvm_resume(instance, input, instructions, microseconds)`는 중단된 외부 호출에 `EAX=input`을 전달한다. [격리 예제](../embed/isolation.dum)와 [내장 검사](../embed/test.c)의 이 계약을 유지한다. 비동기 루트에는 별도의 진입점을 추가한다.

```c
/* 비동기 실행 API */
dvm_result dvm_tick(dvm_instance *instance,
                    uint64_t frame_no, uint64_t game_time_ms,
                    unsigned instructions, unsigned microseconds);
```

| 경우 | 호스트가 관찰할 결과 |
|---|---|
| 처리 가능한 준비 작업을 모두 실행했고 남은 대기가 있음 | `DVM_FRAME`. 다음 프레임 또는 외부 입력을 기다린다. |
| 루트와 모든 등록 작업이 종료됨 | `DVM_DONE`. 이후 실행 요청은 기존 종료 후 호출 규칙에 맞게 거부한다. |
| 명령어 수 또는 CPU 시간 한도 초과 | `DVM_LIMIT`. 해당 인스턴스는 종료된다. 다음 프레임에 재개하지 않는다. |
| 오류·잘못된 작업 상태 | `DVM_ERROR`. 최초 실패의 함수·행·작업·상태와 이유를 보존한다. |
| 동기 프로그램에 `dvm_tick` 또는 비동기 프로그램에 `dvm_resume` 호출 | 진입 전에 오류를 반환한다. 올바른 API로 다시 시작할 수 있도록 실행 상태를 변경하지 않는다. |

- [x] `dvm_tick`은 입력과 재진입 여부를 검사하고 출력·스텝·CPU 기한을 한 번만 초기화한다. 드라이버에 진입할 때만 `dvm_reset_stack`과 시작 PC 설정을 수행한다. tick 내부에서 한 작업이 대기해도 예산을 갱신하지 않는다. `EAX`에 외부 입력을 덮어쓰지 않는다.
- [x] 기존 `dvm_resume`이 마지막 명령 위치로 `finished`를 결정하는 부분을 비동기 경로와 분리한다. P6의 두 예제를 공개 API와 독립형 양쪽에서 재현한 뒤 2절의 전체 시계 입력을 실행한다. 반복문 안에서 `await nextFrame();`을 1만 회 실행하고 매번 같은 드라이버 위치의 `ESP/EBP`와 호출 깊이가 일정한지 검사한다.
- [x] 기존 동기 콜백의 `DVM_SUSPEND`는 인스턴스 전체를 멈추는 기능으로 남긴다. 비동기 경로에서 동기 호스트 콜백은 즉시 반환해야 한다. 이 경로가 `DVM_SUSPEND`를 돌려주면 명시적으로 거부한다. 장시간 작업은 요청 토큰을 등록하고 나중에 완료를 전달한다. 콜백에서 VM으로 재진입하지 않는다.
- [x] [독립형 실행기](../dvm/dvmi.c)는 단조 시계를 쓰고 프레임 진행 규칙을 명시한다. 검사 모드에는 `--async-clock=<파일>`로 2절의 `frameNo gameTimeMs` 행을 주입한다. 각 행을 한 번 소비하고 대기가 남은 채 EOF면 실패한다. 기본 실행에는 프레임 간격을 설정할 수 있게 하고, 대기 중에는 다음 기한까지 쉬도록 한다. `-t`의 새 실행과 같은 실행의 다음 tick을 구분한다.
- [x] 외부 완료 API는 소유 스레드에서 tick 사이에 호출하고 성공·실패·무효 토큰을 구분한다. 워커는 호스트 큐에 완료 사실만 넣는다. 인스턴스 파괴 후에는 호스트가 등록을 조회하지 못하게 한다. `waitKey`, `waitAnimation`과 GPU 완료가 이 경로를 공유한다.
- [x] 기존 `dvm_check_pc`와 [guard.h](../embed/guard.h)의 오류 경계를 유지한다. 무한 루프, 즉시 완료만 반복하는 루프, 작업 연쇄 생성이 한도를 우회하지 못하게 한다. 시간·명령 한도는 협력적 스케줄링의 공정성 보장이 아니다. 독립형 테스트에는 실행 제한과 외부 timeout을 함께 둔다.

## 7. P8–P9 · 수명, 디버거와 DVM 완료

### P8 · 종료 경로별 정리

| 경로 | 확인할 처리 |
|---|---|
| 생성 실패 | 아직 공개하지 않은 인자·참조·레코드를 역순으로 정리한다. |
| 중단 | 이후에 쓸 값의 소유권을 프레임에 옮기고 그 외 임시값만 정리한다. 함수 종료 소멸자와 루트 정리를 호출하지 않는다. |
| 재개 | 저장한 소유권을 한 번만 되찾고 이전 필드의 유효 비트를 갱신한다. 결과를 얻은 뒤 등록 참조를 놓는다. |
| 정상·조기 반환 | 결과를 먼저 보호하고 지역·임시값을 정리한다. 결과를 게시하고 프레임을 회수한다. 마지막 결과 참조가 사라질 때 레코드를 반환한다. |
| 한도·트랩·강제 파괴 | 새 실행을 막고 외부 등록을 취소한다. 정리 가능한 런타임 자원과 인스턴스 저장소를 회수한다. 오류 경계를 벗어난 VM에서 사용자 코드를 재실행하지 않는다. |

- [x] [문자열 런타임](../dvm/dvm_string.inc)은 `ds_mark/ds_drain`과 인스턴스 공용 임시값 목록을 사용한다. 본문 진입 한 번에 만든 마크를 재개 후 재사용하지 않는다. 텍스트를 사용하는 각 실행 구간에 유효한 마크를 만들고 대기 반환 전에 해당 구간의 임시값을 정리한다. 문자열이 대기를 넘어야 하면 E1까지 거부한다.
- [x] [ARC와 고정 힙](../dvm/dvm_memory.c)의 임시 객체, 수거 후보, pin을 확인한다. 다른 작업이 `clearmem()`을 실행할 때 중단된 작업의 소유값이 회수되지 않아야 한다. `-r` 동기 코드와 스케줄러 핸들의 retain/release를 분리한다. 내장형은 현재 `dvm_vm_create(0, 1)`을 사용하므로 새 비동기 ARC 모듈의 설정을 프로그램에서 인스턴스로 전달하고 미지원 조합은 로더에서 거부한다.
- [x] `CreateGlobalVarInitFunc`와 `AppendFunctionCleanup`의 `main` 특례를 검토한다. 동적 전역 초기화는 새 실행의 첫 진입에서만 한다. `-init_once`, 드라이버 `-c`와 반복 실행 규칙을 보존한다. 자식이 살아 있는 동안 루트의 최종 `clearmem()`을 앞당기지 않는다.
- [x] C 오류 경계의 `longjmp`로 일반 반환 정리가 생략되는 경우에도 [내장 저장소](../embed/dvm_embed.c)가 작업 풀을 회수하도록 한다. ASan·UBSan, 누수 검사, ARC 계측과 별도로 큐·슬롯·프레임 카운터를 검증한다. 강제 종료 시 사용자 소멸자 호출을 보장한다고 기록하지 않는다.

### P9 · 디버깅과 DVM 회귀 검사

1. [DebugInfo.h](../dumlet/backend/lowering/DebugInfo.h)의 `.obj.json` 생성 시점과 P4의 프레임 확정 시점을 맞춘다. 비동기 모듈에만 버전이 있는 확장 표를 넣는다. `functionId`, 원본 함수, 상태별 파일·행·열, 대기 지점, 재개 지점, 변수별 저장 위치와 유효 구간을 기록한다. 합성 드라이버와 정리 함수는 기본 소스 보기에서 숨긴다.
2. [ObjDatabase.cpp](../ddb/ObjDatabase.cpp)와 [DebugCommander.cpp](../ddb/DebugCommander.cpp)는 현재 지역값을 `EBP - offset`으로 조회한다. 실행 중인 스택 슬롯과 저장된 프레임 필드를 구분한다. 값이 유효하지 않으면 사유를 표시한다. 주소를 추정해 이전 작업의 값을 보여주지 않는다.
3. [별도 디버그 루프](../dvm/dvm.c)의 `dvm_debug_run_loop`에서도 같은 드라이버·기한·대기 규칙을 구현한다. `n`은 대상 작업의 다음 원본 행, `s`는 실제로 진입한 사용자 코드, `c`는 다음 중단점까지 진행한다. 다른 작업의 명시적 중단점이 먼저 걸리면 그 작업을 표시한다. 프레임을 기다릴 때만 호스트의 다음 입력을 소비한다.
4. [driver_test.py](../test/frontend/driver_test.py)에 가상 시계로 두 작업을 실행하는 세션을 추가한다. `l`의 현재 행, `p damage`의 100→150과 20→70, 서로 다른 핸들, 대기 전후의 `n/s/c`와 최종 출력 220을 검사한다. 이전 `.obj.json` 파일도 계속 읽는다.
5. [test/linux.py](../test/linux.py)와 [Windows 검사](../.github/workflows/compiler.yml)에 비동기 회귀 검사를 연결한다. [README](../README.md), [내장 문서](../embed/README.md), 문법 문서와 오류 예제를 갱신한다. DVM 1차 완료는 P0–P9의 근거를 남긴 뒤 별도로 표시한다.

## 8. W1–W2, N1–N2 · Wasm과 네이티브 CPU

### 공통 준비 · 출력 경로 분리

[CompileOptions.h](../dumlet/backend/CompileOptions.h)의 대상 선택, [컴파일러](../dumlet/main.cpp)의 산출물 출판과 [드라이버](../ddriver/ddriver_cpp/ddriver_cpp.cpp)의 확장자 선택을 함께 관리한다.

- [x] `TargetKind`와 대상별 기능 목록, 출력 확장자, 디버그 형식, 내장 함수 매핑을 정의한다. 옵션 전달, 도움말, 중복 인자 진단, 임시 파일을 통한 원자적 교체, `--depfile`과 경로 공백 처리를 검사한다. 옵션을 생략하면 기존 DVM이다. `-o` 경로에 맞는 유효한 산출물이 준비된 뒤에만 교체한다.
- [x] 프런트엔드와 P3에 대상 전용 레지스터, Vulkan 객체, JavaScript 타입을 넣지 않는다. 공통 IR의 `Ptr`, `width=4`, `alignment=4` 가정을 검사한다. 소스 정수·핸들·VM 오프셋·실제 호스트 포인터를 구분한다. 백엔드별 검증기에서 미지원 호출과 주소 공간을 소스 위치와 함께 거부한다.
- [x] DVM·네이티브·Wasm에서 우선 `int`, 조건과 반복, 직접 호출, 정수 출력, `Task`·`Task<int>`, 두 타이머 내장만으로 2절을 실행한다. 이 단계에서 지원하지 않는 나머지 언어 기능은 기능표와 음성 검사에 남긴다. DVM 인터프리터 자체를 다른 플랫폼용으로 빌드한 결과와 Dumlet 소스를 직접 변환한 결과를 구분한다.

### W1 · 공통 IR에서 wasm32 모듈 생성

1. [Wasm 백엔드](../dumlet/backend/wasm/Wasm.cpp)는 공통 IR의 C11 출력과 스케줄러를 Clang·wasm-ld로 빌드한다. `--backend=wasm`은 검증을 통과한 `.wasm`을 출판한다.
2. [Wasm 선형 메모리](https://webassembly.github.io/spec/core/intro/overview.html)에 전역·읽기 전용 데이터·작업 표·프레임 풀·일시 저장 영역을 구분한다. 인스턴스별 기준 오프셋, 정렬, 상한, 부족 시 실패 정책을 고정한다. 호스트가 메모리를 키운 경우 이전 JavaScript 뷰를 재사용하지 않는다.
3. [구조화된 명령](https://webassembly.github.io/spec/core/syntax/instructions.html)에 맞춰 CFG를 `block/loop/if`로 변환한다. 직접 표현하기 어려운 분기는 지역 블록 번호와 `br_table`을 쓰는 분기 루프로 처리한다. 함수 내부의 일시적인 블록 번호와 영속적인 재개 상태를 분리한다.
4. 함수별 첫 진입과 재개를 분기하고 필드는 `i32.load/store` 등으로 접근한다. 최초에는 함수 ID에 대한 직접 분기를 사용한다. 간접 호출은 시그니처가 일치하는 테이블을 검증한 뒤 추가한다. [Asyncify·JSPI](https://emscripten.org/docs/porting/asyncify.html)는 외부 연동 선택지로 둔다. 기본 실행에 엔진별 스택 전환 기능을 요구하지 않는다.

**통과 기준** — 모듈 검증 통과, 두 인스턴스의 작업 표와 전역 격리, 소스 위치가 있는 미지원 기능 진단, 잘못된 메모리 범위·함수 ID 처리, DVM과 같은 2절 결과를 확인한다.

### W2 · 브라우저와 비브라우저 호스트

- [x] `dumlet_init`, `dumlet_tick`, `dumlet_post_event`, `dumlet_destroy`를 export한다. 시각과 프레임은 `i64`를 지원하는 JS 바인딩의 BigInt 또는 두 `i32`로 전달한다. 지원 규약 한 가지를 샘플과 ABI 문서에 고정한다. 브라우저의 실수 밀리초를 정수로 바꾸는 규칙을 명시한다.
- [x] 브라우저의 `requestAnimationFrame`과 Promise 완료를 확인한다. 같은 시각 반복, 큰 시각 점프, Promise 실패와 파괴 이후 도착한 신호는 가상 시계와 Node를 사용해 검사한다. 실제 탭 전환은 후속 환경 확인에 포함한다.
- [x] Node 또는 독립 Wasm 실행기에서 동일한 가상 시계 입력을 공급한다. 브라우저에서는 실제 프레임과 완료 이벤트를 별도로 시연한다. 검증기 통과, 비브라우저 실행 성공, 브라우저 실행 성공을 구분한다. 브라우저에서 GPU를 사용할 경우 WebGPU 등 호스트별 공급자를 따로 설계한다.

### N1 · 네이티브 CPU의 첫 출력 경로

1. 초기 이식안으로 `--backend=native-c`에서 C11 소스와 작업 기술자 표를 출력하고 플랫폼 C 컴파일러로 링크한다. 공통 IR과 C 런타임만으로 실행 파일을 만들고 DVM 명령어 해석기에 의존하지 않는다. LLVM 직접 출력은 후속 선택지다. 이 선택은 구현 전 비교 가능한 기본안이다.
2. `dumlet/backend/native/`에서 함수 원형과 심벌, 블록 분기, 정수 연산, 호출과 반환을 변환한다. 32비트 정수 오버플로, 나눗셈 예외, 시프트 폭, 메모리 정렬 등은 DVM의 정의된 동작과 테스트를 기준으로 한다. C의 정의되지 않은 동작에 결과를 맡기지 않는다.
3. 실제 포인터는 대상 포인터 폭으로 유지한다. `uint32_t` 핸들과 구분하고 프레임 크기·정렬·필드 위치를 생성 시 검증한다. `functionId`는 같은 원형의 재개·정리 함수 표로 매핑한다. [Clang의 생성·재개·파괴 함수 구분](https://clang.llvm.org/docs/DebuggingCoroutines.html)을 참고하되 특정 컴파일러의 프레임 바이너리 배치를 고정하지 않는다.
4. `test/async/native/`에 생성된 C와 연결할 호스트, 시계, 정수 출력, 자원 계측기를 만든다. 생성 소스가 컴파일되는지, 최종 ELF 또는 EXE가 실제로 실행되는지, O0와 최적화 빌드에서 같은 결과가 나오는지를 차례대로 검사한다.

### N2 · ARM과 메모리 예산

- [x] Linux x86-64와 QEMU의 ARM 하드플로트·ARM926 소프트플로트에 대해 C11 컴파일러와 ABI, 프레임 예산, 작업 한도와 목표 시간을 정한다. 실제 보드의 성능 판정은 별도로 진행한다.
- [x] 작업 종류별 필드 수와 8바이트 필드 표현을 기준으로 동적·사전 할당 풀을 측정한다. 활성 필드 최대량, 레코드와 큐를 포함한 예약량, 예열 스택의 변경 범위를 따로 기록한다.
- [x] 동시 작업 10·100·1,000개와 설정 상한 전후를 검사한다. 대부분 대기, 일시 만료, 매 프레임 재개, 깊은 동기 호출을 분리해 tick 시간 중앙값·p95, 최대 준비 큐 길이, 생성·완료 건수, 누수와 상한 초과 진단을 남긴다. 대상 예산 밖의 부하는 실패 경계를 기록한다.
- [x] 기존 [DVM 메모리 상수](../dvm/include/dvm.h)는 512 KiB다. 이 영역에는 데이터·고정 힙·스택이 함께 들어간다. 작업당 4 KiB를 예약하면 1,000개에 스택만 약 3.91 MiB다. 이는 이전 설계의 가정치다. 새 C 풀도 실제 RAM 총량에 포함하고 측정 전 절감률을 확정하지 않는다.

## 9. V1–V2, G1 · Vulkan과 SPIR-V

**V1은 호스트 비동기 연동, V2는 셰이더 컴파일러, G1은 여러 dispatch에 걸친 GPU 상태 보존이다.** 각 단계는 별개의 실행 증거를 요구한다. V1의 동작을 V2가 완성될 때까지 미루지 않는다.

### V1 · 이미 준비된 Compute Shader의 완료를 호스트에서 기다리기

첫 검증에는 입력 배열의 각 원소에 1을 더하는 검증된 SPIR-V와 CPU 기준 계산을 사용한다. 스크립트가 GPU 드라이버 핸들이나 주소를 직접 다루지 않게 한다.

```dum
// 제안 예제. submitIncrement는 호스트가 등록한 작업 생성 함수다.
async Task update() {
    Task submitted = submitIncrement(10000);
    await submitted;
    consumeResult();
}
```

1. P2의 일반 외부 비동기 선언 금지 규칙을 유지한다. 전용 내장 등록 표에 연산 이름, 인자, 결과 태그, 호스트 지원 여부와 호출 ID를 넣는다. `submitIncrement`처럼 등록한 내장만 작업 핸들을 돌려준다. 백엔드에 공급자가 없으면 시작 전에 필요한 기능을 진단한다.
2. 새 `test/async/vulkan/`의 독립 호스트에서 장치·compute 큐·버퍼·디스크립터·파이프라인·명령 버퍼를 준비한다. Vulkan SDK 의존성은 이 호스트와 선택한 백엔드에 한정한다. DVM 기본 빌드와 일반 Wasm 모듈에는 추가하지 않는다.
3. 명령을 기록하고 큐에 제출한다. 성공한 제출의 토큰에 인스턴스 세대, 요청 ID, 관련 리소스, 완료 수단을 연결한다. 제출 실패는 즉시 실패로 처리하고 대기 등록을 남기지 않는다. 매 tick에서 [fence 상태](https://docs.vulkan.org/refpages/latest/refpages/source/vkGetFenceStatus.html) 또는 [timeline semaphore 카운터](https://docs.vulkan.org/refpages/latest/refpages/source/vkGetSemaphoreCounterValue.html)를 확인한다. 미완료면 다른 작업으로 넘어간다.
4. 신호가 확인되면 등록한 토큰을 한 번만 완료한다. GPU가 쓴 결과를 다음 GPU 단계에서 읽는 경우와 CPU가 읽는 경우의 [동기화 규칙](https://docs.vulkan.org/spec/latest/chapters/synchronization.html)을 구분한다. CPU 읽기에는 필요한 복사, 메모리 의존성, 호스트 가시성, 비일관 메모리 invalidate를 적용한다. fence 신호만으로 CPU 읽기 가능 여부를 판정하지 않는다.
5. 정상 경로에서 매 dispatch마다 `vkDeviceWaitIdle`을 호출하거나 셰이더에서 CPU 신호를 기다리며 반복하지 않는다. 작업 취소나 장면 교체 시 스크립트의 대기 등록과 GPU 리소스의 실제 반환 시점을 분리한다. 진행 중인 제출이 참조하는 메모리는 완료 전 재사용하지 않는다. 장치 손실 시 미완료 요청을 실패 처리하고 무한 대기를 막는다.

**통과 기준** — 실제 GPU 제출 전후로 별도 CPU 작업이 진행된다. 완료 전에 결과를 소비하지 않고, 완료 후 정확히 한 번 재개한다. 10,000개 원소 전체가 CPU 계산과 일치한다. 동시 제출, 서로 다른 완료 순서, 제출 실패, 장치 손실 모의 입력, 파괴 후 늦은 완료를 검사한다. 모의 실행과 실제 장치의 결과를 구분한다.

### V2 · Dumlet의 계산 함수에서 SPIR-V 생성

1. 대상 문법의 첫 제안은 `@compute`로 표시한 전역 `void` 함수다. `--backend=spirv`로 컴파일할 때 진입점, 버퍼 바인딩, 원소 타입, 요소 수, 로컬 작업 그룹 크기를 명시한다. 처음에는 셰이더 소스와 호스트 소스를 따로 컴파일한 뒤 모듈 이름과 인터페이스 표로 연결한다.
2. [Vulkan의 SPIR-V 제약](https://docs.vulkan.org/spec/latest/appendices/spirvenv.html)에 맞는 전용 검사기를 만든다. 1차 허용 범위는 명시적 32비트 스칼라, 고정 레이아웃 버퍼, 산술, 비교, 구조화된 조건·루프, 재귀 없는 직접 호출이다. 호스트 FFI, 일반 ARC, 문자열, 동적 객체 생성, 가상 호출·클로저, 재귀, 일반 `Task`와 `await`는 오류로 처리한다. 진입점에서 호출하는 함수도 전부 검사한다.
3. `dumlet/backend/spirv/`에서 타입·상수·ID, 저장 클래스, 버퍼 offset·stride, entry point와 local size를 생성한다. [Compute Shader 실행 모델](https://docs.vulkan.org/guide/latest/compute_shaders.html)에 따라 `GlobalInvocationId.x`를 원소 인덱스에 매핑한다. 인덱스가 실제 길이 이상이면 쓰기 전에 종료한다. 작업 그룹 수는 올림 나눗셈과 장치 한계를 검증한다.
4. 분기 합류와 루프의 merge/continue 블록을 구성한다. 일반 공통 IR의 임의 점프, DVM 주소 산술, 간접 호출을 그대로 내보내지 않는다. 표현할 수 없는 CFG는 원본 위치를 갖는 진단으로 거부한다. `.spv`와 버퍼 레이아웃·바인딩·진입점 정보를 함께 출력한다.
5. [SPIRV-Tools](https://github.com/KhronosGroup/SPIRV-Tools)의 `spirv-val`을 호스트의 Vulkan 대상 버전으로 실행하고 `spirv-dis`로 바인딩과 제어 흐름을 확인한다. V1에서 사용한 셰이더를 Dumlet이 생성한 결과로 교체한다. 호스트·셰이더 인터페이스가 맞지 않으면 제출 전에 중단한다.

**통과 기준** — 길이 0, 1, 그룹 크기 직전·동일·직후와 10,000에서 CPU와 일치한다. 길이 0은 호스트에서 빈 작업으로 완료한다. 버퍼 앞뒤의 검사값이 유지돼야 한다. 잘못된 레이아웃·재귀·지원하지 않는 대기를 각각 거부한다. validator와 Vulkan 검증 레이어 결과, 장치·드라이버·버전을 남긴다.

### G1 · GPU에서 프레임을 넘기는 제한된 상태 머신

- [x] V2의 일반 계산 함수와 구분되는 명시적 모드를 추가한다. 첫 지원 대기는 `nextFrame()` 한 종류다. 일반 `Task<T>`, CPU 타이머, 외부 콜백, 임의 작업 간 대기와 재귀는 이 모드에서 허용하지 않는다. CPU에서 실행할 수 있는 같은 계산을 기준 구현으로 둔다.
- [x] P4의 중단 지점·생존 분석을 재사용하고 결과를 GPU용 `StorageBuffer`의 원소별 `{pc, wakeFrame, done, liveFields...}`로 배치한다. `functionId`에 따라 커널을 분리하고 호스트와 셰이더가 같은 필드 순서와 stride를 사용하게 한다. 동적 핸들 표와 CPU 런타임 호출은 셰이더에 남기지 않는다.
- [x] 한 invocation은 자기 원소의 유효 상태만 읽고 다음 중단 또는 완료까지 실행한다. 중단 시 다음 상태와 값을 저장한 뒤 invocation을 끝낸다. 다음 dispatch가 새 프레임 번호를 전달할 때만 계속한다. 마지막 상태는 DONE이다. 반복이 소스에 없는 함수가 자동으로 처음으로 돌아가지 않아야 한다.
- [x] 같은 프레임에서 중복 제출되더라도 원소가 두 번 진행되지 않도록 제출 순서와 메모리 의존성을 설정한다. 작업 그룹 간 전역 대기를 셰이더 내부에서 구현하지 않는다. 갱신 순서가 필요한 이웃 참조는 읽기·쓰기 버퍼를 분리하고 dispatch 경계에서 동기화한다.
- [x] 0번 프레임 이동, 1번 공격, 2번 대기 자세, 3번 이후 완료 유지의 단발성 예제로 검증한다. 프레임별 상태 배열과 출력을 CPU와 비교한다. 상태가 균일한 입력과 섞인 입력의 시간·버퍼 크기를 따로 측정한다. V1의 호스트 `await` 검사를 이 결과로 대체하지 않는다.

## 10. E1–E2 · 후속 언어 기능

### E1 · 결과 타입과 소유권 확장

1. `Task<bool>`, `Task<float>`를 먼저 추가한다. 결과 태그를 보존하고 DVM의 정수 반환과 XMM 반환, Wasm·Native의 실제 타입에 각각 연결한다. 부동소수점 비트를 정수 값으로 산술 변환하지 않는다.
2. `Task<string>`은 임시 문자열 보존, 결과 소유권 이전, 각 대기자의 독립적인 보유와 반환, 인스턴스 파괴를 먼저 검사한다. 다른 작업이 `ds_drain`을 실행해도 값이 유지돼야 한다.
3. ARC 객체와 배열은 프레임에 넣을 때 보유하고 복구·결과 인계·정리에서 각각 정확히 한 번 놓는다. 수동 관리 모드는 중단 중 삭제·댕글링 참조 방지 정책이 검증된 타입부터 허용한다. 단순히 `Ptr` 전체를 활성화하지 않는다.
4. `a + await f()`, 호출 인자 중 대기, 이전 인자의 임시 객체, 조건식·루프·조기 종료를 다시 검증한다. 기존 [문자열 회귀](../test/string/run.py)와 [ARC 계측](../test/backend/arc/README.md)을 포함한다.

### E2 · 메서드, 클로저, 이벤트와 취소

- [x] 메서드의 `this` 수명과 가상 호출, 제네릭 구체화, 클로저 캡처를 순서대로 추가한다. 구체화별 프레임 크기와 심벌 충돌을 검사한다. 바깥 비동기 문맥이 동기 클로저로 새지 않게 한다.
- [x] `waitAnimation`과 `waitKey`를 P7의 등록 토큰으로 연결한다. 등록 전 이벤트 처리, 같은 키를 기다리는 여러 작업의 전달 순서와 장면 교체를 테스트로 확정한다.
- [x] 개별 취소는 다음 협력 지점에서만 관찰한다. 취소 요청, 대기 등록 해제, 하위 작업 처리, 결과를 기다리는 호출자의 실패 전달, `destroy` 순서를 정한다. 취소와 정상 완료가 동시에 오면 최초 종료 전환만 유효하다. 강제 인스턴스 파괴와 사용자 취소의 보장 범위를 문서화한다.

## 11. 공통 시험표와 재현 방법

### 11.1 대상별 테스트 입력

작업 ID의 실제 숫자나 메모리 주소는 비교하지 않는다. 최초 생성 순번으로 ID를 정규화하고 `frame, gameTimeMs, sequence, task, function, pc, event`를 JSON Lines로 남긴다. 이벤트 순서 차이를 숨기는 정렬은 금지한다. 시간 측정과 출력의 결정성 검사를 구분한다.

| ID | 입력·조작 | 통과 조건 |
|---|---|---|
| T01 | 2절의 `attack_pair.dum`과 `attack_pair.clock` | 두 작업이 0 ms에 시작한다. 1500 ms에 두 결과가 준비되며 5번 프레임에서만 220을 출력한다. |
| T02 | 대기 없이 7을 반환하는 작업에 두 번 대기 | 생성과 본문 실행이 각 1회, 결과 합계 14, 두 번째 대기는 중단 0회 |
| T03 | `watch(Task<int> t)` 두 개를 등록한 뒤 t가 7을 반환 | 두 작업이 등록 순서대로 한 번씩 7을 받는다. 결과가 첫 번째 읽기에서 사라지지 않는다. |
| T04 | 동기 보조 함수가 전역 카운터를 증가시키는 `sideEffect() + await f()` | 호출은 1회다. 대기 전의 왼쪽 값은 유지되고 재개 후 전역을 새로 읽으면 다른 작업의 변경이 보인다. |
| T05 | 조건식의 선택되지 않은 경로, 반복문 안의 동일 대기, 조기 반환 | 미실행 경로의 작업 생성은 0회다. 각 반복에서 등록 1회, 종료 정리 1회다. |
| T06 | `delay(0)`, 같은 프레임 재호출, 큰 시각 점프, 시간 역행·음수·넘침 | 프레임 대기는 번호가 증가해야 풀린다. 만료 작업은 한 번만 깨어나고 잘못된 입력은 진단한다. |
| T07 | 지역값과 전역값이 있는 두 작업, 같은 프로그램의 두 인스턴스 | 한 인스턴스의 전역은 공유하고 지역값은 독립적이다. 인스턴스 간 전역·출력·대기열은 섞이지 않는다. |
| T08 | 루트가 먼저 반환하고 자식이 나중에 출력, 반환 핸들을 버린 작업 | 자식의 출력을 확인한 뒤에만 DONE이다. 실행기 참조가 누수되지 않는다. |
| T09 | 풀 한계 직전·정확한 한계·한계 초과, 슬롯 재사용과 늦은 신호 | 초과 시 부분 생성이 남지 않는다. 무효 신호가 새 작업을 깨우지 않는다. |
| T10 | 무한 루프, 재진입, 순환 대기, 대기 중 파괴와 반복 생성 | 해당 인스턴스만 실패·종료한다. 다른 인스턴스는 계속 실행된다. 금지된 대기는 런타임 단위 검사에서 직접 구성한다. |
| T11 | `-r` 켜짐·꺼짐, 출력 문자열, `clearmem()` 호출, 미지원 소유값 | 지원한 값은 정상 유지되고 미지원 값은 소스 위치에서 거부된다. 누수·이중 해제·잘못된 참조가 없다. |
| T12 | 호스트에서 동일한 입력을 DVM·Wasm·Native로 재생 | 지원하는 공통 사례의 이벤트 순서, 출력, 오류 종류와 종료 상태가 일치한다. |
| T13 | GPU 제출 후 다른 CPU 작업 실행, readback, GPU 내부 프레임 전환 | V1, V2, G1의 독립 기준을 모두 기록한다. GPU 내부 상태는 원소별로 비교한다. |

### 11.2 기존 명령

저장소 루트에서 실행한다. 시스템에 RapidJSON이 없으면 make 명령에 `RAPIDJSON_INCLUDE=/실제/rapidjson/include`를 붙인다. `make test-linux`는 내장 검사와 광범위한 회귀 검사를 포함한다. 변경 전과 후에 같은 환경에서 비교하고 실패 로그를 보존한다.

```bash
git status --short --branch
git rev-parse HEAD
make -j2 test
python3 test/frontend/lexer_test.py out/dumletc
python3 test/frontend/parser_test.py out/dumletc
python3 test/frontend/driver_test.py out/dumletc
python3 test/grammar/run.py out/dumletc
make -f embed/test.mk test
make -j2 test-linux
```

### 11.3 대상별 검사 명령

대상별 도구와 라이브러리 준비 방법은 12절에 있다. `attack_pair.clock`은 2절의 시계를 재현한다. 독립형과 내장형 실행 결과를 따로 수집한다.

```bash
set -eu
run="$(mktemp -d "$PWD/out/async-XXXXXXXX")"
out/dumletc --backend=dvm --opt=0 --regalloc=stack --verify-ir \
  --dump-ir="$run/ir" -o "$run/attack.vm" test/async/ok/attack_pair.dum
out/dvm --async-clock=test/async/traces/attack_pair.clock "$run/attack.vm"
python3 test/async/run.py --bin out --target dvm --all-modes --out "$run/dvm"
python3 test/async/run.py --bin out --target embedded --all-modes --sanitize --out "$run/embedded"

out/dumletc --backend=wasm -o "$run/attack.wasm" test/async/ok/attack_pair.dum
wasm-validate "$run/attack.wasm"
python3 test/async/run.py --bin out --target wasm --all-modes --out "$run/wasm"
python3 test/async/wasm/browser.py

out/dumletc --backend=native-c -o "$run/attack.c" test/async/ok/attack_pair.dum
python3 test/async/run.py --bin out --target native-c --all-modes --out "$run/native"
python3 test/async/run.py --bin out --target arm --all-modes --out "$run/arm"
python3 test/async/run.py --bin out --target arm926 --all-modes --out "$run/arm926"
python3 test/async/native/benchmark.py --out "$run/measure"

out/dumletc --backend=spirv -o "$run/increment.spv" test/async/vulkan/increment.dum
spirv-val --target-env vulkan1.2 "$run/increment.spv"
spirv-dis "$run/increment.spv" -o "$run/increment.spvasm"
python3 test/async/run.py --bin out --target vulkan --out "$run/vulkan"
```

- `--all-modes`는 DVM 기본값과 `--opt=0`, `1`, `2` 각각의 `--regalloc=stack`과 `linear`, O0 SSA 왕복 두 조합을 검사한다. `--verify-ir`를 켜고 `-d`는 별도 O0/stack에서만 사용한다. 차이가 있으면 `--dump-ir`와 `--disable-pass`로 최초 차이를 찾는다.
- 테스트 실행기는 생성·검증·실행을 구분한다. Native는 실제 C 컴파일·링크 명령을 기록한다. Vulkan 1.2는 예시 프로필이며 실제 지원 버전에 맞춰 생성기·검증기·호스트를 통일한다. 플랫폼이나 장치가 없는 경우 미실행 이유를 남긴다. 필수 대상 미실행을 성공으로 집계하지 않는다.
- 각 실행은 `environment.json`, `commands.txt`, `results.json`, `trace.jsonl`, 표준 출력·오류, 해당 대상의 IR·바이너리 해시와 실패 fixture를 남긴다. 시간·메모리 측정은 동일 입력, 빌드 옵션, 예열 횟수, 반복 횟수, 단위를 명시한다.

## 12. 진행 기록과 완료 판정

### 개정 전 확인한 기준선

2026-12-24 Linux x86-64에서 기준 커밋의 임시 복사본을 사용했다. 아래는 **기존 기능**에 대한 확인 결과다. 해당 시점에는 2절 예제와 작업 전환을 구현하기 전이었다.

| 실행한 검사 | 결과 |
|---|---|
| `make -j2 test` | `arr_01` 출력 `100` 확인 |
| `make -f embed/test.mk test` | ASan·UBSan에서 격리, 재개, 한도, 오류, 해제 검사 통과. 샌드박스의 ptrace 제약으로 LeakSanitizer가 중단되어 동일한 테스트를 샌드박스 밖에서 재실행했다. |
| `python3 test/frontend/lexer_test.py out/dumletc` 및 `python3 test/frontend/parser_test.py out/dumletc` | 각각 6건, 21건 통과 |
| 임시 소스의 `--dump-tokens`, `--dump-ast`, `--parse-only` 및 실행 | `async`와 `await`는 식별자다. 두 이름의 정수 변수에 40과 2를 대입해 합계 42를 출력했다. `await a;`는 선언으로 파싱됐고 `async Task main() { await nextFrame(); }`은 구문 오류로 거부됐다. |

두 make 명령은 [빌드 안내](../README.md)에 따라 `RAPIDJSON_INCLUDE`에 로컬 RapidJSON의 `include` 디렉터리를 지정했다.

같은 날 문서명 변경 전후에 `python3 test/grammar/run.py out/dumletc`로 각각 189개 사례가 통과했다. 이는 당시의 기존 문법 확인 기록이다. 새 EBNF 규칙을 추가하면 기대 건수도 갱신한다.

### 2026-12-24 구현 및 검증 결과

`async_await` 분기에서 `72f3975`를 기준으로 작업했다. P0부터 E2까지 아래 표의 지원 범위로 첫 구현을 마쳤다. 1–11절에는 설계 당시의 제안과 당시 소스에 대한 설명도 남아 있다. 현재 사용법과 제약은 이 절과 [README](../README.md), [내장 호스트 안내](../embed/README.md)를 우선한다.

| 단계 | 구현한 경로 | 확인한 동작과 근거 |
|---|---|---|
| P0 | [빌드](../Makefile), [검사 실행기](../test/async/run.py) | Linux x86-64, GCC 15.2, binutils 2.46. 이전 컴파일러와 새 컴파일러로 `arr_01`, `isolation`, ARC `alias_chain`, 리플렉션 `identity`, 문자열 `greet`의 토큰·AST·디버그 정보·IR·VM을 비교했다. 다섯 디렉터리의 파일 차이는 0개였다. 호출 제공자가 필요한 `isolation`은 내장 검사에서 실행했다. |
| P1 | [파서](../dumlet/frontend/ParseDecl.cpp), [식](../dumlet/frontend/ParseExpr.cpp), [AST 검사](../test/frontend/parser_test.py) | 문맥 키워드, 괄호와 전위 연산자 우선순위, 동기 함수에서의 이름 재사용, 제네릭과 클로저를 확인했다. 문법 193건, 렉서 6건, 파서 22건이 통과했다. |
| P2 | [타입 생성](../dumlet/ASTContext.cpp), [의미 검사](../dumlet/TypeChecker.cpp), [오류 입력](../test/async/invalid) | 오류 입력 36개를 출력이 없는 경우와 이전 파일이 있는 경우에 각각 실행했다. 파일·행·열·오류 분류, 이전 VM과 디버그 파일 보존을 검사했다. |
| P3 | [IR](../dumlet/backend/ir/IR.h), [검증기](../dumlet/backend/ir/Verify.cpp), [단위 검사](../test/backend/ir_tests.cpp) | `TaskCreate`, `Await`, `TaskComplete`의 역할과 타입을 확인한다. 잘못된 생성 대상, 대기 타입, 다른 함수의 값, 일반 반환, 잘못된 후속 간선을 거부한다. |
| P4 | [본문 변환](../dumlet/backend/lowering/AstLowerer.cpp), [상태 머신](../dumlet/backend/lowering/Async.cpp), [반복 변환 검사](../test/backend/lowering_tests.cpp) | SSA 전에 루프의 역방향 간선까지 분석한다. `attack`의 두 상태에서 `damage`, 루트에서 `first`를 보존한다. 기준 예제에서 대기 식 5개와 완료 2개가 일반 IR로 바뀌고 드라이버는 한 개다. |
| P5 | [공통 풀](../dvm/dvm_task.c), [C 검사](../test/async/runtime/scheduler.c) | FIFO, 여러 대기자, 타이머 정렬, 자기·순환 대기, 무효 세대, 두 번 완료, 프레임·슬롯·대기자·이벤트 한도, 한 슬롯의 65,535회 재사용 후 폐기를 확인했다. |
| P6 | [로더](../dvm/dvm.c), [FFI](../dvm/dvm_ffi.c), [파서](../dvm/dvm_parser.c) | 새 표식은 `!async_v1`이고 ARC 사용 시 `!arc_v2`가 뒤따른다. 구형 DVM은 새 모듈을 종료 코드 1로 거부했다. 잘린 헤더와 중복·미지원 버전을 거부하고, 동기 프로그램과 ARC 리플렉션 프로그램을 번갈아 로드했다. |
| P7 | [CLI](../dvm/dvmi.c), [내장 실행](../embed/dvm_embed.c), [호스트 검사](../test/async/runtime/embedded.c) | 빈 루트, 한 번 재개, 반복 10,000회, 인스턴스 격리, 재진입, 잘못된 시계, 무한 루프·즉시 완료 대기 반복·연쇄 생성의 한도를 확인했다. |
| P8 | [소유권 변환](../dumlet/backend/lowering/Async.cpp), [수명 검사](../test/async/extended) | 정상·취소·강제 종료 경로, 임시 문자열, ARC와 `clearmem()`, 전역 초기화를 확인했다. `globals.dum`을 `-t`로 두 번 실행하면 기본 출력은 `1010`, `dl -c`로 빌드하면 `1011`이다. |
| P9 | [디버거](../ddb/DebugCommander.cpp), [드라이버 검사](../test/frontend/driver_test.py) | `.obj.json`의 `async_v1`, 두 작업의 핸들, `l`, `n`, `s`, `c`, `p damage`, `p <핸들> damage`를 검사했다. 각 작업의 값은 100→150, 20→70으로 변했고 최종 출력은 220이었다. 드라이버 검사 17건이 통과했다. |
| W1 | [Wasm 출력](../dumlet/backend/wasm/Wasm.cpp) | 공통 변환이 만든 C11을 Clang 21.1.8과 wasm-ld로 wasm32에 링크했다. WABT `wasm-validate` 1.0.36과 Node의 모듈 컴파일을 통과했다. |
| W2 | [Node](../test/async/wasm/host.mjs), [브라우저](../test/async/wasm/browser.html) | Node 22.22.1에서 두 인스턴스의 메모리 분리, Promise 실패, 재초기화 후 늦은 신호, 큰 시각 점프를 검사했다. Firefox의 실제 프레임 콜백과 Promise에서 `220-123`을 수신했다. |
| N1 | [C11 출력](../dumlet/backend/native/Native.cpp), [호스트](../test/async/native/host.c) | 생성한 C와 공통 스케줄러를 Linux 실행 파일로 링크했다. 기본·O1·O2에서 공통 예제의 출력과 작업 이벤트 순서를 DVM에 대조했다. |
| N2 | [크로스 빌드](../test/async/native/toolchain.py), [측정](../test/async/native/benchmark.py) | ARM EABI 하드플로트와 ARM926EJ-S 소프트플로트 실행 파일을 QEMU 10.2.1에서 실행했다. 세 환경의 측정 78개 조합과 한도 경계를 아래에 기록했다. |
| V1 | [Vulkan 호스트](../test/async/vulkan/host.c), [제출 예제](../test/async/vulkan/submit.dum) | 참조 셰이더 제출 후 CPU 작업, fence 확인과 읽기, 스크립트 소비 1회를 확인했다. 두 제출의 완료를 역순으로 전달했고 파괴 뒤 늦은 완료도 검사했다. 제출 실패와 장치 손실은 모의 입력이다. |
| V2 | [셰이더 변환](../dumlet/backend/spirv/Compute.cpp), [증가 연산](../test/async/vulkan/increment.dum) | Dumlet에서 만든 셰이더로 같은 호스트를 실행했다. 길이 0·1·63·64·65·10,000의 결과와 경계 검사값이 일치했다. 잘못된 레이아웃, 재귀, 호스트 호출, 미지원 대기와 보조 파일 출판 실패를 검사했다. |
| G1 | [프레임 커널](../test/async/vulkan/frames.dum) | 10,000개 원소에 프레임 0·0·1·1·2·3·4를 전달했다. 각 단계의 증가량 +1, +11, +111과 완료 유지, 중복 제출, 절반이 이미 완료된 입력을 CPU 계산과 대조했다. |
| E1 | [결과 타입과 참조](../test/async/extended) | 불리언, 부동소수점, 문자열 복수 소비자, 호출 인자 중 대기, 객체·배열 결과와 취소 시 보유값 정리를 검사했다. |
| E2 | [메서드](../test/async/extended/method.dum), [클로저](../test/async/extended/closure.dum), [이벤트](../test/async/runtime/events.dum) | 가상 호출의 수신자 보존, 제네릭 구체화, 정수 캡처, 같은 키의 여러 대기자, 장면 교체, 개별 취소와 취소된 결과의 전파를 확인했다. |

### 실제 지원 범위와 ABI

- **DVM**에서 작업 핸들은 32비트이며 상위 16비트는 세대, 하위 16비트는 슬롯이다. 초기화된 지역변수와 비동기 매개변수에 저장할 수 있다. 작업을 전역·필드·배열에 보관하거나 클로저가 직접 캡처하는 패턴, `Task<void>`, 중첩 `Task`는 거부한다. 일반 문자열은 두 메모리 관리 모드에서 지원한다. 객체·배열을 대기 너머로 보존하는 경우 `-r`을 사용한다.
- **실행기**는 [연산 번호](../dvm/dvm_task.h)에 따라 내부 슬롯 18의 `da_v1(op,a,b,c)`를 호출한다. 입력은 EDI, ESI, EDX, ECX 순서의 네 단어이고 결과는 EAX다. `CREATE(kind,fields,0)` 뒤 필드를 기록하고 `PUBLISH(h,0,0)`로 공개한다. `READ(h,index,0)`, `WRITE(h,index,bits)`, `BIND(h,index,task)`가 필드에 접근한다. `AWAIT(h,target,pc)`는 즉시 결과를 읽을 수 있으면 1을 돌려준다. `RESULT(h,0,0)`가 결과를 읽고 `FINISH(h,bits,kind)`가 결과를 공개한다. 스칼라 결과의 타입은 컴파일러가 관리하며 관리되는 결과에는 문자열·객체 태그를 기록한다. 부동소수점은 비트 패턴을 보존한다.
- **수명과 한도**는 인스턴스별로 관리한다. 기본 상한은 레코드 65,535개, 프레임 필드 합계 16 MiB, 대기자 65,535개, 수신 후 처리 전인 신호 4,096개다. 내장형에서는 호스트의 전체 메모리 한도가 먼저 적용될 수 있다. 준비·대기 중인 작업에 `cancel(t)`를 호출하면 등록을 해제하고 공유되지 않는 타이머·이벤트를 정리한다. 자식 작업은 독립적으로 계속된다. 이미 종료된 작업의 취소는 거짓이다. 취소된 작업의 결과를 읽으면 인스턴스가 실패한다. 치명적 오류가 발생하면 실행을 종료하고 인스턴스 파괴 시 저장소 전체를 반환한다. 사용자 소멸자 실행은 보장하지 않는다.
- **호스트 이벤트**는 단일 소유 스레드에서 tick 사이에 전달한다. `waitKey(k)`는 하위 31비트, `waitAnimation(k)`는 최상위 비트도 설정한다. 음수 키는 거부한다. 같은 키를 기다리는 여러 작업에는 등록 순서대로 토큰을 하나씩 조회·전달한다. 이전 인스턴스의 토큰과 중복 신호는 무시한다. `submitIncrement(n)`은 샘플 공급자 `da_submit_increment`를 바인딩한 내장 호스트에서 사용한다.
- **Native C와 Wasm**은 스칼라 결과, 조건·반복, 직접 호출, 정수 출력 `printf("%d", n)`, 타이머, 취소와 호스트 이벤트를 지원한다. 임의의 호스트 FFI, 가상·간접 호출, 관리되는 문자열·객체는 이식 대상에서 제한한다. [C 헤더](../dvm/dumlet_native.h)의 `dumlet_init`, `dumlet_tick`, `dumlet_request`, `dumlet_post_event`, `dumlet_error`, `dumlet_destroy`를 사용한다. tick 결과는 0 대기, 1 종료, -1 오류다. C는 링크 단위마다 한 인스턴스, Wasm은 모듈 인스턴스마다 개별 선형 메모리와 최대 64 MiB를 사용한다. Wasm 호스트가 `env.dumlet_output`과 `env.dumlet_trace`를 제공한다. 64비트 인수는 JS BigInt이고 브라우저 시각은 시작 이후 경과한 밀리초를 내림해 전달한다.
- **Vulkan 1.2**에서 `@compute void`와 `@computeFrames async Task`의 인자는 `(int[] src, int[] dst, int index, int count)`다. 로컬 크기는 64×1×1이고 set 0의 binding 0과 1에 입력과 출력을 둔다. 프레임 커널은 binding 2에 상태도 둔다. 푸시 상수는 32비트 부호 없는 정수 세 개로 원소 수, 프레임, 시작 오프셋 순이다. 호스트는 `.layout.json`을 대조하고 상태를 0으로 초기화해야 한다. 쓰기는 자기 원소로 제한된다. 프레임 커널의 유일한 대기는 `await nextFrame()`이다. GLSL 중간 코드를 glslang으로 컴파일하고 `spirv-val`로 검증한 뒤 바이너리와 레이아웃을 함께 출판한다.

### 검사 집계와 측정값

`make test-linux`의 최종 종료 코드는 0이다. 기존 언어 159건, ARC 9모드별 72건, 백엔드 cross 216건과 roadmap 180건, 리플렉션 630건, 문자열 702건, 표준 라이브러리 450건이 통과했다. IR·lowering·기계 명령 C++ 단위 검사도 함께 실행했다. 내장 검사에 ASan·UBSan·LeakSanitizer를 적용할 때는 ptrace 제약이 없는 Linux 호스트를 사용했다.

| 비동기 검사 대상 | 통과한 조합 | 검사 내용 |
|---|---:|---|
| DVM | 359 | 정상 예제 21개 × 12개 모드, 오류·출력 보존 72건, 확장 예제 9개 × 2개 모드, 실행 오류·헤더·시계·반복 검사 |
| 내장 DVM | 283 | 정상·확장 예제와 스케줄러, 예산, 호스트 콜백, 반복 파괴, 동기·비동기 혼합 로드. 별도 sanitizer 실행에서도 283건 통과 |
| x86-64 네이티브 C | 77 | 공통 출력·이벤트, 동적 오류 4종, 외부 이벤트 성공·실패 및 미지원 진단 |
| ARM 하드플로트 | 77 | 정적 ARM ELF, QEMU user mode |
| ARM926EJ-S | 77 | `-mcpu=arm926ej-s -mfloat-abi=soft`, QEMU `-cpu arm926` |
| wasm32 | 77 | WABT 검증, Node 인스턴스 두 개, 이벤트 순서와 오류 대조 |
| Vulkan | 10 | 독립 호스트 제공자 요구, 참조·생성·프레임 셰이더, 출력 보존, 음성 검사 |
| 합계 | **960** | 같은 소스의 모드·대상별 실행을 포함한다. sanitizer 재실행, Firefox와 성능 측정은 합계에서 제외했다. |

**메모리와 시간**은 [측정 코드](../test/async/native/benchmark.c)에서 매 프레임 깨어나는 작업 1,000개를 16회 재개한 사례다. 예열 1회 후 21번 실행해 tick 357개를 모았다. 모든 행에서 최대 준비 큐는 1,000개, 동시에 사용한 레코드는 2,000개, 생성·완료는 각각 17,001건이다.

| 실행 환경 | 풀 | 중앙값 µs | p95 µs | 풀 예약 B | 활성 필드 최대 B | 예열 스택 추정 B |
|---|---|---:|---:|---:|---:|---:|
| x86-64 | 동적 | 72.549 | 76.531 | 176200 | 16008 | 6968 |
| x86-64 | 사전 할당 | 84.631 | 88.007 | 208200 | 16008 | 6968 |
| QEMU ARM | 동적 | 1347.015 | 1394.350 | 168176 | 16008 | 5624 |
| QEMU ARM | 사전 할당 | 1335.518 | 1385.220 | 200176 | 16008 | 5624 |
| QEMU ARM926 | 동적 | 1264.167 | 1580.925 | 168176 | 16008 | 5640 |
| QEMU ARM926 | 사전 할당 | 1266.627 | 1308.215 | 200176 | 16008 | 5640 |

동적 풀의 예약량에는 레코드와 만료 정렬용 배열이 들어가며 활성 필드 메모리는 별도다. 사전 할당 풀은 필드 영역도 예약량에 포함한다. 스택은 예열 스레드의 1 MiB 메모리를 일정한 값으로 채워 실행 후 변경 범위를 확인했다. 스레드 시작 코드와 libc가 포함된다. 할당기 내부 비용과 전체 프로세스 RSS는 이 표에서 측정하지 않았다.

작업 10·100·1,000개로 대기, 일시 만료, 반복 재개, 동기 호출 깊이 16을 나누고 1,001개 한도 초과를 추가했다. 레코드 상한은 2,000개, 프레임 필드 예산은 16 MiB, 비교용 tick 목표는 16 ms로 두었다. 세 실행 환경과 두 할당 방식을 합친 **78개 조합**이 예상대로 동작했다. QEMU의 시간은 해당 Linux 호스트의 에뮬레이션 측정값이다.

**Vulkan 실측**에는 NVIDIA GeForce RTX 5060, 드라이버 595.112.07, `VK_LAYER_KHRONOS_validation`을 사용했다. 검증 오류는 없었다. 프레임 예제의 상태 버퍼는 원소당 6단어, 총 240,000 B다. 7회 제출과 동기화·CPU 읽기·검사까지 합친 한 번의 관측값은 전체 활성 61.868 ms, 절반 완료 42.631 ms였다. 셰이더 단독 시간이나 반복 측정 평균으로 해석할 수 없다.

### 재현 환경과 후속 확인

[검사 실행기](../test/async/run.py)는 실행할 때마다 지정한 출력 경로 안에 고유 디렉터리를 만든다. `environment.json`, `commands.txt`, 표준 출력·오류와 종료 코드가 있는 `results.jsonl`, 집계 `results.json`, `sha256.json`을 확인한다. 공통 실행 사례는 `trace.jsonl`에서 생성 순번, 프레임, 시각, 함수, 상태, 이벤트 순서를 비교한다. 결과값은 표준 출력과 별도로 대조한다.

Linux 빌드에는 RapidJSON 헤더가 필요하다. 이 작업에서는 `make -j5 RAPIDJSON_INCLUDE=../nexwin/external/grapi-base/external/rapidjson/include test-linux`를 실행했다. 다른 환경에서는 해당 경로를 로컬 헤더 경로로 바꾼다. 선택 대상 검사에는 Clang, Node, WABT, Firefox, Vulkan 로더·장치가 필요하다. 이번 Ubuntu 환경에서는 아래와 같이 크로스 도구를 `out` 안에 풀었다. 기본 DVM 빌드에는 이 단계가 필요 없다.

```bash
mkdir -p out/async-tools/debs
(
    set -e
    cd out/async-tools/debs
    apt-get download lld-21 wasi-libc libclang-rt-21-dev-wasm32 qemu-user \
        libc6-dev-armhf-cross libc6-armhf-cross libgcc-15-dev-armhf-cross libgcc-s1-armhf-cross \
        libc6-dev-armel-cross libc6-armel-cross libgcc-15-dev-armel-cross libgcc-s1-armel-cross \
        spirv-tools glslang-tools libvulkan-dev vulkan-validationlayers vulkan-tools
    for file in *.deb; do dpkg-deb -x "$file" ../sysroot; done
)
export PATH="$PWD/out/async-tools/sysroot/usr/bin:$PATH"
```

[11.3절](#113-대상별-검사-명령)의 명령으로 대상별 검사를 실행한다. 컴파일러에서 사용하는 경로는 `DUMLET_RUNTIME`, `DUMLET_CLANG`, `DUMLET_WASI_SYSROOT`, `DUMLET_WASM_VALIDATE`, `DUMLET_GLSLANG`, `DUMLET_SPIRV_VAL`로 조정할 수 있다. ARM 테스트는 `DUMLET_ARM_TOOLS` 아래에 크로스 도구와 sysroot를 찾는다. 디렉터리를 지정하지 않으면 저장소의 `out/async-tools/sysroot/usr`를 쓴다.

**해결한 문제**로는 공백이 포함된 테스트 출력 경로를 make가 여러 대상으로 분리하던 문제와, 반복 대기 시 마지막 사용이 끝난 임시 핸들이 다음 작업 생성까지 남던 문제가 있다. 첫 문제는 고정된 빌드 대상과 인용된 출력 경로로 고쳤다. 두 번째 문제는 마지막 사용 뒤 참조를 내리도록 수정했다. 이후 같은 2,000레코드 상한에서 1,000개가 정상 종료되고 1,001개가 의도한 한도 오류를 냈다.

**후속 환경 검증**에는 물리 ARM 보드의 시간·RAM 실측과 Windows MSBuild·CI 실행이 남는다. Windows 프로젝트, 단위 검사 링크 목록, CI 설정은 갱신했다. 실제 브라우저의 탭 비활성화와 재활성화는 자동화하지 않았다. 같은 프레임 반복과 큰 시각 점프는 수동 시계 검사에서 다뤘다. GPU 코드는 계산 셰이더 예제와 단일 연산 공급자를 대상으로 하며 장치별 리소스 관리는 호스트가 맡는다.
