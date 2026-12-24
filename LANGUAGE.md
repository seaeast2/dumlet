# Dumlet 언어 사용법

[시작하기](README.md) · [EBNF 문법](GRAMMAR.md) · [표준 라이브러리](STDLIB.md) · [예제와 예상 결과](EXAMPLES.md)

아래 `dum` 코드 블록은 각각 독립된 소스 파일입니다. 출력과 오류 진단을 `make test-docs`로 검사합니다. 자세한 구문은 [GRAMMAR.md](GRAMMAR.md), 빌드 옵션과 호스트 설정은 [빌드와 실행 안내](docs/2026-12-24_Dumlet_빌드와_실행_안내_completed.md)에 있습니다.

- [시작점과 출력](#프로그램-시작점과-출력) · [모듈과 함수](#파일-모듈과-함수-선언) · [비동기 함수](#비동기-함수와-프레임-실행)
- [변수와 배열](#변수와-배열) · [상수와 문자열](#상수와-문자열) · [연산자와 제어문](#연산자와-제어문)
- [클래스와 상속](#클래스와-상속) · [타입 확인](#실행-중-타입-확인) · [인터페이스와 제네릭](#인터페이스와-제네릭)
- [열거형](#열거형과-비트-플래그) · [클로저](#고차-함수와-클로저) · [연산자 재정의](#연산자-재정의)
- [메모리 관리](#메모리-관리) · [자주 만나는 오류](#자주-만나는-오류) · [기능 지원 현황](#기능-지원-현황)

## 언어 기능

### 프로그램 시작점과 출력

실행은 `main()`에서 시작합니다. 정수 결과를 반환하는 `int main()`과 반환값이 없는 `void main()`을 사용할 수 있습니다. 아래 예제를 `hello.dum`으로 저장하고 [빌드와 실행](README.md#빌드와-실행)의 명령에서 입력 파일을 바꾸면 `sum=42`가 출력됩니다.

<!-- dumlet {"output":"sum=42"} -->
```dum
void printf(string format, int value);

int sum(int a, int b) {
    return a + b;
}

int main() {
    printf("sum=%d", sum(20, 22));
    return 0;
}
```

`printf`는 DVM이 제공하는 외부 함수입니다. 호출에 맞춰 인자의 타입과 개수를 선언하세요. [내장 출력 함수](dvm/dvm_ffi.c)는 정수 `%d`, 실수 `%f`, 문자 `%c`, 문자열 `%s`를 처리합니다. C의 가변 인자 선언이나 폭·정밀도 지정은 지원하지 않습니다.

### 파일, 모듈과 함수 선언

소스는 UTF-8로 저장하고 확장자는 `.dum`을 씁니다. 한 파일에 여러 클래스, 전역 변수와 함수를 선언할 수 있습니다. 모든 `import`는 다른 선언보다 앞에 둡니다. 모듈 이름에는 확장자와 디렉터리를 붙이지 않습니다. 필요한 검색 경로마다 `-I`를 지정합니다.

아래 소스는 [hello.dum](test/test_import/hello.dum)에 있는 `printf`와 `sum`을 사용합니다. `main.dum`으로 저장한 뒤 `out/dumletc --verify-ir -I test/test_import -o out/main.vm main.dum`과 `out/dvm out/main.vm`을 실행하면 `hello100`이 출력됩니다.

<!-- dumlet {"output":"hello100","args":["-I","test/test_import"]} -->
```dum
import hello;

int main() {
    printf("hello%d", sum(99, 1));
    return 0;
}
```

- 함수 선언은 `반환타입 이름(타입 인자, ...)` 순서입니다. 매개변수마다 타입을 씁니다. `int f(int n) { return n + 1; }`처럼 본문에서 값을 반환하거나, 외부 함수는 `void printf(string s);`처럼 선언합니다. `...` 자체를 인자로 쓸 수 없습니다.
- 중복 import는 한 번만 읽습니다. [모듈별 경로](STDLIB.md#모듈과-검색-경로)와 [함수·변수 선언 규칙](GRAMMAR.md#멤버와-변수)에서 이름과 타입을 확인하세요.
- 전역 변수 초기화식을 반복 실행하는 방식은 호스트 설정에 따라 달라집니다. 같은 VM을 재사용할 때는 [반복 실행과 `-init_once`](docs/2026-12-24_Dumlet_빌드와_실행_안내_completed.md#외부-루프에서-반복-실행)를 확인하세요.

### 비동기 함수와 프레임 실행

`async Task main()`을 진입점으로 사용합니다. 비동기 함수를 호출하면 작업이 준비 큐에 등록됩니다. `await`는 결과가 준비돼 있으면 바로 읽습니다. 기다려야 하면 현재 함수의 재개 위치와 필요한 값만 저장하고 다른 작업에 실행 기회를 줍니다.

<!-- dumlet {"output":"220","vm_args":["--async-clock=test/async/traces/attack_pair.clock"]} -->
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

```bash
out/dumletc --verify-ir -d -o out/attack.vm test/async/ok/attack_pair.dum
out/dvm --async-clock=test/async/traces/attack_pair.clock out/attack.vm
python3 test/async/run.py --target dvm --all-modes --out out/async
```

두 작업은 같은 프레임에 시작해 1,500 ms에 각각 150과 70을 반환합니다. 시계 파일에 4번 프레임이 두 번 있어도 출력은 5번 프레임의 `220` 한 번입니다. 시계 파일을 생략하면 단조 시계를 쓰며 기본 프레임 간격은 16 ms입니다. `--async-trace`로 작업 생성을 비롯한 실행 순서를 표준 오류에서 확인할 수 있습니다.

- `Task`는 값 없는 완료를, `Task<T>`는 T 결과를 나타냅니다. 여러 소비자가 같은 결과를 읽을 수 있습니다. 핸들을 버린 작업도 실행되고, 마지막 작업이 끝나야 프로그램이 종료됩니다.
- `delay(0)`은 `nextFrame()`과 같습니다. `waitKey(int)`, `waitAnimation(int)`은 [내장 호스트](embed/README.md)가 신호를 전달해야 합니다. `cancel(t)`는 아직 종료되지 않은 다른 작업을 취소하면 참을 돌려줍니다. 취소된 작업에 대기하면 인스턴스가 오류로 종료됩니다.
- DVM에서는 정수·부동소수점·불리언·문자열과 ARC 객체·배열 결과를 지원합니다. 객체를 대기 중 보존하는 예제는 `-I test/lib -r`로 컴파일하세요. `await 1`, `await delay(-1)`, `int n = await nextFrame()`은 거부됩니다.
- 네이티브 C와 Wasm은 스칼라 값과 직접 호출을 지원합니다. Vulkan의 `@compute` 및 `@computeFrames`는 별도의 계산 셰이더 진입점입니다. [구현 범위와 대상별 재현 방법](docs/2026-12-24_Dumlet_async_await_개발계획_completed.md#12-진행-기록과-완료-판정)을 참고하세요.

[Tidal Halo](samples/spirv/README.md)는 픽셀마다 `await nextFrame()`으로 유성의 잔광을 보존하는 SPIR-V 예제입니다. Vulkan을 지원하는 Linux 데스크톱에서 `./samples/spirv/run.sh`로 실행하세요.

### 변수와 배열

`타입 이름` 순서로 선언합니다. 기본 타입에는 `bool`, `int`, `float`, `string`, 객체 참조를 다루는 `object`, 타입 정보를 담는 `type`이 있습니다. 반환값이 없을 때는 `void`를 씁니다. 한 줄 주석은 `//`, 여러 줄 주석은 `/* ... */`로 표시합니다.

배열은 `타입[]`으로 선언하고 0부터 인덱싱합니다. 길이를 지정해 만들거나 초기값을 나열할 수 있습니다. 다음 예제는 `7`을 출력합니다.

<!-- dumlet {"output":"7"} -->
```dum
void printf(string format, int value);

int main() {
    int[] a = new int[3];
    int[] b = {1, 2, 3};
    int[] c = new int[] {4, 5, 6};
    a[0] = b[1] + c[1];
    printf("%d", a[0]);
    delete c;
    delete b;
    delete a;
    return 0;
}
```

[2차원 배열](test/arr_05.dum)은 `int[][] grid = new int[][] {{1, 2}, {3, 4}};`처럼 만들고 `grid[1][0]`으로 읽습니다. 크기로 만들 때는 `new int[2][2]`처럼 각 차원의 길이를 씁니다. 리스트를 정렬하거나 검색하는 함수는 [정렬과 검색](STDLIB.md#정렬과-검색)을 참고하세요.

중괄호는 배열을 초기화할 때 사용합니다. `int n = {};`는 타입 오류이므로 `int n = 0;`처럼 값을 넣으세요. 배열의 차원과 각 원소의 타입도 선언과 맞아야 합니다. [초기화 규칙](GRAMMAR.md#멤버와-변수)에 빈 행과 전역 변수의 동작도 설명되어 있습니다.

다음 예제는 길이가 다른 배열 두 개를 선언하고, 함수에서 배열을 반환하거나 매개변수로 받습니다. `first`는 길이와 무관하게 두 배열을 모두 받을 수 있습니다. 출력은 `42`입니다.

<!-- dumlet {"output":"42"} -->
```dum
void printf(string format, int value);

int first(int[] values) { return values[0]; }
int[] pair() { return new int[] {10, 20}; }

int main() {
    int[] a = {1}, b = {2, 3, 19};
    int[] c = pair();
    printf("%d", first(a) + first(b) + b[2] + c[1]);
    delete c;
    delete b;
    delete a;
    return 0;
}
```

클래스에서 `int[] values = {1, 2};`처럼 필드를 초기화하면 객체마다 새 배열을 만듭니다. 부모 생성자가 실행된 다음 필드 선언 순서대로 초기화하고, 이어서 현재 클래스의 생성자 본문을 실행합니다. 수동 메모리 관리 모드에서는 배열의 소유자가 다 쓴 배열을 해제해야 합니다.

### 상수와 문자열

- `const int limit = 3;`처럼 지역 상수를 초기화하고 매개변수는 `const int n`처럼 선언합니다. `local`은 객체 수명에 관여합니다. [메모리 관리](#메모리-관리)에서 두 메모리 모드를 확인하세요.
- 정수는 32비트입니다. `42`, `0x2A`, `0b101010`처럼 쓸 수 있습니다. `L`, `D`를 붙여도 각각 64비트 정수나 배정밀도 타입이 되지 않습니다. [숫자 표기와 범위](GRAMMAR.md#정수)를 확인하세요.
- `bool` 값은 `true`와 `false`입니다. 문자 리터럴은 작은따옴표, 문자열은 큰따옴표로 감쌉니다. 이름은 영문자, 밑줄, `$`로 시작합니다. 두 번째 글자부터 숫자도 쓸 수 있습니다.
- `string`의 `+`와 `+=`는 문자열을 만들고 `==`는 내용을 비교합니다. [문자열과 서식](STDLIB.md#문자열과-서식)에는 반복 연결과 분할, 서식 지정 방법이 있습니다.

<!-- dumlet {"output":"3 7 66"} -->
```dum
void printf(string format, int n);
int main() {
    string s = "달B해";
    printf("%d ", s.Length);
    printf("%d ", s.ByteLength);
    printf("%d", s[1]);
    return 0;
}
```

위 예제는 문자 수 3, UTF-8 바이트 수 7, 두 번째 문자인 B의 코드 포인트 66을 출력합니다.

### 연산자와 제어문

| 구분 | 지원 문법 |
| --- | --- |
| 산술과 비교 | `+`, `-`, `*`, `/`, `%`, `==`, `!=`, `<`, `<=`, `>`, `>=` |
| 논리와 조건 | `!`, `&&`, `||`, `조건 ? 참 : 거짓` |
| 비트 | `&`, `\|`, `^`, `~`, `<<`, `>>` |
| 대입 | `=`, `+=`, `-=`, `*=`, `/=`, `%=`, `&=`, `\|=`, `^=`, `<<=`, `>>=` |
| 분기와 반복 | `if`·`else`, `switch`·`case`·`default`, `for`, `while`, `do ... while (...);`, `break`, `continue` |

- 증감은 후위형만 허용합니다. `int a = 1; int b = a++;`를 실행하면 `b`는 1이고 `a`는 2입니다.
- 대입은 독립된 문장으로 씁니다. `if (a = b)`나 `for (i = 0; i < n; i++)`는 허용하지 않습니다. 아래처럼 반복 변수를 선언하거나 루프 앞에서 초기화하세요.

<!-- dumlet {"output":"10"} -->
```dum
void printf(string format, int value);

int main() {
    int total = 0;
    for (int i = 0; i < 5; i++) {
        total += i;
    }
    printf("%d", total); // 10
    return 0;
}
```

[연산자 우선순위](GRAMMAR.md#식과-우선순위)와 [대입 문법 검사](test/backend/arc/conditions.py)에서 자세한 규칙을 확인할 수 있습니다.

`switch`의 `case`에는 식을 쓸 수 있습니다. [평가 순서 예제](test/grammar/expressions/switch_expression.dum)처럼 조건과 각 후보를 평가하다가 일치하면 해당 위치에서 시작합니다. 뒤의 문장으로 이어지는 것을 막으려면 `break;`를 씁니다. [반복문과 레이블 제약](GRAMMAR.md#블록과-문장)도 확인하세요.

### 클래스와 상속

클래스는 `extends`로 부모 클래스 하나를 상속합니다. 필드와 메서드는 `.`으로 접근합니다. 클래스 이름과 같은 함수는 생성자이고 이름 앞에 `~`가 붙은 함수는 소멸자입니다.

자식 클래스에서 상속받은 필드와 메서드는 이름으로 직접 사용하거나 `this`를 붙여 호출할 수 있습니다. 아래의 `this.value + read()`를 `value + this.read()`로 바꿔도 `42`가 출력됩니다.

<!-- dumlet {"output":"42"} -->
```dum
void printf(string format, int n);

class Base {
    int value;
    int read() { return value; }
}

class Child extends Base {
    int result() { return this.value + read(); }
}

int main() {
    Child c = new Child();
    c.value = 21;
    printf("%d", c.result());
    delete c;
    return 0;
}
```

#### 조상 클래스의 메서드 호출

인스턴스 메서드에서 `클래스명.함수명(인자)`로 실행할 조상 구현을 직접 지정할 수 있습니다. 다음 [예제](test/backend/ancestor_calls/dispatch.dum)는 `ABC`를 출력합니다. `B.hello();`를 빼면 `AC`가 출력됩니다.

<!-- dumlet {"output":"ABC"} -->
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

- `B.hello()`는 `B`부터 부모 방향으로 구현을 찾습니다. `B`가 `A.hello`를 그대로 상속했다면 `A.hello`가 실행됩니다.
- 객체는 그대로 유지됩니다. [부모 메서드 안의 `this.hello()`](test/backend/ancestor_calls/virtual.dum)는 실제 객체가 재정의한 메서드를 호출합니다.
- 같은 이름의 변수나 필드가 보이면 그 값의 메서드를 호출합니다. 값에서 메서드를 찾지 못하면 오류가 납니다.
- 클래스 지정은 조상 인스턴스 메서드에만 적용됩니다. 필드나 생성자를 이 방식으로 지정할 수 없습니다. `super`는 일반 식별자입니다.

관련 예제는 [부모와 자식 생성자 호출 순서](test/class_06.dum), [멤버와 지역 변수 구분](test/class_07.dum), [메서드 재정의](test/class_08.dum)입니다.

### 실행 중 타입 확인

`actor`가 `Character`를 상속한 `Player` 객체를 가리킨다면 `actor is Character`는 참입니다. `actor.GetType() == typeof(Character)`는 거짓이고 `actor.GetType().Name`은 `"Player"`입니다. [전체 예제](test/reflection/ok/player.dum)는 `Character Player Player`를 출력합니다.

<!-- dumlet {"output":"Character Player Player"} -->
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

`null is Player`는 거짓입니다. `GetType()`을 호출하기 전에 빈 참조를 확인하세요. `typeof`는 `int`, `float`, `bool`, `string`, `object`, 클래스, 인터페이스, 배열과 구체화된 제네릭 타입을 받습니다. `is`와 `GetType()`은 객체 참조에 사용합니다.

이전 소스의 `instanceof`는 `is`로, 내장 타입 `Type`은 `type`으로 바꾸세요. `is`, `type`, `typeof`는 예약어입니다. 예를 들어 매개변수 `ObjectType type`은 `ObjectType objectType`으로 바꾸세요. `Type`은 이제 일반 식별자입니다. 인자 없는 `GetType()`을 인스턴스 메서드로 정의한 경우에도 이름을 바꿔야 합니다. 리플렉션을 사용하는 새 VM 파일은 새 DVM과 함께 배포하세요. [구현과 검증 결과](docs/2026-12-16_Dumlet_Reflection_1.0_구현과_검증_결과_completed.md)에서 호환 범위를 확인할 수 있습니다.

### 인터페이스와 제네릭

인터페이스에는 본문 없는 메서드를 선언합니다. 인터페이스는 `extends`로 여러 인터페이스를 상속할 수 있고, 클래스는 [여러 인터페이스를 구현](test/interface_03.dum)할 수 있습니다. `implements`에 나열한 인터페이스의 모든 메서드를 구현해야 합니다.

[제네릭 클래스](test/generics_01.dum)와 인터페이스의 타입 인자는 `Reader<int>`처럼 지정합니다. 제네릭 함수는 `<T> T identity(T value)`처럼 반환 타입 앞에 타입 매개변수를 선언합니다. 호출할 때 타입을 추론하게 하거나 `identity<int>(42)`처럼 직접 지정할 수 있습니다. 다음 예제는 `42`를 출력합니다.

<!-- dumlet {"output":"42"} -->
```dum
void printf(string format, int n);

interface Reader<T> {
    T read();
}

class Box<T> implements Reader<T> {
    T value;
    T read() { return value; }
}

<T> T identity(T value) { return value; }

int main() {
    Box<int> box = new Box<int>();
    box.value = identity<int>(42);
    Reader<int> reader = box;
    printf("%d", reader.read());
    delete box;
    return 0;
}
```

`class Child<T> extends Parent<T>`의 부모와 `implements Reader<T>`의 인터페이스는 특수화마다 별도로 결정됩니다. `T extends Base`는 `Base` 자체와 직접·간접 하위 클래스를 허용합니다. [제약 위반 예제](test/backend/acceptance/roadmap/g4_reject_primitive.dum)처럼 `int`를 넘기면 타입을 사용한 위치에서 컴파일이 중단됩니다.

중첩 타입은 `Box<Box<int> >`처럼 닫는 꺾쇠를 띄어 씁니다. `>>`는 오른쪽 시프트 연산자입니다. [제네릭 함수](test/generics_04.dum)와 [제네릭 인터페이스](test/generics_07.dum) 예제도 참고하세요.

### 열거형과 비트 플래그

열거형은 정수 상수로 구성됩니다. 값을 생략하면 첫 항목은 0, 이후 항목은 직전 값에 1을 더한 값입니다. `Permission.Read`처럼 열거형 이름을 붙여 사용합니다.

<!-- dumlet {"output":"3"} -->
```dum
void printf(string format, int n);
enum Permission { None, Read = 1 << 0, Write = 1 << 1 }

int main() {
    Permission flags = Permission.Read | Permission.Write;
    printf("%d", (int)flags); // 3
    return 0;
}
```

같은 열거형끼리 `&`, `|`, `^`와 대응하는 복합 대입을 사용할 수 있고, 단항 `~`도 지원합니다. 정수와 섞어 계산하거나 시프트할 때는 [명시적 변환](test/grammar/flags/permissions.dum)을 사용하세요.

### 고차 함수와 클로저

`(int)->float`는 정수 하나를 받아 실수를 반환하는 함수 타입입니다. 함수를 변수에 저장하고 인자로 넘기거나 반환할 수 있습니다. 클로저가 캡처한 변수는 바깥 함수가 끝난 뒤에도 유지됩니다.

아래 예제는 캡처한 정수 `n`을 객체로 감싸기 위해 [boxing.dum](stdlib/core/boxing.dum)의 `Int` 클래스를 사용합니다. 컴파일할 때 `-I stdlib\core`를 추가하세요.

<!-- dumlet {"output":"01","args":["-I","stdlib/core"]} -->
```dum
import boxing;
void printf(string format, int n);

()->int counter() {
    int n = 0;
    return ()->int { return n++; };
}

int main() {
    ()->int next = counter();
    printf("%d", next());
    printf("%d", next()); // 두 호출의 출력은 01
    return 0;
}
```

### 연산자 재정의

클래스의 멤버 함수 또는 전역 함수로 [연산자 24종](docs/2026-12-12_Dumlet_연산자_재정의_개발계획_completed.md)을 재정의할 수 있습니다. 비트 연산자는 `&`, `|`, `^`, `~`, `<<`, `>>`, `&=`, `|=`, `^=`, `<<=`, `>>=`를 지원합니다.

<!-- dumlet {"output":"8"} -->
```dum
void printf(string format, int value);

class Mask {
    int bits;
    void operator|=(int mask) { bits |= mask; }
    int operator&(int mask) { return bits & mask; }
    bool operator[](int index) { return (bits & (1 << index)) != 0; }
}

int operator&(int left, Mask right) { return left & right.bits; }

int main() {
    local Mask flags = new Mask();
    flags.bits = 0;
    flags |= 5;
    if (flags[2]) {
        printf("%d", (flags & 4) + (4 & flags)); // 8
        return 0;
    }
    return 1;
}
```

`flags & 4`는 `flags.operator&(4)`를, `4 & flags`는 `operator&(4, flags)`를 호출합니다. 복합 대입은 함수 안에서 객체를 변경합니다. `operator[]`의 결과는 읽기 전용입니다. 재정의한 `&&`와 `||`는 양쪽을 모두 평가합니다.

## 메모리 관리

### 기본 모드와 local

기본 설정에서는 `new`로 만든 객체와 배열을 사용한 뒤 `delete`로 해제합니다. 다른 변수가 같은 객체를 가리키고 있다면 해제 후 그 참조를 사용하지 마세요.

지역 변수에 `local`을 붙이면 블록을 벗어날 때 컴파일러가 해당 객체를 삭제합니다. [조기 반환](test/local_02.dum)도 처리합니다. `local`은 삭제 시점을 지정하는 키워드이며, O2의 스택 할당 여부는 컴파일러가 별도로 판단합니다.

<!-- dumlet {"output":"begin end"} -->
```dum
void printf(string text);

class Item {
    ~Item() { printf("end"); }
}

int main() {
    {
        local Item item = new Item();
        printf("begin ");
    } // 여기서 소멸자가 실행되어 begin end 출력
    return 0;
}
```

### 자동 참조 카운팅(ARC)

소스 첫머리에 `import refcnt;`를 넣고 [refcnt.dum](stdlib/core/refcnt.dum)이 있는 폴더를 `-I`로 지정합니다. **컴파일과 실행 양쪽에 `-r`을 사용하세요.** [참조 배열 예제](test/refcnt_08.dum)는 원소의 소멸자에서 `01234`를 출력합니다.

```powershell
.\x64Debug\dl.exe -r -I stdlib\core test\refcnt_08.dum -o x64Debug\arc
.\x64Debug\dvm.exe -r x64Debug\arc.vm
```

- 지역 변수, 값으로 전달한 매개변수, 객체 필드, 참조 배열의 원소와 클로저의 캡처 필드가 참조를 보유합니다. ARC 모드에서 블록을 벗어나면 `local`을 포함한 지역 참조를 놓습니다. 다른 참조가 남아 있으면 객체는 계속 살아 있습니다.
- `refcnt(obj)`는 인자 계산이나 반환 중의 임시 보호를 제외한 참조 수를 보여 줍니다. 참조 수가 0이 된 객체는 수거 대기열에 들어가고 `clearmem()`이 실행될 때 해제됩니다.
- 컴파일러는 조기 반환과 `void main()`의 자연 종료를 포함한 모든 `main()` 종료 경로에서 지역 참조를 정리한 뒤 `clearmem()`을 호출합니다. 긴 루프에서는 필요 없는 참조를 `null`로 비우고 `clearmem()`을 호출해 먼저 수거할 수 있습니다.
- 서로 참조하는 객체는 한쪽 참조를 직접 끊어야 합니다. [상속된 필드의 참조 수와 수거 시점](test/backend/arc/owners/inherited_field.dum)을 확인해 보세요.

ARC를 켜고 생성한 VM 파일은 `!arc_v2`로 시작합니다. 컴파일러와 DVM을 함께 빌드하세요. 새 DVM은 이전 형식도 읽습니다. [ARC 수정 기록](docs/2026-12-12_Dumlet_ARC_메모리_관리_오류_수정_계획_completed.md)과 [수명·힙 검사](test/backend/arc/README.md)에 호환성 검사 방법과 결과가 있습니다.

## 자주 만나는 오류

| 증상 또는 입력 | 원인과 수정 방법 |
| --- | --- |
| `cannot find import` | `import List;`에는 `-I stdlib/collections`가 필요합니다. 파일명 대소문자도 확인하세요. |
| `Box<Box<int>>` | `>>`를 시프트로 읽습니다. `Box<Box<int> >`로 띄어 씁니다. |
| `++i`, `if (x = 1)` | 후위 `i++`를 씁니다. 대입은 분리하고 비교에는 `==`를 씁니다. |
| `array initializer requires an array type` | `int n = 0;`처럼 값을 쓰거나 배열이 필요하면 `int[] values = {0};`으로 선언합니다. |
| `new int[2][]` | 모든 차원에 크기를 적거나 빈 차원 뒤에 초기화 목록을 넣습니다. |
| `actor instanceof Player` | `actor is Player`로 타입을 검사합니다. 정확한 타입의 일치는 `actor.GetType() == typeof(Player)`로 확인합니다. |
| `await requires a Task` | 비동기 본문에서 `Task` 또는 `Task<T>` 결과를 기다립니다. [오류 예제](EXAMPLES.md#실패-원인을-구분하는-예제)를 참고하세요. |
| 클래스 접근 제한자 또는 `static`에서 구문 오류 | 예약어 목록과 실제로 넣을 수 있는 한정자가 다릅니다. [선언 규칙](GRAMMAR.md#멤버와-변수)을 확인하세요. |

다음 두 예제는 오류가 나야 정상입니다. 첫 번째는 조건식 구문을 읽다가 실패합니다. 두 번째는 파서가 읽은 뒤 컴파일 단계에서 거부합니다. 첫 예제는 `if (i == 1)`로 고치고, 두 번째는 [인덱스 반복문](#연산자와-제어문)으로 바꾸세요.

<!-- dumlet {"error":"expected ')' after condition"} -->
```dum
void main() {
    int i = 0;
    if (i = 1) return;
}
```

<!-- dumlet {"error":"enhanced for"} -->
```dum
void main() {
    int[] values = {1, 2, 3};
    for (int item : values) {}
}
```

아래 전역 변수 선언은 파서가 읽은 뒤 타입 검사에서 거부합니다. `array initializer requires an array type` 진단이 나와야 합니다.

<!-- dumlet {"error":"array initializer requires an array type"} -->
```dum
int x = {};
```

## 기능 지원 현황

기본 기준은 DVM입니다. [다른 백엔드의 실행 명령](EXAMPLES.md#다른-백엔드에서-실행하기)으로 최종 대상도 확인하세요.

| 대상 | 코드 작성 기준 |
| --- | --- |
| DVM | 아래 문법과 표준 모듈을 사용할 수 있습니다. 객체와 배열은 수동 관리와 ARC 중 한 방식을 선택합니다. |
| LLVM JIT | [지원되는 함수](jit/BUILD.md)를 기계어로 실행하며, 나머지는 DVM이 처리합니다. |
| Native C | [지원 범위](test/native/README.md) 안에서 C11로 변환합니다. DVM의 모든 객체 기능이나 FFI가 이식된다고 가정하지 마세요. |
| WebAssembly | [비동기 샘플](test/async/ok/attack_pair.dum)처럼 스칼라와 직접 호출을 사용하고 호스트가 시간을 공급합니다. |
| Vulkan SPIR-V | 계산 작업은 `@compute`, 프레임 사이에 상태를 유지할 때는 `@computeFrames`를 사용합니다. [셰이더](samples/spirv/README.md)의 버퍼 형식과 호스트를 함께 확인하세요. |

### 미구현 기능 목록

| 기능 | 상태 | 남은 작업 또는 현재 동작 |
| --- | --- | --- |
| 제너레이터 | 미구현 | `yield`로 여러 값을 차례로 내보내는 구문은 없습니다. 한 번 완료되는 비동기 작업은 `async Task`를 사용합니다. |
| 가변 인자(vararg) | 미구현 | `...`를 사용하는 함수 매개변수 선언을 지원하지 않습니다. |
| 내부 클래스(inner class) | 미구현 | 클래스 안에 다른 클래스를 선언할 수 없습니다. |
| 클래스 멤버 접근 제한자 | 미구현 | `public`, `private`, `protected`는 예약어이지만 멤버 선언에 사용할 수 없습니다. |
| `static` 한정자 | 미구현 | `static`은 예약어이지만 정적 변수와 정적 멤버를 선언할 수 없습니다. |
| 향상된 `for` | 구문만 지원 | `for (T item : items)`를 구문 분석한 뒤 컴파일을 거부합니다. |
| 호출 없는 명시적 타입 인자 | 구문만 지원 | `identity<int>;` 같은 함수 참조는 지원하지 않습니다. |
| 레이블을 지정한 `break`와 `continue` | 구문만 지원 | `break outer;`, `continue outer;`를 구문 분석한 뒤 컴파일을 거부합니다. |

### 구현 완료 목록

| 기능 | 구현 범위와 확인 예제 |
| --- | --- |
| 비동기 함수 | [`async`, `await`, `Task<T>`와 프레임 대기](#비동기-함수와-프레임-실행) |
| 컴퓨트 셰이더 | [SPIR-V의 `@compute`와 `@computeFrames`](samples/spirv/README.md) |
| 실행 중 타입 확인 | [`is`, `type`, `typeof`, `GetType()`과 읽기 전용 `Name`](#실행-중-타입-확인) |
| 클래스 상속 | [단일 상속과 상속 멤버 접근](#클래스와-상속), [메서드 재정의](test/class_08.dum) |
| 조상 메서드 명시 호출 | [`A.hello()`와 `B.hello()`](test/backend/ancestor_calls/dispatch.dum)로 현재 객체에서 실행할 조상 구현을 지정합니다. |
| 인터페이스(interface) | [여러 인터페이스 구현](test/interface_03.dum), [제네릭 인터페이스](test/generics_07.dum) |
| 고차 함수(higher-order function) | [함수 전달·반환과 클로저의 변수 포획](#고차-함수와-클로저) |
| 지역 변수와 매개변수의 `const` | [지역 초기화와 읽기](test/backend/acceptance/roadmap/g5_const_local_branch.dum), [재대입 거부](test/backend/acceptance/roadmap/g5_const_local_reassign.dum) |
| 제네릭 타입 치환과 제약 | [멤버 선언](test/backend/acceptance/roadmap/g1_reader_first.dum), [인터페이스](test/backend/acceptance/roadmap/g2_interface_bool_first.dum), [상속](test/backend/acceptance/roadmap/g3_parent_int_first.dum), [하위 타입](test/backend/acceptance/roadmap/g4_transitive_subtype.dum) |
| 제네릭 함수의 명시적 타입 인자 | [명시적 호출과 추론 호출](test/backend/acceptance/roadmap/g5_explicit_type_arguments.dum) |
| 제네릭(generics) | [제네릭 클래스](test/generics_01.dum), [제네릭 함수와 타입 추론](test/generics_04.dum) |
| 열거형 | [열거형 상수와 비트 플래그](#열거형과-비트-플래그) |
| 연산자 재정의 | [멤버 함수와 전역 함수로 연산자 24종 재정의](#연산자-재정의) |
| `local` 키워드 | [블록 종료와 조기 반환 시 객체 삭제](test/local_02.dum) |
| 참조 카운팅(reference counter) | [ARC 메모리 관리](#자동-참조-카운팅arc), [객체 수명과 힙 검사](test/backend/arc/README.md) |

### 대체·취소 이력

| 기존 항목 | 상태 | 결정 내용 |
| --- | --- | --- |
| `super.` 접근 | 대체 | 부모 메서드는 [`클래스명.함수명()`](#조상-클래스의-메서드-호출)으로 호출합니다. `super`는 일반 식별자입니다. `super.field`, `super.method()`, `super()`는 부모 접근 문법으로 지원하지 않습니다. |
| 가비지 컬렉션(garbage collection) | 취소 | 별도 가비지 컬렉터 도입은 취소했습니다. ARC를 사용할 때 순환 참조는 직접 끊어야 합니다. |
