# Dumlet 표준 라이브러리

[시작하기](README.md) · [언어 사용법](LANGUAGE.md) · [문법](GRAMMAR.md) · [실행 예제](EXAMPLES.md)

[모듈과 검색 경로](#모듈과-검색-경로) · [컬렉션과 객체 수명](#컬렉션과-객체-수명) · [정렬과 검색](#정렬과-검색) · [문자열과 서식](#문자열과-서식) · [수학과 좌표](#수학과-좌표) · [런타임 함수](#런타임이-제공하는-함수)

이 문서의 기준은 저장소의 [표준 모듈](stdlib/)과 기본 DVM이다. 새 코드를 작성할 때는 필요한 모듈, 컴파일 경로, 반환값의 소유자를 함께 확인한다. 표의 시그니처는 호출할 API를 설명한다. 가져온 모듈의 선언을 소스에 다시 쓰면 안 된다.

## 모듈과 검색 경로

파일 맨 위에서 확장자 없이 `import List;`처럼 선언한다. 모듈 하나당 같은 이름의 `.dum` 파일을 찾는다. 소스 트리의 `-I`는 하위 폴더를 자동 탐색하지 않는다. 아래 표에는 연쇄로 가져오는 파일의 경로도 포함했다.

| 필요한 기능 | 소스에 추가 | 저장소 루트에서 컴파일할 때 추가 |
|---|---|---|
| 문자열 길이·검색·변환 | 기본 타입 `string` | 없음 |
| 두 값 묶기 | `import Pair;` | `-I stdlib/core` |
| 값 캡처에 쓰는 래퍼 클래스 | `import boxing;` | `-I stdlib/core` |
| ARC 지원 함수 | `import refcnt;` | `-r -I stdlib/core`, DVM에도 `-r` |
| 가변 목록·스택·큐 | `import List;`, `import Stack;`, `import Queue;` 중 선택 | `-I stdlib/collections` |
| 정렬·검색·합계·순회 | `import Algorithms;` | `-I stdlib/algorithms -I stdlib/collections` |
| 반복해서 문자열 붙이기 | `import StringBuilder;` | `-I stdlib/text` |
| 문자열 분할·서식 | `import Text;` | `-I stdlib/text -I stdlib/collections` |
| 수치 계산·벡터·사각형·색 | `import Math;`, `import Vector2;`, `import Vector3;`, `import Rect;`, `import Color;` 중 선택 | `-I stdlib/math` |

`-I`를 여러 번 쓰면 [앞에서부터 처음 찾은 파일](dumlet/ASTContext.cpp)을 선택한다. [같은 모듈 이름](dumlet/frontend/FrontendSession.cpp)은 한 번만 읽는다. 예를 들어 `Algorithms`가 이미 `List`를 가져온다. [기존 엔진용 List](test/lib/List.dum)와 [표준 List](stdlib/collections/List.dum)는 객체를 해제하는 규칙이 다르다. 새 표준 모듈을 사용할 때는 `stdlib/collections`를 `test/lib`보다 앞에 둔다. 모듈을 한 폴더로 모은 [엔진 배포본](docs/stdlib/2026-12-16_기존_엔진_프로젝트_이전_completed.md)에서는 `-I script/stdlib`을 사용한다.

예를 들어 아래 명령은 정수 세 개를 저장한 뒤 `3 10 30`을 출력한다. `--depfile`에 기록한 실제 입력 경로를 보면 어떤 `List.dum`이 선택됐는지 확인할 수 있다.

```bash
out/dumletc --verify-ir -I stdlib/collections --depfile out/list.deps \
  -o out/list.vm test/stdlib/collections/list_intro.dum
out/dvm out/list.vm
tr '\000' '\n' < out/list.deps
```

## 컬렉션과 객체 수명

[리스트](stdlib/collections/List.dum), [스택](stdlib/collections/Stack.dum), [큐](stdlib/collections/Queue.dum)는 인자 없는 생성자를 제공한다. 세 타입 모두 `int GetSize()`, `bool IsEmpty()`, `void Clear()`가 있다. `Clear()`는 저장 공간을 남겨 두고 원소만 비운다.

| 타입 | 메서드 | 반환값과 상태 변화 |
|---|---|---|
| `List<T>` | `bool Add(T value)` | 끝에 넣으면 참. 필요한 확장이 허용 범위를 벗어나면 거짓 |
| | `T Get(int index)` | 범위 밖이면 T의 기본값. 정수 0, 객체 `null`, 문자열 `""` |
| | `T GetOr(int index, T fallback)` | 범위 밖이면 지정한 대체값 |
| | `bool Set(int index, T value)` | 기존 위치의 원소를 교체 |
| | `bool Insert(int index, T value)` | 해당 위치에 끼워 넣음. 끝 위치 `GetSize()`도 허용 |
| | `bool RemoveAt(int index)` | 해당 원소를 제거하고 뒤 원소를 한 칸씩 당김 |
| | `int GetAllocSize()` | 현재 확보한 슬롯 수 |
| | `bool Reserve(int capacity)` | 요청이 유효하면 참. 큰 용량으로만 확장하며 원소 수는 유지 |
| `Stack<T>` | `bool Push(T value)`, `T PeekOr(T fallback)`, `T PopOr(T fallback)` | 마지막에 넣은 원소부터 읽음. `PopOr`는 꺼낸 원소를 제거 |
| `Queue<T>` | `bool Enqueue(T value)`, `T PeekOr(T fallback)`, `T DequeueOr(T fallback)` | 먼저 넣은 원소부터 읽음. `DequeueOr`는 꺼낸 원소를 제거 |
| [`Pair<T, U>`](stdlib/core/Pair.dum) | `new Pair<T, U>(first, second)`, `T GetFirst()`, `U GetSecond()` | 두 값을 순서대로 보관 |

- 원소 위치는 0부터 시작한다. `Set`, `Insert`, `RemoveAt`은 유효하지 않은 위치에서 거짓을 반환하고 목록을 유지한다. 빈 스택과 큐에서 `...Or`는 대체값을 돌려준다. 저장된 값과 대체값이 같을 수 있다면 먼저 크기나 `IsEmpty()`를 검사한다.
- 초기 용량은 8칸이다. 가득 차면 두 배로 확장한다. [내부 저장소](stdlib/collections/StdBuffer.dum)의 한 노드는 최대 28칸이다. `Reserve`는 0부터 21,952까지 허용한다. 자동 확장에서 다음 용량이 21,952를 넘으면 삽입이 실패한다. 실제 메모리가 부족하면 VM 오류로 중단될 수 있다. [경계값 검사](test/stdlib/collections/boundaries.dum) · [큐의 순환과 확장](test/stdlib/collections/order.dum)
- **수동 관리**에서는 컨테이너가 내부 저장소를 해제한다. 사용자가 넣은 객체는 마지막 사용 뒤 한 번만 해제한다. 같은 객체를 여러 곳에 넣을 때는 외부 블록의 `local`이 객체를, 내부 블록의 `local`이 컨테이너를 맡도록 작성할 수 있다. [중복 저장과 삭제](test/stdlib/collections/list_object.dum)
- **ARC**에서는 슬롯이 참조를 보유한다. 교체·제거·비우기는 해당 참조를 놓는다. 개별 객체의 수거 시점은 남은 참조에 달려 있다. 순환 참조는 직접 끊는다. [ARC 수명 검사](test/stdlib/collections/lifetime.arc.dum)는 [실행기](test/stdlib/run.py)가 `import refcnt;`를 앞에 붙여 검사한다.

다음 예제는 같은 객체를 두 번 보관한다. 목록을 비운 뒤에도 바깥 블록에서 `item`을 읽을 수 있고 소멸자는 한 번 실행된다. 출력은 `7 7 D7`이다.

<!-- dumlet {"output":"7 7 D7","args":["-I","stdlib/collections"]} -->
```dum
import List;
void printf(string fmt, int value);

class Item {
    int id;
    Item(int n) { id = n; }
    ~Item() { printf("D%d", id); }
}

int main() {
    local Item item = new Item(7);
    {
        local List<Item> items = new List<Item>();
        items.Add(item);
        items.Add(item);
        items.RemoveAt(0);
        printf("%d ", items.Get(0).id);
        items.Clear();
    }
    printf("%d ", item.id);
    return 0;
}
```

[`boxing`](stdlib/core/boxing.dum)은 `Int(int)`, `Float(float)`, `Bool(bool)`, `String(string)` 클래스와 각 클래스의 값 필드 `v_`를 제공한다. [기본값을 캡처해 갱신하는 클로저](test/string/integration/closure.dum)에서 사용한다. `List<int>`에는 `int`를 바로 넣는다. [`refcnt`](stdlib/core/refcnt.dum)의 `void clearmem()`은 수거 대상을 정리한다. `setref`, `incref`, `decref` 등은 런타임이 참조를 다루는 저수준 함수다. 일반 코드에서는 슬롯과 변수의 수명으로 참조를 관리한다.

다음은 ARC 모드의 큐 예제다. 컴파일과 실행에 `-r`을 함께 사용한다. `item`을 비운 뒤에도 큐가 객체를 보유한다. 큐에서 꺼낸 뒤 마지막 참조인 `next`를 비우고 수거하면 소멸자가 호출된다. 출력은 `8 D8`이다.

<!-- dumlet {"output":"8 D8","args":["-r","-I","stdlib/core","-I","stdlib/collections"]} -->
```dum
import refcnt;
import Queue;
void printf(string fmt, int value);

class Job {
    int id;
    Job(int n) { id = n; }
    ~Job() { printf("D%d", id); }
}

int main() {
    Queue<Job> queue = new Queue<Job>();
    Job item = new Job(8);
    queue.Enqueue(item);
    item = null;
    clearmem();
    Job next = queue.DequeueOr(null);
    printf("%d ", next.id);
    next = null;
    clearmem();
    return 0;
}
```

## 정렬과 검색

[`Algorithms`](stdlib/algorithms/Algorithms.dum)의 함수는 모듈 이름 없이 호출한다.

| 함수 | 계약 |
|---|---|
| `void Sort(List<int> values)` | 원본을 오름차순으로 정렬 |
| `int BinarySearch(List<int> values, int key)` | 오름차순 목록에서 첫 일치 위치를 반환. 없으면 `-1` |
| `int Sum(List<int> values)` | 빈 목록은 0. 중간 합도 `int` 범위에 두기 |
| `<T, F> void SortBy(List<T> values, F compare)` | `(T, T)->int` 비교 함수로 원본을 안정 정렬. 음수이면 왼쪽 우선, 0이면 기존 순서 유지, 양수이면 오른쪽 우선 |
| `<T, F> void ForEach(List<T> values, F action)` | `(T)->void` 함수를 처음부터 원소마다 한 번 호출 |

정렬은 삽입 정렬로 최악의 경우 O(n²)이다. 콜백에서 같은 목록의 크기를 바꾸지 않는다. [같은 키를 가진 객체와 캡처 상태](test/stdlib/algorithms/stable.dum)를 참고한다.

다음 코드는 내림차순으로 `331`을 출력하고 오름차순으로 다시 정렬한 뒤 3이 처음 나타나는 위치와 총합을 출력한다.

<!-- dumlet {"output":"331 1 7","args":["-I","stdlib/algorithms","-I","stdlib/collections"]} -->
```dum
import Algorithms;
void printf(string fmt, int value);

int main() {
    local List<int> xs = new List<int>();
    xs.Add(3);
    xs.Add(1);
    xs.Add(3);
    local (int, int)->int descending = (int a, int b)->int {
        if (a > b) return -1;
        if (a < b) return 1;
        return 0;
    };
    local (int)->void show = (int n)->void { printf("%d", n); };
    SortBy(xs, descending);
    ForEach(xs, show);
    Sort(xs);
    printf(" %d", BinarySearch(xs, 3));
    printf(" %d", Sum(xs));
    return 0;
}
```

## 문자열과 서식

기본 타입 `string`은 불변이며 수동 관리와 ARC 모두에서 자동으로 관리한다. `+=`는 새 값을 변수에 대입한다. `null` 대입, `delete`, 인덱스 쓰기는 컴파일 오류다. `==`, `!=`는 대소문자를 구분하며 유니코드 정규화를 수행하지 않는다.

| 표현 | 타입과 동작 |
|---|---|
| `s.Length`, `s.ByteLength` | 각각 유니코드 스칼라 개수와 UTF-8 바이트 수를 나타내는 `int` 속성 |
| `s[i]`, `s.Substring(start, count)` | 0부터 센 스칼라 위치의 `int` 값과 지정한 개수의 `string`. 잘못된 범위는 실행 오류 |
| `s.IsEmpty()`, `s.StartsWith(t)`, `s.EndsWith(t)`, `s.Contains(t)` | `bool` 반환 |
| `s.IndexOf(t)` | 첫 위치를 나타내는 `int`. 없으면 `-1`, 빈 검색어이면 0 |
| `s.Replace(old, replacement)`, `s.Trim()` | 겹치지 않는 항목을 왼쪽부터 바꾸거나 양끝 ASCII 공백 문자를 지운 새 문자열. 빈 `old`는 실행 오류 |
| `ToString(value)` | `int`, `float`, `bool`을 문자열로 변환. `+`에서 한쪽이 문자열일 때도 변환 |

예를 들어 `"A한😀"`의 길이는 3, 바이트 수는 8이다. `"점수" + 1 + 2`는 `점수12`, `"점수" + (1 + 2)`는 `점수3`이다. [유니코드 검사](test/string/core/utf8.dum) · [값 변환](test/string/core/conversions.dum)

| 모듈 | 시그니처와 사용 조건 |
|---|---|
| [StringBuilder](stdlib/text/StringBuilder.dum) | `new StringBuilder()`, `void Reserve(int bytes)`, `void Append(value)`의 `string`·`int`·`float`·`bool` 오버로드, `void Clear()`, `string ToString()`. 반환 문자열은 빌더를 비워도 유지된다. |
| [Text](stdlib/text/Text.dum) | `List<string> Split(string input, string separator)` 또는 `input.Split(separator)`. 앞뒤와 연속 구분자 사이의 빈 항목도 유지한다. 빈 구분자는 실행 오류다. |
| Text | `string Format(string pattern, List<string> values)`. `{0}`부터 번호를 매긴다. `{{`와 `}}`는 중괄호 자체를 만든다. 잘못된 형식과 존재하지 않는 번호는 실행 오류다. |

수동 모드에서는 빌더와 `Split`이 반환한 리스트를 해제한다. 다음 예제는 이를 `local`로 처리한다. 빈 항목도 한 칸을 차지하므로 마지막 단어의 인덱스는 2다.

<!-- dumlet {"output":"{달} / 해 / 3","args":["-I","stdlib/text","-I","stdlib/collections"]} -->
```dum
import Text;
void printf(string fmt, string value);

int main() {
    local List<string> words = Split("해||달", "|");
    local StringBuilder line = new StringBuilder();
    line.Reserve(64);
    line.Append(Format("{{{2}}} / {0} / ", words));
    line.Append(words.GetSize());
    string saved = line.ToString();
    line.Clear();
    printf("%s", saved);
    return 0;
}
```

## 수학과 좌표

| 모듈 | 생성자·필드·함수 | 동작 |
|---|---|---|
| [Math](stdlib/math/Math.dum) | `Min(a, b)`, `Max(a, b)`, `Clamp(value, low, high)` | 인자 전체가 `int` 또는 `float`이고 같은 타입을 반환한다. `Clamp`에는 `low <= high`인 경계를 넘긴다. |
| Math | `float Lerp(float a, float b, float t)` | `a + (b - a) * t`. t를 0~1로 제한하려면 호출 전에 `Clamp`를 적용한다. |
| [Vector2](stdlib/math/Vector2.dum), [Vector3](stdlib/math/Vector3.dum) | `Vector2(float x, float y)`, `Vector3(float x, float y, float z)` | `Add(other)`, `Subtract(other)`, `Scale(float factor)`는 같은 차원의 새 벡터를 만든다. `Dot(other)`, `LengthSquared()`는 `float`를 반환한다. |
| [Rect](stdlib/math/Rect.dum) | `Rect(float left, float top, float w, float h)`, 필드 `x, y, width, height` | `bool Contains(Vector2 p)`는 왼쪽과 위쪽을 포함하고 오른쪽과 아래쪽은 제외한다. `bool Intersects(Rect other)`는 접촉만 하거나 폭·높이가 양수가 아닌 사각형이 있으면 거짓이다. |
| [Color](stdlib/math/Color.dum) | `Color(int red, int green, int blue, int alpha)`, 같은 인자의 `void Set(...)` | 생성자와 `Set`은 `r, g, b, a`를 각각 0~255로 제한한다. |

수동 모드에서는 벡터 연산 결과도 해제 대상이다. 아래에서 `Scale`이 반환한 `pos`를 별도 `local` 변수에 두므로 기존 벡터와 새 벡터의 수명을 모두 관리할 수 있다.

<!-- dumlet {"output":"25 255","args":["-I","stdlib/math"]} -->
```dum
import Rect;
import Color;
void printf(string fmt, int value);

int main() {
    local Vector2 v = new Vector2(3.0f, 4.0f);
    local Vector2 pos = v.Scale(2.0f);
    local Rect zone = new Rect(6.0f, 8.0f, 4.0f, 2.0f);
    local Color tint = new Color(0, 0, 0, 255);
    if (zone.Contains(pos)) tint.Set(300, 0, 0, 255);
    printf("%d ", (int)v.LengthSquared());
    printf("%d", tint.r);
    return 0;
}
```

## 런타임이 제공하는 함수

- [DVM 출력](dvm/dvm_ffi.c)은 호출할 원형을 직접 선언한다. 예를 들어 `void printf(string fmt, int value);`는 `%d`와 `%c`에, `void printf(string fmt, string value);`는 `%s`에, `void printf(string fmt, float value);`는 `%f`에 사용한다. 외부에서 받은 문자열은 `printf("%s", value)`로 전달한다. 자동 줄바꿈이나 폭·정밀도 지정은 없다.
- [비동기 내장 함수](dumlet/ASTContext.cpp)는 비동기 프로그램에서 별도 선언 없이 호출한다. `Task nextFrame()`은 다음 프레임까지, `Task delay(int ms)`는 지정한 밀리초가 지날 때까지 기다리는 작업을 만든다. `delay(0)`은 `nextFrame()`과 같다. [`cancel(t)`](test/async/ok/cancel.dum)는 다른 작업 `t`를 취소하면 `true`를 반환한다. 이미 끝난 작업을 취소하면 `false`가 나온다.
- [내장 호스트](embed/README.md)가 신호를 공급하는 경우 `Task<int> waitKey(int key)`, `Task<int> waitAnimation(int key)`를 사용한다. [두 종류의 신호를 기다리는 예제](test/async/runtime/events.dum)에서 전달값을 읽는 법을 확인할 수 있다. `Task submitIncrement(int count)`는 [Vulkan 예제 호스트](test/async/vulkan/host.c)가 [GPU 작업](test/async/vulkan/submit.dum)을 처리할 때 사용한다.
- 엔진 전용 [ffi 선언](test/lib/ffi.dum)은 `stdlib` 밖에 있다. 사용하려는 외부 함수가 대상 호스트에 등록됐는지 먼저 확인한다. [Native C 바인딩](test/native/bindings.c), [Wasm 호스트](test/async/wasm/host.mjs), [Vulkan 계산 셰이더](samples/spirv/README.md)는 각각 호출할 수 있는 함수와 진입 방식이 다르다.
