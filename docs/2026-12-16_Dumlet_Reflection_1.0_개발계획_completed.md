# Dumlet Reflection 1.0 개발 계획

**상태** 구현·검증 완료 · [결과와 재현 방법](2026-12-16_Dumlet_Reflection_1.0_구현과_검증_결과_completed.md) · **작성일** 2026-12-16 · **기준** `661dd07`과 [String 1.0](2026-12-16_Dumlet_String_1.0_검증_결과_completed.md)을 반영한 작업 트리

## 1. 목표와 사용 예제

**객체가 특정 타입에 속하는지 검사하고, 실제 타입의 이름과 일치 여부를 확인할 수 있게 한다.** 기존 `instanceof`를 `is`로 바꾸고 `typeof`를 추가한다. 타입 정보는 내장 타입 `type`에 담는다. 두 표현식 모두 기존 타입 표기를 그대로 쓴다. 별도 `import`나 새 선언 문법은 필요 없다.

다음은 1.0에서 실행할 수 있는 [예제](../test/reflection/ok/player.dum)다. 기존 문법으로 작성한 클래스와 변수에 타입 검사를 추가한다.

```dum
void printf(string fmt, string value);

class Character {}
class Player extends Character {}

int main() {
    Character actor = new Player();

    if (actor is Character) printf("%s ", "Character");
    if (actor is Player) printf("%s ", "Player");

    type actual = actor.GetType();
    if (actual == typeof(Player)) printf("%s", actual.Name);

    delete actor;
    return 0;
}
```

기대 출력은 `Character Player Player`다. `actor`의 선언 타입은 `Character`이고 실제로 생성한 객체는 `Player`다. 따라서 `actor is Character`는 참이고 `actor.GetType() == typeof(Character)`는 거짓이다.

| 알고 싶은 것 | 표현 | 결과 |
| --- | --- | --- |
| 이 객체를 해당 타입으로 볼 수 있는가 | `actor is Character` | `true` |
| 코드에 적은 타입이 무엇인가 | `typeof(Character).Name` | `"Character"` |
| 실제로 생성한 타입이 무엇인가 | `actor.GetType().Name` | `"Player"` |
| 실제 타입이 정확히 일치하는가 | `actor.GetType() == typeof(Player)` | `true` |

**1.0의 공개 범위는 여기까지다.** `type`에는 읽기 전용 `Name`과 `==`, `!=`만 제공한다. `as`, 패턴 변수 선언, 멤버 열거, 동적 생성·호출, 특성 문법은 포함하지 않는다. 이들을 위한 예약어나 미사용 API도 추가하지 않는다.

## 2. 구현 전 기준과 변경 범위

| 구현 전 상태 | 1.0 작업 |
| --- | --- |
| [렉서](../dumlet/frontend/Lexer.cpp)와 [파서](../dumlet/frontend/ParseExpr.cpp)는 `instanceof`의 식과 대상 타입을 보존한다. 일반 컴파일은 미지원 진단으로 중단한다. | 해당 구문 위치를 `is`에 재사용한다. 의미 분석과 실행 경로를 연결한 뒤 미지원 진단을 제거한다. |
| [DVM 할당기](../dvm/dvm_memory.c)의 힙 객체에는 데이터 시작점 기준 `-4`에 참조 수와 가상 함수 테이블 수, `-8`에 미사용 타입 정보 공간, `-12`부터 가상 함수 테이블 주소가 있다. | 기존 `-8`의 4바이트에 실제 타입 ID를 기록한다. [Expr.h](../dumlet/Expr.h)의 오래된 배치 설명도 구현과 맞춘다. |
| [IR 생성기](../dumlet/backend/lowering/AstLowerer.cpp)는 클래스와 인터페이스의 가상 함수 테이블을 초기화한다. [vtnum](../dvm/dvm_ffi.c)은 테이블 개수를 반환한다. | 테이블 수가 같은 서로 다른 타입도 구별한다. 인터페이스 참조를 통해서도 원래 객체의 ID를 읽는다. |
| [디버그 정보](../dumlet/backend/lowering/DebugInfo.h)는 `-d`에서 클래스와 배열 정보를 `.obj.json`에 기록한다. [DVM 파서](../dvm/dvm_parser.c)의 `dvm_parse_type_section`은 비어 있다. | 런타임에 필요한 정보만 `.vm`에 넣는다. 디버그 파일 없이도 같은 결과가 나와야 한다. |

## 3. 문법과 동작 규칙

### `instanceof`를 `is`로 교체

[현재 표현식 문법](2026-12-12_Dumlet_문법_completed.md#식과-우선순위)에서 관계식과 동등 비교 사이의 우선순위를 유지한다. `typeof`는 기본 식으로 처리해 기존 멤버 접근 문법을 그대로 연결한다.

```ebnf
equalityExpression ::= isExpression (equalityOp isExpression)*
isExpression       ::= relationalExpression ('is' type)?
typeOfExpression   ::= 'typeof' '(' type ')'
```

- `x is Player == true`는 `(x is Player) == true`로 해석한다. `x is A is B`, `x is Player p`, `typeof(x + 1)`은 해당 위치에서 거부한다. `is`는 검사만 수행하며 변수의 선언 타입을 바꾸지 않는다.
- `INSTANCEOF`, `ParseInstanceOf`, `InstanceOfNode`를 `IS`, `ParseIs`, `IsNode`로 교체한다. [AST 복제](../dumlet/Expr.cpp), 방문자, [AST 덤프](../dumlet/frontend/AstDump.cpp), [토큰 검사](../test/frontend/lexer_test.py)와 [파서 검사](../test/frontend/parser_test.py)도 함께 수정한다.
- 옛 표기 `x instanceof Player`에는 `x is Player`로 바꾸라는 진단을 낸다. 두 표기를 동시에 지원하지 않는다. `is`, `type`, `typeof`는 완전한 단어일 때만 예약어다. `isReady`, `island`, `typeName`, `typeofValue`는 식별자로 유지한다.
- `type`은 `int`, `string`과 같은 내장 타입 키워드다. 이전의 `Type` 표기는 `type`으로 바꾼다. [엔진 예제](../test/Engine/engine/Object.dum)의 매개변수 `type`은 `objectType`으로 변경한다. `GetType`은 키워드로 만들지 않는다. 인자 없는 인스턴스 메서드 `GetType()`과의 충돌은 선언 위치에서 진단한다. 다른 인자 목록의 메서드는 유지한다.

### 타입별 규칙

| 항목 | 1.0 동작 |
| --- | --- |
| `value is T` | 왼쪽을 한 번만 평가한다. 실제 클래스, 조상 클래스, 구현한 인터페이스에 대해 참이다. 무관한 타입은 거짓이다. |
| `typeof(T)` | 타입 이름을 컴파일 시점에 해석한다. 객체를 만들거나 생성자를 호출하지 않는다. `typeof(actor)`에서 `actor`가 변수뿐이면 타입 이름이 필요하다고 진단한다. |
| `value.GetType()` | 참조가 가리키는 실제 타입을 반환한다. 부모 타입, `object`, 인터페이스를 거쳐도 같은 객체의 결과는 같다. |
| `null` | `null is Player`와 값이 `null`인 참조의 `is` 결과는 거짓이다. 빈 참조의 `GetType()`은 소스 위치를 포함한 실행 오류로 처리한다. |
| 기본 타입 | `typeof(int)`, `typeof(float)`, `typeof(bool)`, `typeof(string)`을 허용한다. 1.0의 `is`와 `GetType()`은 객체 참조에 한정한다. 기본 타입의 값은 자동으로 박싱하지 않는다. `string`과 박싱 클래스 `String`은 다른 타입이다. |
| 배열과 제네릭 | 배열은 원소 타입과 차수가 같을 때 일치한다. 모든 배열과 클래스 인스턴스는 `object` 검사에 통과한다. `List<int>`와 `List<float>`은 서로 다르다. 특수화된 부모·인터페이스에도 같은 규칙을 적용한다. |
| `type` 값 | 같은 프로그램의 같은 타입이면 `==`가 참이다. 이름 문자열이나 객체 주소로 비교하지 않는다. `Name`은 `Player`, `int[]`, `List<int>`처럼 소스에 쓰는 이름을 반환한다. 사용자가 `new type()`, `delete`, `Name` 대입으로 조작할 수 없다. |

지원 타입은 위 기본 타입, `object`, 클래스, 인터페이스, 배열과 타입 인자가 확정된 제네릭이다. `void`, 열거형, 클로저 타입, 타입 인자가 빠진 제네릭은 대상 타입으로 거부한다. 제네릭 본문의 `typeof(T)`와 `x is T`는 특수화 후 같은 규칙으로 검사한다. 기본 타입을 `is`의 대상으로 지정하면 컴파일 오류다.

## 4. 컴파일러와 VM 구현 순서

| 순서 | 작업 | 완료 기준 |
| --- | --- | --- |
| 1. 기준선과 구문 | 기존 `instanceof` 미지원 사례와 키워드 충돌을 기록한다. `is`와 `typeof` 파싱, AST 출력, 잘못된 사용의 진단을 추가한다. | `--parse-only`와 AST 덤프에서 피연산자, 타입, 우선순위와 위치가 정확하다. 옛 표기는 교체 안내를 출력한다. |
| 2. 타입 등록과 `typeof` | 타입 해석과 제네릭 특수화가 끝난 뒤 타입별 ID를 부여한다. `.vm`에 타입 표를 기록하고 DVM이 적재하도록 한다. | `typeof(Player).Name`이 객체 생성 없이 동작한다. 같은 타입의 반복 조회 결과가 같고 디버그 파일을 삭제해도 동작한다. |
| 3. 실제 타입과 `GetType()` | 클래스와 배열 할당 시 ID를 기록한다. 인터페이스 참조를 원래 객체 주소로 되돌려 조회한다. | 생성자 안과 호출 후, 부모·인터페이스·`object` 참조에서 모두 실제 타입을 얻는다. 해제한 블록을 다른 타입에 재사용해도 이전 ID가 남지 않는다. |
| 4. `is` 실행 | 실제 ID부터 부모와 인터페이스 관계를 따라간다. `null`을 먼저 처리하고 피연산자의 부수 효과를 보존한다. | 첫 예제, 다중 인터페이스, 배열, 제네릭, 무관한 클래스와 `null` 검사가 모두 통과한다. |
| 5. 통합 검증 | 두 메모리 모드와 최적화별 결과를 비교한다. 문법·사용 예제·이전 안내와 검증 결과를 갱신한다. | 아래 출시 기준을 충족하고 기존 프로그램의 동작에 설명되지 않은 차이가 없다. |

### 구현 시 지킬 조건

- **타입 표** — 프로그램별로 0을 미등록 값으로 남기고 양의 ID를 부여한다. 이름, 종류, 부모 ID, 인터페이스 ID 목록과 배열·제네릭 구분 정보만 보관한다. 동일한 특수화는 한 번만 등록한다. 리플렉션에 쓰이는 타입은 인스턴스가 없어도 남긴다. ID는 프로그램 외부에 저장하는 영구 식별자로 보장하지 않는다.
- **저장 형식** — [DVM 출력부](../dumlet/backend/dvm/Dvm.cpp)와 로더가 버전과 길이가 있는 타입 표 형식을 공유한다. 기존 `.type` 지시문의 사용처를 확인한 뒤 형식을 확정한다. 중복 ID, 없는 부모, 순환 상속, 범위 밖 참조는 실행 전에 거부한다. 타입 표가 없는 구형 `.vm`은 기존 경로로 실행한다. 새 파일은 대응하는 VM과 함께 배포한다.
- **객체 주소** — 인터페이스 참조는 객체 시작점에서 이동한 주소일 수 있다. [live_block](../dvm/dvm_memory.c)이 검증한 원본 주소에서만 `-8`을 읽는다. 생성자 호출 전에 실제 할당 타입을 기록하고 부모 생성자가 덮어쓰지 않게 한다. 참조 수와 가상 함수 테이블, 기존 소멸 순서를 유지한다.
- **수명과 최적화** — `type`은 VM이 소유한 읽기 전용 타입 표를 가리키는 값으로 구현한다. 복사와 비교에 객체 할당이나 ARC 반납을 추가하지 않는다. `Name`은 기존 문자열 수명 규칙을 따른다. [스택 할당 최적화](../dumlet/backend/passes/StackObjects.cpp)에서 헤더가 없는 객체는 결과와 부수 효과를 증명할 수 있을 때만 타입 검사를 상수로 바꾼다. 그 외에는 해당 객체를 힙에 유지한다.

## 5. 검사와 출시 기준

새 입력은 `test/reflection/`에 모으고 [기존 회귀 수집기](../test/backend/compare.py)의 라이브러리 해시 대상과 분리한다. [문자열 검사](../test/string/run.py)처럼 기대 출력, 컴파일 진단, 실행 오류를 따로 검사한다.

| 검사 | 통과 조건 |
| --- | --- |
| 상속과 인터페이스 | [두 인터페이스를 구현한 클래스](../test/interface_03.dum)를 응용한다. 두 번째 인터페이스 참조에서 실제 클래스와 첫 번째 인터페이스를 모두 알아내고, 기존 메서드 호출 결과도 유지한다. |
| 타입 구분 | 필드와 가상 함수 테이블 수가 같은 두 클래스, `List<int>`와 `List<float>`, `int[]`와 `int[][]`를 구별한다. 이름과 타입 동등성 결과를 각각 확인한다. |
| 평가와 수명 | 호출 횟수를 세는 `next() is Player`가 정확히 한 번 실행된다. 반복 조회와 임시 객체, 조기 반환, 블록 재사용에서 [힙 계측기](../test/backend/arc/probe.c)의 잔여 객체·문자열과 잘못된 반납이 0이다. |
| 실패 경로 | 컴파일 오류는 파일·행·열, 메시지, 실패 종료와 새 VM 파일 미생성을 확인한다. 빈 참조와 손상된 타입 표는 별도 프로세스에서 오류 원인과 종료 상태를 확인한다. |
| 호환성 | 구형 VM 파일, `-d` 사용 여부, `-c -t` 반복 호출과 두 VM의 교차 실행을 비교한다. 서로 다른 프로그램에서 같은 숫자 ID를 써도 타입 이름이 섞이지 않는다. |

개발 중에는 x64 Debug의 O0/stack과 O2/linear에서 수동 관리와 ARC를 함께 검사한다. PR 검사는 기존 Windows 러너에 짧은 대표 사례만 추가한다. 별도 유료 러너나 외부 서비스는 도입하지 않는다.

출시 전에는 x64·Win32의 Debug·Release에서 기본 모드와 O0·SSA 왕복·O1·O2 각각의 stack 및 linear를 로컬에서 실행한다. 총 36개 조합이다. [String 1.0 검증 기록](2026-12-16_Dumlet_String_1.0_검증_결과_completed.md)의 기존 회귀 151/159와 알려진 실패 8건을 기준으로 **실패한 입력과 원인까지** 대조한다. 표준 라이브러리, 문자열, 교차 문법 및 추가 ABI 검사도 다시 실행한다.

리플렉션 검사 2,520건이 모두 통과했고 36개 조합에서 신규 회귀는 없었다. [결과 문서](2026-12-16_Dumlet_Reflection_1.0_구현과_검증_결과_completed.md)에 재현 명령과 기존 실패 8건, 구현상 제한을 기록했다. [문법 문서](2026-12-12_Dumlet_문법_completed.md)와 [README](../README.md)에도 사용법과 이전 방법을 반영했다.
