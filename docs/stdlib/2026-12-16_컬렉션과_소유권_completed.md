# 컬렉션과 소유권

[시작하기](2026-12-16_Dumlet_표준_라이브러리_1.0_사용_안내_completed.md) · [컬렉션 예제](../../test/stdlib/collections)

`import List;`, `import Stack;`, `import Queue;`, `import Pair;` 중 필요한 모듈을 가져온다. 세 컨테이너는 인자 없이 생성한다. `int GetSize()`는 원소 수, `bool IsEmpty()`는 비어 있는지를 반환한다. `void Clear()`는 용량을 유지하고 모든 슬롯을 비운다.

## List<T>

| 메서드 | 규칙 |
| --- | --- |
| `bool Add(T value)` | 끝에 추가한다. |
| `int GetAllocSize()` | 현재 확보한 슬롯 수를 반환한다. |
| `bool Reserve(int capacity)` | 현재 용량보다 큰 유효 요청만 그 크기로 확장한다. 더 작은 유효 요청도 성공한다. 원소 수는 그대로다. |
| `T GetOr(int index, T fallback)` | 범위를 벗어나면 `fallback`을 반환한다. |
| `T Get(int index)` | 범위를 벗어나면 타입의 기본값을 반환한다. 정수는 0, 객체는 `null`이다. |
| `bool Set(int index, T value)` | 기존 원소를 교체한다. |
| `bool Insert(int index, T value)` | 해당 위치에 삽입한다. 끝 위치도 허용한다. |
| `bool RemoveAt(int index)` | 한 원소를 제거하고 뒤 원소를 당긴다. |

인덱스는 0부터 `GetSize() - 1`까지다. `Insert`만 `GetSize()`를 추가로 허용한다. 잘못된 인덱스로 변경하면 `false`를 반환하며 순서, 크기, 용량을 유지한다. 실제 저장값이 대체값과 같을 수 있으므로 성공 여부가 필요하면 먼저 범위를 확인한다.

## Stack<T>, Queue<T>, Pair<T, U>

| 타입 | 반환형과 메서드 | 순서 |
| --- | --- | --- |
| `Stack<T>` | `bool Push(T value)`, `T PeekOr(T fallback)`, `T PopOr(T fallback)` | 마지막 값부터 꺼낸다. |
| `Queue<T>` | `bool Enqueue(T value)`, `T PeekOr(T fallback)`, `T DequeueOr(T fallback)` | 먼저 넣은 값부터 꺼낸다. |
| `Pair<T, U>` | `new Pair<T, U>(first, second)`, `T GetFirst()`, `U GetSecond()` | 두 값의 타입과 순서를 유지한다. |

`PeekOr`는 값을 그대로 두며, `PopOr`와 `DequeueOr`는 반환하는 원소를 제거한다. 비어 있으면 세 메서드 모두 상태를 유지하고 대체값을 준다. 큐는 머리 위치를 옮기며 순환하고 확장할 때만 논리 순서로 복사한다.

## 용량과 비용

초기 용량은 8칸이다. 가득 차면 두 배로 늘린다. [StdBuffer](../../stdlib/collections/StdBuffer.dum)는 DVM의 개별 힙 블록 크기 제한을 지키려고 배열 하나당 최대 28칸을 쓰며 최대 세 단계로 나눠 접근한다. 조회와 교체는 상수 시간, 끝 추가와 큐 삽입은 평균 상수 시간이다. 확장, 중간 삽입 및 삭제, 비우기는 최대 원소 수에 비례한다.

`Reserve`는 음수 및 28³ = 21,952칸을 넘는 요청을 할당 전에 거절한다. 자동 확장도 다음 용량이 이 범위를 넘으면 `false`를 반환한다. 이는 산술과 저장소 구조의 상한이다. 실제 사용 가능 크기는 DVM의 작은 블록과 큰 블록 풀 잔량에 따라 더 작다. 확장 중에는 두 저장소가 동시에 필요하다. 힙이 고갈되면 DVM 오류로 실행이 중단될 수 있으므로 `false`로 복구할 수 있다고 가정하면 안 된다.

## 누가 객체를 해제하는가

- **수동 관리**에서 컨테이너는 내부 저장소만 소유한다. 호출자가 넣은 객체는 모든 사용이 끝나면 한 번만 해제한다. [중복 저장 예제](../../test/stdlib/collections/list_object.dum)처럼 원소를 바깥 블록의 `local`로 두고 안쪽 블록에서 컨테이너를 사용하는 방법이 간단하다. `Pair`의 두 객체와 꺼내서 반환된 객체도 같은 규칙을 따른다.
- **ARC**에서는 각 슬롯이 참조를 유지한다. 교체·제거·비우기에서 쓰지 않는 슬롯에 타입의 기본값을 기록한다. 확장은 새 저장소에 먼저 복사한 뒤 이전 배열을 해제한다. 배열을 통째로 해제할 때는 DVM이 남은 참조를 놓는다. [수명 검사](../../test/stdlib/collections/lifetime.arc.dum)에서 참조를 놓은 뒤 `clearmem()`으로 수거 시점을 확인한다. 순환 참조는 사용자가 끊어야 한다.

`storage_`, `empty_` 등 밑줄로 끝나는 필드와 `StdBuffer`는 내부 구현이다. 직접 수정하면 용량 검사와 수명 보장이 깨진다.
