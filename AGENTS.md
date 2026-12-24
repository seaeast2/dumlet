# Dumlet 코드 작성과 검증

## .dum 파일을 작성할 때

1. [LANGUAGE.md](LANGUAGE.md)에서 해당 문법의 사용법과 [대상별 지원 범위](LANGUAGE.md#기능-지원-현황)를 확인한다. 요청한 실행 대상과 메모리 모드는 주변 소스와 실행 명령에서도 확인한다.
2. 선언, 연산자 결합, 타입 인자, `async`와 `await`의 문맥은 [GRAMMAR.md](GRAMMAR.md)를 따른다. [dumlet.g4](dumlet.g4)에서 같은 규칙을 ANTLR 4로 읽을 수 있다. 실제 컴파일에는 [C++ 렉서와 재귀 하향 파서](dumlet/frontend/)를 쓴다.
3. 모듈, 함수 이름과 인자, 반환값의 소유권은 [STDLIB.md](STDLIB.md)와 [실제 소스](stdlib/)에서 확인한다. [EXAMPLES.md](EXAMPLES.md)에서 가장 가까운 실행 예를 찾는다. 다른 언어의 클래스, 키워드, 표준 API를 임의로 추가하지 않는다.
4. 코드가 여러 기능을 조합한다면 [중첩 테스트](test/nested/README.md)와 해당 기능의 성공·실패 예제를 함께 확인한다.

### 자주 틀리는 부분

- 파일 첫머리에 `import List;`처럼 쓰고 컴파일할 때 `-I stdlib/collections`를 전달한다. 외부 함수는 호출할 시그니처로 선언한다.
- 제네릭 함수는 `<T> T identity(T x)` 순서로 선언한다. 중첩 타입은 `Box<Box<int> >`처럼 닫는 꺾쇠를 띄운다.
- 반복은 `for (int i = 0; i < n; i++)`처럼 쓴다. 대입은 독립 문장으로 쓰고, 비교는 `==`를 쓴다. `for (T x : xs)`는 일반 컴파일에서 거부된다.
- 부모 메서드 호출은 `Base.method()`, 타입 검사는 `x is Player`를 사용한다. 지역 객체의 수명, 명시적 해제, ARC는 [메모리 관리](LANGUAGE.md#메모리-관리)를 따른다.
- 비동기 진입점은 `async Task main()`이다. `Task<T>`에서 결과를 받을 때 `T value = await task;`를 쓴다. Vulkan 계산 진입점은 [실제 셰이더](samples/spirv/tidal_halo.dum)를 참고한다.

## 확인 순서

저장소 루트에서 [빌드와 실행](README.md#빌드와-실행)에 따라 도구를 준비한다. 아래의 입력 경로, 모듈 경로와 출력 파일명은 작업에 맞게 바꾼다.

```bash
out/dumletc --parse-only -I stdlib/collections test/stdlib/collections/list_intro.dum
out/dumletc --verify-ir -I stdlib/collections -o out/list.vm test/stdlib/collections/list_intro.dum
out/dvm out/list.vm
```

- 이 예제의 출력은 `3 10 30`이다. 구문 통과 후에도 의미 분석이나 대상별 코드 생성 단계에서 거부될 수 있다. 컴파일 성공을 확인하고 이번에 생성한 파일로 출력과 종료 상태를 검사한다.
- ARC가 필요한 예제에는 컴파일러와 DVM 양쪽에 `-r`을 적용한다. DVM 이외의 대상은 [실행 예제](EXAMPLES.md#다른-백엔드에서-실행하기)에 따라 해당 도구로 확인한다. 실행하지 못한 대상은 구분해서 보고한다.
- 문법을 바꿀 때는 파서, [GRAMMAR.md](GRAMMAR.md), [사용법](LANGUAGE.md), [규칙별 검사](test/grammar/README.md)를 함께 갱신한다. 기존의 날짜별 계획 문서는 당시 결정과 결과를 확인할 때 사용한다.
- EBNF를 수정한 뒤 `python3 test/grammar/sync_antlr.py --write`로 [dumlet.g4](dumlet.g4)를 다시 생성한다. ANTLR 전용 표기나 주석은 [생성기](test/grammar/sync_antlr.py)에서 수정한다.
- 문서의 `dum` 코드 블록에는 [예상 출력 또는 진단](test/grammar/README.md#문서-예제-작성)을 붙이고 `make test-docs`를 실행한다. 컴파일러나 VM을 수정했다면 영향받는 회귀 검사도 실행한다.
