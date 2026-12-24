# 알고리즘

[시작하기](2026-12-16_Dumlet_표준_라이브러리_1.0_사용_안내_completed.md) · [정수 예제](../../test/stdlib/algorithms/integers.dum) · [객체 비교와 순회](../../test/stdlib/algorithms/stable.dum)

`import Algorithms;`는 `List`도 불러온다. 개발 트리에서는 `-I stdlib/algorithms -I stdlib/collections`가 필요하다.

| 함수 | 계약 | 시간 |
| --- | --- | --- |
| `void Sort(List<int> values)` | 원본을 오름차순으로 정렬한다. 정수 두 개의 대소를 직접 비교한다. | 최선 O(n), 최악 O(n²) |
| `int BinarySearch(List<int> values, int key)` | 오름차순 정렬된 목록에서 가장 왼쪽 일치 인덱스, 없으면 -1을 반환한다. | O(log n) |
| `int Sum(List<int> values)` | 정수 합계를 반환한다. 빈 입력은 0이다. 중간 합도 `int` 범위 안에 있어야 한다. | O(n) |
| `SortBy(values, compare)` | 비교 결과가 양수일 때만 앞 원소를 뒤로 밀어 넣는 안정 삽입 정렬이다. 원본을 변경한다. | 최선 O(n), 최악 O(n²) |
| `ForEach(values, action)` | 앞에서부터 원소마다 한 번 호출한다. 빈 입력에서는 호출하지 않는다. | O(n) |

`SortBy`와 `ForEach`는 반환값이 없다. 정렬과 순회 중에는 콜백에서 같은 목록의 크기를 바꾸지 않는다. 비교 함수는 일관된 순서를 제공해야 한다. 두 원소가 같으면 0, 왼쪽이 먼저 오면 음수, 오른쪽이 먼저 오면 양수를 반환한다. 키가 같을 때 기존 순서를 유지한다.

```dum
local (int, int)->int descending = (int a, int b)->int {
    if (a > b) return -1;
    if (a < b) return 1;
    return 0;
};
local (int)->void show = (int n)->void { printf("%d", n); };
SortBy(values, descending);
ForEach(values, show);
```

`values`가 `[3, 1, 3]`이고 `printf`를 선언한 경우 위 코드는 `331`을 출력한다. `BinarySearch`를 쓰려면 먼저 `Sort(values)`로 오름차순 정렬한다. 이후 `BinarySearch(values, 3)`은 1을 반환한다.

## 콜백 타입

비교 함수는 `(T, T)->int`, 순회 함수는 `(T)->void`인 클로저 변수를 넘긴다. 실제 선언은 `<T, F> void ForEach(List<T> values, F action)`처럼 두 타입을 추론한다. 현재 컴파일러에서 아래처럼 콜백 선언 안에 `T`를 직접 쓰면 2행 30열에서 타입 `T`의 정의를 찾지 못한다. 이 입력은 별도 컴파일러 수정을 위한 재현 예제다.

```dum
import List;
<T> void VisitAll(List<T> xs, (T)->void action) {
    for (int i = 0; i < xs.GetSize(); i++) action(xs.Get(i));
}
int main() {
    local List<int> xs = new List<int>();
    local (int)->void visit = (int n)->void {};
    VisitAll(xs, visit);
    return 0;
}
```

정렬과 순회는 전달된 객체나 클로저를 직접 해제하지 않는다. 수동 관리에서는 캡처한 객체가 호출이 끝날 때까지 유효해야 한다.
