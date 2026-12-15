# Dumlet Standard Library 1.0

[표준 라이브러리](../../stdlib)는 Dumlet 소스 모듈로 배포한다. 사용하는 타입이나 함수가 들어 있는 파일을 `import`하고 그 폴더를 `-I`로 지정한다.

| 문서 | 내용 |
| --- | --- |
| [문자열](strings.md) | `string`, `StringBuilder`, `Split`, `Format`과 [검증 결과](../dumlet-string-1.0-results.md) |
| [컬렉션과 소유권](collections.md) | `List<T>`, `Stack<T>`, `Queue<T>`, `Pair<T, U>` |
| [게임 수학](math.md) | `Math`, `Vector2`, `Vector3`, `Rect`, `Color` |
| [알고리즘](algorithms.md) | 정렬, 첫 일치 검색, 합계, 클로저 순회 |
| [엔진 프로젝트 이전](migration.md) | 배포, 경로 우선순위, 기존 API와 수명 차이 |
| [검증 결과와 재현 방법](results.md) | 회귀 검사, 힙 계측, 용량 증가 정책 비교 |
| [변경 이력](CHANGELOG.md) | 1.0에서 추가한 동작과 제한 |

## 첫 실행

저장소 루트에서 [빌드](../../README.md#빌드와-실행) 후 [정수 리스트 예제](../../test/stdlib/collections/list_intro.dum)를 실행한다.

```powershell
.\x64Debug\dl.exe -I stdlib/collections test/stdlib/collections/list_intro.dum -o list_demo
.\x64Debug\dvm.exe list_demo.vm
```

출력은 `3 10 30`이다. 이 예제의 `local`은 수동 관리 모드에서 블록을 나갈 때 리스트와 내부 저장소를 해제한다.

```dum
import List;
void printf(string fmt, int value);

int main() {
    local List<int> values = new List<int>();
    values.Add(10);
    values.Add(20);
    values.Add(30);
    printf("%d ", values.GetSize());
    printf("%d ", values.GetOr(0, -1));
    printf("%d", values.GetOr(2, -1));
    return 0;
}
```

## 여러 모듈과 ARC

소스 트리에서는 하위 폴더를 각각 지정한다. [ARC 수명 예제](../../test/stdlib/collections/lifetime.arc.dum)는 실행기가 `import refcnt;`를 앞에 붙인다. 직접 작성할 때도 같은 선언과 컴파일러 및 VM 양쪽의 `-r`이 필요하다. 예를 들어 위 예제 맨 앞에 `import refcnt;`를 추가한 파일을 `demo.dum`으로 저장하면 다음과 같이 실행할 수 있다.

```powershell
.\x64Debug\dl.exe -r -I stdlib/core -I stdlib/collections -I stdlib/math -I stdlib/algorithms -I stdlib/text demo.dum -o demo
.\x64Debug\dvm.exe -r demo.vm
```

배포본에서는 `-I script/stdlib` 하나로 표준 모듈을 찾는다. 모듈 이름은 확장자를 뺀 파일명과 대소문자까지 일치시킨다. `import refcnt;`는 ARC 지원 코드, `import boxing;`은 기본 타입 값을 객체로 감쌀 때 쓰는 [기존 클래스](../../stdlib/core/boxing.dum)를 불러온다. `List<int>`는 박싱이 필요 없다.
