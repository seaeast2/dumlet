# Dumlet 조상 클래스 메서드 명시 호출 개발 계획

**상태** 구현 및 검증 완료 · 2026-12-13 · `fa5e213` → `d8048b9`

## 1. 목표와 범위

`클래스명.함수명(인자)`로 현재 객체에서 실행할 조상 클래스의 메서드를 지정한다. `C extends B`, `B extends A`일 때 `C` 안에서 `A.hello()`와 `B.hello()`를 구분해 쓸 수 있다. 호출자가 상속 단계 수를 세거나 중간 클래스의 협조를 얻을 필요가 없다. `super`는 예약어에서 제거한다.

```dum
void printf(string s);
class A {
    void hello() { printf("A"); }
}
class B extends A {
    void hello() { printf("B"); }
}
class C extends B {
    void hello() {
        A.hello();
        B.hello();
        printf("C");
    }
}
int main() {
    C c = new C();
    c.hello();
    delete c;
    return 0;
}
```

구현 후 기대 출력은 **`ABC`**다. `B.hello();`를 지우면 `AC`가 된다. 부모 메서드를 자동으로 호출하거나 상속 경로상의 모든 구현을 순회하지 않는다.

이번 범위는 **이름이 있는 인스턴스 메서드 호출**이다. `A.field` 필드 접근, `A.hello` 메서드 값 추출, `A::hello()`, `obj.A.hello()`로 임의 객체의 조상을 선택하는 문법, 정적 메서드, 인터페이스 구현 지정, 생성자·소멸자 및 연산자 함수의 클래스 지정 호출은 추가하지 않는다. [부모 생성자 자동 호출](../test/class_06.dum)과 소멸 순서는 유지한다.

## 2. 호출 규칙

### 2.1 어떤 구현을 실행하는가

호출문을 작성한 클래스가 `C`이고, 실행 중인 객체가 `C` 또는 그 자식이라고 가정한다. `A`, `B`와 같은 이름의 값은 현재 범위에 없다.

| 표현 | 탐색과 실행 |
| --- | --- |
| `hello()`, `this.hello()` | 기존 인스턴스 호출 규칙을 유지한다. 실제 객체의 VTable에서 구현을 선택한다. |
| `obj.hello()` | 기존처럼 `obj`를 평가하고 그 객체의 VTable을 사용한다. |
| `A.hello()` | `A`를 기준으로 선택한 구현을 현재 `this`에 직접 호출한다. `B`와 `C`의 재정의는 건너뛴다. |
| `B.hello()` | `B`에 해당 구현이 있으면 그것을 호출한다. `B`가 `A`의 구현을 그대로 상속했다면 `A.hello`를 호출한다. |
| `C.hello()`, `Other.hello()` | 자기 자신, 자손, 형제, 무관한 클래스는 지정할 수 없다. |
| `A.make().hello()` | `A.make()`만 직접 호출한다. 반환 객체의 `hello()`는 일반 호출이다. |

**클래스명은 탐색 시작점을 고정한다.** `C`와 `B` 사이에 새 클래스가 들어와도 `B.hello()`의 탐색은 `B`에서 시작한다. 반면 `B`가 그동안 상속만 하던 메서드를 새로 재정의하면 다시 컴파일한 `B.hello()`는 새 구현을 호출한다. 항상 `A`의 구현을 원하면 `A.hello()`라고 쓴다.

**직접 호출의 효과는 해당 호출 한 곳에만 적용한다.** 예를 들어 `A.run()`의 본문이 `this.hello()`를 호출한다면 다음 코드는 `C`를 출력해야 한다. `this`의 주소나 VTable을 교체하면 이 동작이 깨진다.

```dum
void printf(string s);
class A {
    void run() { this.hello(); }
    void hello() { printf("A"); }
}
class C extends A {
    void hello() { printf("C"); }
    void test() { A.run(); }
}
int main() {
    C c = new C();
    c.test();
    delete c;
    return 0;
}
```

### 2.2 클래스명과 변수명의 구분

1. 호출 대상이 단일 식별자와 메서드 이름으로 이루어진 `X.f(...)`인지 검사한다. 대문자로 시작하는지에 의존하지 않는다.
2. 기존 이름 탐색 순서에서 `X`가 지역 변수, 매개변수, 필드, 캡처한 변수 또는 전역 변수에 바인딩되면 **값이 우선**한다. 같은 이름의 조상 클래스가 있어도 기존 객체 호출을 유지한다. 값에 `f`가 없으면 해당 오류를 보고하고 클래스 호출로 재시도하지 않는다.
3. 값이 없고 `X`가 클래스라면 소스에서 이 호출을 감싼 인스턴스 메서드의 소속 클래스부터 부모 연결을 확인한다. 직계 부모 이상만 허용한다. 전역 함수, 전역 초기화식처럼 수신 객체가 없는 위치는 거부한다. 미등록 이름, 열거형 상수, 함수형 필드의 기존 처리 경로도 보존한다.
4. 클로저 안에서는 바깥 인스턴스 메서드의 클래스와 캡처한 `this`를 사용한다. 합성된 클로저 클래스의 부모나 호출 당시의 런타임 타입을 탐색 기준으로 삼지 않는다. 클래스명 자체는 캡처하지 않는다.
5. `super`가 일반 식별자가 되면 `int super = 1;`도 유효하다. `super.hello()`에 특별한 의미는 없다. 해당 이름의 값이나 클래스가 없으면 일반 이름 해석 오류다. 향후 `static`을 추가할 때 기존 클래스 지정 호출이 조용히 다른 대상으로 바뀌지 않도록 동일 시그니처 충돌 정책을 먼저 정한다.

### 2.3 재정의, 오버로드, 제네릭

- 지정한 클래스에서 최상위 부모 방향으로 후보를 수집한다. 같은 시그니처의 재정의는 지정 클래스에 가장 가까운 것 하나만 남기고, 인자 타입이 다른 오버로드는 함께 보존한다. 반환 타입으로 후보를 구분하지 않는다.
- 기존 인자 개수·타입 및 암시적 변환 규칙을 적용한다. 숨은 `this`는 사용자 인자에서 제외한다. 정확히 일치하는 일반 메서드를 변환이 필요한 일반 메서드보다 우선한다. 일반 메서드가 적용되지 않으면 기존 제네릭 함수 추론을 사용한다. 같은 우선순위에서 최선의 대상을 하나로 결정할 수 없으면 후보를 표시하고 거부한다.
- 예를 들어 `A.f(int)`, `B.f(float)`가 있고 `B extends A`이면 `B.f(10)`은 `A.f(int)`, `B.f(1.5f)`는 `B.f(float)`다. `B`가 `f(int)`도 재정의하면 첫 호출만 `B.f(int)`로 바뀐다.
- `Child extends Base<int>`에서는 `Base.read()`를 실제 상속 경로의 `Base<int>`에 연결한다. 소스의 타입 이름과 인스턴스화된 선언의 연결을 사용한다. 문자열에서 `<...>`를 잘라 비교하지 않는다. `Base<int>.read()` 같은 식의 명시적 타입 인자 문법은 추가하지 않는다.

## 3. 변경 전 구현 조사

기준 커밋의 x64 Debug 도구로 첫 예제를 확인했다. `--parse-only`는 성공했고 `--dump-ast`에 `FuncCallNode → MemberRefNode(hello) → VariableNode(A 또는 B)`가 기록됐다. 일반 컴파일은 10행과 11행에서 각각 `A`와 `B`의 변수 정의를 찾지 못해 종료 코드 1을 반환했다. 따라서 기존 호출 구문을 유지하고 의미 분석에서 클래스 지정을 구분한다.

| 위치 | 현재 동작과 구현 시 주의점 |
| --- | --- |
| [ParseExpr.cpp](../dumlet/frontend/ParseExpr.cpp) | `ParseSelectors`와 `ParseInvocation`이 이미 점 표기와 인자를 파싱한다. 구문 분석 단계에서 변수와 클래스를 추측하지 않는다. |
| [LocalResolver.cpp](../dumlet/LocalResolver.cpp) | `Visit(FuncCallNode*)`가 멤버의 왼쪽을 먼저 값으로 해석한다. 값 탐색 실패로 예외가 나기 전에 클래스 지정 여부를 판별해야 한다. |
| [Decl.cpp](../dumlet/Decl.cpp) | `GetAllMethods()`는 먼 조상부터 추가한다. `DeduceFuncImpl`이 처음 맞는 후보를 반환하면 `B.hello()`에 `A.hello`가 연결될 수 있다. 기존 가상 호출은 VTable이 이를 보정하지만 직접 호출은 선택한 선언 그대로 실행한다. |
| [Expr.h](../dumlet/Expr.h), [Expr.cpp](../dumlet/Expr.cpp) | `FuncCallNode`가 대상 선언과 인자를 보관한다. `Clone()`의 복사와 자식 노드 재연결, 제네릭 재해석에 주의한다. |
| [TypeChecker.cpp](../dumlet/TypeChecker.cpp), [ClosureResolver.cpp](../dumlet/ClosureResolver.cpp) | 타입 검사가 멤버의 수신 식도 방문한다. 분석 후 수신 식에 미해결 클래스명 변수를 남기면 안 된다. |
| [AstLowerer.cpp](../dumlet/backend/lowering/AstLowerer.cpp) | `Body::call`은 일반 메서드에 `methodSlot`을 사용하고 직접 호출은 `b.call`로 내린다. 두 경로가 인자 처리와 수신 객체 수명 보호를 공유한다. |

## 4. 구현 순서

### 1단계. 기준선과 구문 호환성

- [x] 변경 전 네 빌드의 실행 결과와 기존 159개 프로그램의 토큰·AST를 보관한다. 첫 예제의 구문 분석 성공과 일반 컴파일 실패를 기록한다.
- [x] [Token.h](../dumlet/frontend/Token.h)와 [Lexer.cpp](../dumlet/frontend/Lexer.cpp)에서 `SUPER`를 제거한다. [렉서 검사](../test/frontend/lexer_test.py)와 [어휘 검사](../test/grammar/lexical.py)에서 `super`를 일반 식별자로 검증한다. 보관용 [dumlet.g4](../dumlet.g4)는 유지한다.
- [x] [문법 문서](2026-12-12_Dumlet_문법_completed.md)의 예약어와 호출 설명을 갱신한다. 새 구문 규칙을 만들지 않고 기존 멤버 호출의 의미를 설명한다. [문법 검사 문서](../test/grammar/README.md)와 README의 규칙 수는 실제 검사 결과에 맞춘다.

### 2단계. 바인딩과 호출 대상 결정

- [x] [LocalResolver.cpp](../dumlet/LocalResolver.cpp)에 값 바인딩과 타입 지정을 구분하는 분기를 추가한다. 탐색만으로 캡처를 만들거나 인자를 두 번 방문하지 않는다. 일반 호출의 이름 탐색·오류를 그대로 유지한다.
- [x] 조상 여부는 현재 클래스의 `GetBaseClass()`부터 선언 단위로 비교한다. 기존 `IsBaseClassOf`는 호출한 객체의 부모들을 순회하므로 인자 방향을 단위 검사로 고정한다. 클래스가 아닌 타입, 자기 자신, 잘못된 수신 문맥은 대상 선택 전에 거부한다.
- [x] 지정 클래스부터 `GetOwnMethods()`와 `GetOwnGenericMethods()`를 따라가며 2.3의 후보 집합을 만든다. 재정의 판정은 기존 VTable의 시그니처 규칙과 일치시킨다. 일반 호출의 후보 순서를 전역으로 뒤집지 않는다. 클래스 지정 호출이 실패해도 전역 함수, 클로저 필드, 실제 객체의 재정의로 대체하지 않는다.
- [x] `FuncCallNode`에 클래스 지정 여부와 지정한 클래스 선언을 기록한다. `GetFuncDecl()`에는 선택한 실제 구현을 둔다. 예를 들어 `B`가 `A.f`를 상속했다면 지정 클래스는 `B`, 구현 소유자는 `A`다. 단순히 선언 소유자가 부모라는 이유로 일반 호출까지 직접 호출로 바꾸지 않는다.
- [x] 의미 분석 후 멤버 수신 식을 현재 `this` 또는 이를 캡처한 식으로 연결한다. 원래 클래스명과 메서드의 소스 위치를 진단용으로 보존한다. [타입 검사](../dumlet/TypeChecker.cpp), [클로저 변환](../dumlet/ClosureResolver.cpp), [AST 복제](../dumlet/Expr.cpp)에서 형 변환, 중첩 호출과 특수화별 재바인딩을 확인한다.

### 3단계. 코드 생성과 수명

- [x] [Body::call](../dumlet/backend/lowering/AstLowerer.cpp)에서 클래스 지정 호출만 가상 슬롯 조회를 생략하고 `b.call(program.function(target), ...)`로 보낸다. 수신 객체는 기존 인자 규약에 따라 한 번 전달한다. 별도 조상 객체 생성, VTable 포인터 교체, 새 VM 명령어는 필요 없다.
- [x] 기존 `pin(self)`, `arguments`, 호출, `unpin(self)`의 순서와 반환값 보호를 유지한다. 인자 평가 횟수, 부작용, 호출 중 `clearmem()`, 반환 참조의 소멸 시점에 변화가 없는지 확인한다.
- [x] [IR 검증기](../dumlet/backend/ir/Verify.cpp)로 인자와 시그니처를 검사한다. 최적화 전 IR에서 해당 호출 지점의 `Call`과 실제 대상 심볼을 확인한다. 일반 호출은 `CallIndirect`를 유지한다. 최적화 후에는 호출 명령의 개수보다 출력과 수명 동등성을 우선한다.

### 4단계. 진단과 문서

- [x] 미등록 이름은 기존 진단을 사용한다. 수신 객체 없음, 자기 자신·무관한 타입·인터페이스 지정은 클래스명 위치에 표시한다. 대상 없음, 인자 불일치, 모호한 오버로드는 메서드명 위치에 지정 클래스와 후보 시그니처를 함께 표시한다.
- [x] [README](../README.md)의 클래스·상속 예제, 기능 지원 현황, 미구현 목록을 구현 완료 후 함께 수정한다. `super`를 향후 구현 항목에서 빼고, 명시 호출과 가상 호출의 차이 및 이름 충돌 규칙을 설명한다.

## 5. 검증과 완료 기준

### 기능별 검사

신규 사례는 `test/backend/ancestor_calls/` 아래에 두고 전용 실행기를 [suite.py](../test/backend/suite.py)에 연결한다. 기존 비교 도구는 `test` 바로 아래의 파일 159개를 기준으로 삼는다. 프런트엔드 테스트 메서드를 추가하면 `suite.py`의 건수 검사도 갱신한다.

| 사례 | 기대 결과 |
| --- | --- |
| 첫 예제, 중간 단계 생략, `B`의 재정의 제거 | 각각 `ABC`, `AC`, `AAC` 출력 |
| 두 번째 예제와 더 깊은 자손 | `A.run()` 안의 가상 호출은 실제 객체의 재정의를 실행한다. `C`의 메서드를 물려받은 자손에서도 지정한 조상은 바뀌지 않는다. |
| 동일 객체와 인자 평가 | 부모가 변경한 필드가 자식에 보인다. 부작용이 있는 인자와 수신 식은 한 번씩만 평가한다. 반환 객체를 통한 연쇄 호출도 실행한다. |
| 오버로드·제네릭 | 2.3의 정수·실수 예제, 서로 다른 타입으로 특수화한 부모, 타입을 추론하는 조상 메서드를 검사한다. 선언 순서를 바꿔도 선택 결과가 같다. |
| 이름 충돌과 기존 문법 | 클래스와 동명인 변수·매개변수·필드·캡처는 값으로 호출한다. 일반 필드, 열거형, 클로저 필드, 인터페이스 호출, `obj.operator&(x)`가 유지된다. |
| 오류 | 전역 호출, 자기 자신·자손·무관한 클래스·인터페이스 지정, 누락·모호한 대상, 인자 불일치, 생성자 직접 호출, 클래스명으로 필드 읽기를 거부한다. 잘못된 입력의 위치와 종료 코드, 새 VM 파일 미생성을 확인한다. |
| 예약어 변경 | `int super = 1;`을 허용한다. 선언 없이 쓴 `super.hello()`와 `super()`는 부모 호출로 처리하지 않는다. |
| ARC와 클로저 | 바깥 메서드가 반환된 뒤 클로저가 조상 구현을 호출한다. 호출 도중 마지막 외부 참조 해제, 수거, 참조 반환을 검사한다. ARC를 켠 정상 종료에서 할당·반납 수 일치, 미반납·잘못된 반납 0건을 확인한다. |
| 디버거와 IR | `-d`에서 지정한 구현의 중단점과 호출 스택을 확인한다. `--verify-ir --dump-ir=새폴더`로 일반 호출과 직접 호출의 대상, 수신 인자를 대조한다. |

### 회귀 검사 절차

저장소 루트에서 실행한다. 아래 폴더는 실행마다 새 경로를 사용한다. 변경 전 네 구성을 빌드한 상태에서 먼저 기준선을 만든다. [기존 검증 기록](2026-12-12_Dumlet_ARC와_SSA_기반_백엔드_최적화_개발계획_completed.md#회귀-검사-내역)의 151개 통과와 기존 실패 8개를 입력별로 대조한다. 기준 생성 시 기존 실패로 종료 코드 1이 나올 수 있으므로 159개 결과의 완전성과 실패 원인을 확인한다.

```powershell
$builds = 'x64Debug', 'x64Release', 'Win32Debug', 'Win32Release'
foreach ($build in $builds) {
    python test/backend/compare.py --bin $build --out test/tmp/ancestor-before --jobs 4
}
python test/frontend/snapshots.py x64Debug/dumlet.exe test/tmp/ancestor-snapshots
```

변경 후 네 구성의 솔루션과 [ARC 계측기](../test/backend/arc/README.md)를 다시 빌드하고 다음 명령으로 검사한다. `--reference`는 위에서 생성한 DVM 기준 폴더에 맞춘다.

```powershell
python test/backend/suite.py --bin x64Debug x64Release Win32Debug Win32Release --baseline test/tmp/ancestor-before --reference dvm/0-stack --snapshots test/tmp/ancestor-snapshots --out test/tmp/ancestor-after --jobs 4
```

- [x] 신규 정상·오류 사례가 네 빌드에서 모두 통과한다. 실행 사례는 [기존 9개 모드](../test/backend/integration.py)에서 비교하고 디버그 검사는 O0·stack에서 실행한다.
- [x] 기존 159개 입력에서 새 실패나 누락이 없다. 토큰·AST 차이는 예약어 변경으로 설명되는 경우만 검토해 기록한다. 문법, 연산자, ARC, SSA, 디버거 검사를 통과한다.
- [x] 구현 전후 커밋, 사용한 명령, 빌드별 건수, 대표 IR과 실제 출력, 남은 제약을 이 문서에 추가하고 완료된 항목만 체크한다.

## 6. 구현 및 검증 기록

기준 커밋은 `fa5e213`, 컴파일러와 회귀 검사를 추가한 커밋은 `d8048b9`다. 3절의 조사 결과는 변경 전 동작을 설명한다.

### 구현

- [LocalResolver](../dumlet/LocalResolver.cpp)의 `BindAncestor`는 보이는 값이 없을 때만 클래스 선언을 찾는다. 인스턴스화한 클래스가 참조하는 원본 선언(`sourceDeclaration`)을 부모 체인에서 비교한다. 클로저에서는 바깥 메서드의 수신 객체를 캡처한다. 캡처용 합성 생성자의 매개변수에 원래 지역 변수의 `local` 소유권이 복사되던 문제도 수정했다.
- [ResolveAncestor](../dumlet/OperatorResolver.cpp)는 지정한 클래스부터 후보를 모아 재정의를 거르고 인자별 변환 순위를 비교한다. 제네릭 메서드의 `Box<T>`와 `Box<U>`는 타입 매개변수의 선언 순서가 같으면 같은 시그니처로 본다. 선택된 특수화만 생성하고 중복 사용 시 재활용한다.
- [FuncCallNode](../dumlet/Expr.h)의 `qualifiedAncestor`는 소스가 지정한 클래스, `GetFuncDecl()`은 실제 구현이다. [C++ 단위 검사](../test/backend/lowering_tests.cpp)는 두 선언이 다른 경우와 복제 결과를 확인한다. [코드 생성기](../dumlet/backend/lowering/AstLowerer.cpp)는 이 표시가 있는 호출에서만 가상 슬롯 탐색을 생략한다.

### 실행 결과와 IR

[dispatch.dum](../test/backend/ancestor_calls/dispatch.dum)의 x64 Debug `0-stack` 결과에서 위치 정보와 무관한 명령을 생략했다. `C.hello`의 두 호출은 같은 수신 객체 슬롯 `s0`을 사용한다. `main`의 `c.hello()`는 가상 호출로 남는다.

```text
v1:Ptr = LoadSlot s0
Call A.hello.v v1
v2:Ptr = LoadSlot s0
Call B.hello.v v2

CallIndirect v12 v7
```

디버거에서 3행에 중단점을 걸었을 때 호출 스택은 `main.i → C.hello.v → A.hello.v`였고 계속 실행하면 `ABC`가 출력됐다.

| 검사 | 실제 출력 | 확인한 동작 |
| --- | --- | --- |
| [inherited](../test/backend/ancestor_calls/inherited.dum) | `AACAC` | `B`가 상속한 구현을 두 번 호출한 `AAC`와 중간 단계를 생략한 `AC` |
| [virtual](../test/backend/ancestor_calls/virtual.dum) | `C` | `A.run()` 안의 `this.hello()`가 자식 구현 호출 |
| [effects](../test/backend/ancestor_calls/effects.dum) | `C6P6N1` | 같은 필드 갱신, 반환 객체의 가상 호출, 인자 한 번 평가 |
| [specialization](../test/backend/ancestor_calls/specialization.dum) | `123` | 두 자식 특수화와 중첩 제네릭 매개변수의 재정의 |
| [closure](../test/backend/ancestor_calls/closure.dum) | `V24D12E0` | 메서드 종료 후 클로저가 같은 객체로 두 번 호출 |
| [lifetime](../test/backend/ancestor_calls/lifetime.dum) | `D1V7I7` | 마지막 외부 참조 해제 후 수신 객체와 반환 객체의 소멸 순서 |

### 재현 방법

Visual Studio 2022의 v143 도구 집합을 사용했다. 5절의 기준선과 스냅샷을 생성한 뒤 아래와 같이 구성별로 빌드했다. `$include`는 `rapidjson/document.h`를 포함하는 디렉터리다. 계측기와 단위 검사는 대상 아키텍처에 맞춘 개발자 명령 프롬프트에서 실행한다.

```powershell
# 예시 구성. 솔루션 플랫폼 x86의 출력 폴더 이름은 Win32로 시작한다.
$build = 'x64Debug'
MSBuild.exe dumlet.sln /t:Build /p:PlatformToolset=v143 /p:Configuration=Debug /p:Platform=x64 "/p:RapidJsonIncludeDir=$include" /m:4
test\backend\arc\build_probe.cmd $build
test\backend\unit.cmd $build
python test/backend/suite.py --bin $build --baseline test/tmp/ancestor-before --reference dvm/0-stack --snapshots test/tmp/ancestor-snapshots --out test/tmp/ancestor-full --jobs 5
python test/backend/ancestor_calls.py --bin $build --out "test/tmp/anc-verified/$build" --jobs 4
```

전체 검사는 x64 두 구성과 Win32 Release에서 `ancestor-full`, Win32 Debug에서 `ancestor-after`를 출력 경로로 사용했다. 앞서 전체 검사를 시작한 x64 두 구성과 Win32 Debug에서는 이후 조상 호출에 한해 중첩 제네릭의 시그니처 비교를 보완했다. 세 구성은 최종 컴파일러로 [전용 검사](../test/backend/ancestor_calls.py)를 다시 실행했다. Win32 Release는 보완 후 전체 검사를 실행했다. 동시 실행 중인 빌드와 충돌하지 않도록 최종 검사에는 `/t:dumlet`과 별도 `/p:OutDir`로 만든 `test/tmp/ancfinal/<구성>`의 도구를 사용했다. 기본 출력 경로도 다시 빌드했다.

### 빌드별 집계

기존 입력은 모드별로 159개다. 신규 정상 검사는 10개 프로그램을 9개 모드로 실행한 횟수이며, 오류 검사는 빌드당 한 번씩 수행했다.

| 빌드 | 기존 입력 9개 모드 | 기준과 다른 결과 | 신규 실행 | 오류 진단 | 토큰·AST 차이 | ARC 신규 할당 / 반납 |
| --- | --- | --- | --- | --- | --- | --- |
| x64 Debug | 151 통과·8 실패 × 9 | 0 | 90/90 | 15/15 | 0 | 36 / 36 |
| x64 Release | 151 통과·8 실패 × 9 | 0 | 90/90 | 15/15 | 0 | 36 / 36 |
| Win32 Debug | 151 통과·8 실패 × 9 | 0 | 90/90 | 15/15 | 0 | 36 / 36 |
| Win32 Release | 151 통과·8 실패 × 9 | 0 | 90/90 | 15/15 | 0 | 36 / 36 |

- 기준선의 컴파일 실패는 `error_03.dum`, `lib_list_01.dum`, `return_01.dum`이다. 출력 차이는 `lib_engine_01.dum`, `lib_list_05.dum`, `new_01.dum`, `new_02.dum`이다. `test_fail_test.dum`은 기대 결과 검사에서 실패한다. 네 구성 모두 실패한 입력과 단계가 기준과 같다.
- 구성마다 프런트엔드 42건, 문법 189건(구문 규칙 121개, 어휘 규칙 147개), 모드별 연산자 22건과 추가 입력 20건을 통과했다. C++의 IR 검증, 머신 검사와 AST에서 IR로 변환하는 17건, 디버거, SSA 80건, 루프 전개 8건, O2 소유권 36건도 통과했다.
- 구성마다 기존 ARC 수명 검사 144건에서 2,482건을 할당하고 모두 반납했다. 신규 ARC 18건을 포함해 미반납과 잘못된 반납은 모두 0건이었다.

### 남은 제약

클래스 지정은 1절에 명시한 인스턴스 메서드 호출에 한정한다. 별도로, 제네릭 클래스 `Reader<T>`에 `int read(Box<int> b)`가 있을 때 `main`에서 `Reader<int>`를 `Box<int>`보다 먼저 생성하면 `Box`의 타입 변환 단계에서 컴파일이 실패한다. x64 Debug에서 상속과 조상 호출을 모두 제거한 예제로 재현했고, 생성 순서를 바꾸면 성공했다. 이번 변경은 일반 제네릭 클래스의 타입 치환 순서까지 수정하지 않는다.
