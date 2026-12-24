# Dumlet 실행 예제와 오류 사례

[시작하기](README.md) · [언어 사용법](LANGUAGE.md) · [문법](GRAMMAR.md) · [표준 라이브러리](STDLIB.md)

[배열과 제어 흐름](#배열과-제어-흐름) · [함수와 객체](#함수-객체와-수명) · [문자열과 표준 모듈](#문자열과-표준-모듈) · [비동기](#비동기-작업) · [오류 재현](#실패-원인을-구분하는-예제) · [백엔드](#다른-백엔드에서-실행하기) · [중첩 조합](#중첩-조합을-더-찾는-방법)

저장소 루트에서 [빌드](README.md)한 다음 아래처럼 실행한다. 예제 표의 첫 열은 완전한 소스다. 다른 예제를 실행하려면 마지막 경로를 바꾸고 표에 적힌 컴파일 옵션을 `-o` 앞에 넣는다. `-r`을 쓰는 경우 `out/dvm`에도 `-r`을 준다. 출력은 표준 출력 기준이며 `main`의 반환값과 구별한다.

```bash
out/dumletc --verify-ir -o out/example.vm test/arr_01.dum
out/dvm out/example.vm
```

[배열 예제](test/arr_01.dum)의 출력은 `100`이다. 이 문서에 직접 실린 Dumlet 코드 블록은 `make test-docs`로 검사한다. 컴파일 오류를 설명하는 블록은 지정한 진단이 나와야 통과한다.

## 배열과 제어 흐름

다음 프로그램의 출력은 `12 1`이다. `+=` 왼쪽의 인덱스에서 `i++`가 한 번만 실행된다. 이 문장을 `scores[i++] = scores[i++] + scores[1]`로 풀어 쓰면 인덱스가 두 번 바뀐다.

<!-- dumlet {"output":"12 1"} -->
```dum
void printf(string fmt, int value);

int main() {
    int[] scores = new int[] {5, 7};
    int i = 0;
    scores[i++] += scores[1];
    printf("%d ", scores[0]);
    printf("%d", i);
    delete scores;
    return 0;
}
```

| 실행할 소스와 확인할 동작 | 추가 컴파일 옵션 | 출력 |
|---|---|---|
| [중복 import와 제네릭 함수](test/grammar/declarations/modules.dum) | `-I test/grammar/declarations` | `22` |
| [중첩 배열 초기화와 마지막 쉼표](test/grammar/declarations/arrays.dum) | — | `18` |
| [중첩 if의 else 결합, for 증감식과 do-while](test/grammar/expressions/control.dum) | — | `7,13,18,29,3,3,` |
| [배열 크기의 후위 증가와 조건식으로 얻은 별칭](test/backend/acceptance/cross/array_stride_alias_ternary.dum) | — | `4 3 38` |
| [행과 열 인덱스를 동시에 증가시키는 복합 대입](test/backend/acceptance/cross/matrix_compound_once.dum) | — | `A12B30R1C2W4N1` |
| [열거형 비트 조합과 switch 안의 break·continue](test/backend/acceptance/cross/enum_switch_continue.dum) | — | `18` |
| [변수 교환 후 continue와 break의 값 보존](test/backend/acceptance/cross/phi_swap_continue_break.dum) | — | `14 441 941` |
| [반복 횟수가 0일 때 건너뛰어야 하는 나눗셈](test/backend/acceptance/cross/licm_guarded_division.dum) | — | `2 60` |

전역 초기화가 반복 호출에 미치는 영향은 `out/dvm -t out/example.vm`으로 확인한다. [기본 설정](test/backend/acceptance/cross/repeat_vm_reinit.dum)은 `I40;T41;I40;T41;`을, [컴파일할 때 -init_once를 준 경우](test/backend/acceptance/cross/repeat_vm_init_once.dum)는 `I40;T41;T42;`를 출력한다.

## 함수, 객체와 수명

문자열을 캡처한 함수가 호출될 때마다 같은 변수를 갱신한다. 첫 번째 결과와 두 번째 결과를 따로 보관하면 `a1b/a1bc`가 출력된다. [캡처용 래퍼](stdlib/core/boxing.dum)를 찾을 수 있도록 `-I stdlib/core`를 준다.

<!-- dumlet {"output":"a1b/a1bc","args":["-I","stdlib/core"]} -->
```dum
import boxing;
void printf(string fmt, string value);

int main() {
    string s = "a" + 1;
    local (string)->string append = (string suffix)->string {
        s += suffix;
        return s;
    };
    string first = append("b");
    string second = append("c");
    printf("%s", first + "/" + second);
    return 0;
}
```

| 실행할 소스와 확인할 동작 | 추가 컴파일 옵션 | 출력 |
|---|---|---|
| [함수 인자와 인라인 클로저](test/grammar/expressions/closures.dum) | — | `27,6,` |
| [고차 함수에서 생성한 두 클로저의 독립 상태](test/backend/acceptance/cross/closure_higher_order_independent.dum) | `-I stdlib/core` | `23 78 4 9` |
| [같은 모듈을 두 번 가져온 뒤 클로저를 do-while에서 호출](test/backend/acceptance/cross/duplicate_import_closure_do_loop.dum) | `-I test/test_import` | `15` |
| [continue·break·블록 종료 시 local 소멸자 호출 순서](test/backend/acceptance/cross/local_destructor_loop_exits.dum) | — | `D1B1D2D3E9D9` |
| [분기에서 반환한 클로저가 캡처한 객체의 ARC 수명](test/backend/acceptance/cross/arc_receiver_closure_branch_returns.dum) | `-r -I stdlib/core` | `A3B7D7D3E0` |
| [두 인터페이스에서 같은 객체를 수정하고 조상·가상 메서드 호출](test/backend/acceptance/cross/interfaces_ancestor_virtual.dum) | — | `15 18 1808` |
| [인터페이스 호출에 정수와 실수 인자를 여럿 혼합](test/backend/acceptance/cross/interface_mixed_arguments_spill.dum) | — | `1663` |
| [제네릭 제약 조건을 조상의 조상까지 검사](test/backend/acceptance/roadmap/g4_transitive_subtype.dum) | — | `13` |
| [명시적 타입 인자에 따라 오버로드 선택](test/backend/acceptance/roadmap/g5_explicit_overload.dum) | — | `11 22 33` |
| [제네릭 타입 추론과 배열 인자의 후위 증가](test/backend/acceptance/cross/generic_overload_array_side_effect.dum) | — | `13 80 1` |
| [열거형을 받는 멤버·전역 연산자, 피연산자 순서](test/backend/acceptance/cross/enum_member_global_operator.dum) | — | `1 3 5 105` |
| [두 인터페이스를 통해 실제 객체 타입 조회](test/reflection/ok/interfaces.dum) | — | `LRBoth` |
| [구체화된 자식과 부모의 타입 이름](test/reflection/ok/generics.dum) | — | `Child<int>/Base<float>` |

## 문자열과 표준 모듈

| 실행할 소스와 확인할 동작 | 추가 컴파일 옵션 | 출력 |
|---|---|---|
| [한글과 이모지가 섞인 문자열](test/string/core/utf8.dum) | — | `나한😀` |
| [서식의 중괄호와 인자 순서](test/string/text/format.dum) | `-I stdlib/text -I stdlib/collections` | `{두}/한/` |
| [서로 다른 List 타입을 리플렉션으로 구별](test/reflection/ok/list.dum) | `-I stdlib/collections` | `List<int>/List<float>/42` |
| [인터페이스 타입의 원소 저장과 조회](test/stdlib/collections/interface.dum) | `-I stdlib/collections` | `289 1` |
| [스택과 큐의 순서, 빈 상태의 대체값](test/stdlib/collections/order.dum) | `-I stdlib/core -I stdlib/collections` | `-2 -3 99 1` |
| [같은 키의 상대 순서를 보존하는 정렬](test/stdlib/algorithms/stable.dum) | `-I stdlib/algorithms -I stdlib/collections` | `4 2413` |
| [벡터 이동과 사각형 판정, 색상 제한](test/stdlib/math/motion.dum) | `-I stdlib/math` | `255 0 5 128 25 0 0 9` |

## 비동기 작업

아래 예제는 `twice`를 한 번 호출해 얻은 작업을 두 번 기다린다. 출력 `16 1`에서 `16`은 반환값 두 개의 합이고 `1`은 함수 본문이 시작된 횟수다.

<!-- dumlet {"output":"16 1"} -->
```dum
void printf(string fmt, int value);
int calls;

async Task<int> twice(int x) {
    calls++;
    await nextFrame();
    return x * 2;
}

async Task main() {
    Task<int> shared = twice(4);
    int left = await shared;
    int right = await shared;
    printf("%d ", left + right);
    printf("%d", calls);
}
```

[두 작업을 함께 실행하는 예제](test/async/ok/attack_pair.dum)는 [프레임 시각 파일](test/async/traces/attack_pair.clock)을 지정해 재현한다. 표준 출력은 `220`이다. `--async-trace`로 표준 오류에서 작업 생성·중단·재개 순서를 확인한다.

```bash
out/dumletc --verify-ir -o out/pair.vm test/async/ok/attack_pair.dum
out/dvm --async-trace --async-clock=test/async/traces/attack_pair.clock out/pair.vm
```

아래 표는 DVM 실행 시 `--async-clock=test/async/traces/default.clock`을 사용한다. ARC를 쓰는 소스는 이미 `import refcnt;`를 포함한다.

| 실행할 소스와 확인할 동작 | 추가 컴파일 옵션 | 출력 |
|---|---|---|
| [세 인자에 각각 await 사용](test/async/ok/args.dum) | — | `234` |
| [덧셈 왼쪽의 부수 효과를 재개 후 보존](test/async/ok/evaluate.dum) | — | `54` |
| [반복문 continue와 조건식의 한쪽에서만 대기](test/async/ok/conditional.dum) | — | `25` |
| [논리 연산 단락 평가로 작업 호출 생략](test/async/ok/short_circuit.dum) | — | `2` |
| [하나의 작업을 기다리는 서로 다른 두 함수 호출](test/async/ok/watch.dum) | — | `1727` |
| [시작 전 취소와 대기 중 취소, 재취소](test/async/ok/cancel.dum) | — | `12` |
| [`Task<int[]>`의 결과를 반복해서 읽기](test/async/extended/array.dum) | `-r -I stdlib/core` | `18` |
| [객체의 비동기 메서드](test/async/extended/method.dum) | `-r -I stdlib/core` | `11` |
| [캡처한 정수를 재개 후 사용하는 비동기 클로저](test/async/extended/closure.dum) | `-r -I stdlib/core` | `19` |
| [비동기 제네릭 함수의 int와 float 특수화](test/async/extended/generic.dum) | `-r -I stdlib/core` | `10` |
| [재개 후 GetType과 typeof 비교](test/async/extended/reflect.dum) | `-r -I stdlib/core` | `21` |
| [지역 객체와 문자열을 보유한 대기 작업을 반복 취소](test/async/extended/cancel_managed.dum) | `-r -I stdlib/core` | `20` |

## 실패 원인을 구분하는 예제

문자열 인덱스는 읽기 전용이다. 아래 코드는 컴파일 중 `read-only` 진단이 나온다. 문자를 바꾸려면 `Replace`로 새 문자열을 받는다.

<!-- dumlet {"error":"read-only"} -->
```dum
int main() {
    string s = "A";
    s[0] = 66;
    return 0;
}
```

`await`의 피연산자는 작업이어야 한다. 아래처럼 정수를 직접 기다릴 수 없다. 한 프레임을 기다리려면 `await nextFrame();`을 쓴다.

<!-- dumlet {"error":"await requires a Task"} -->
```dum
async Task main() {
    await 1;
}
```

컴파일 단계에서 실패하면 해당 경로에 이전에 생성한 VM 파일이 있더라도 실행하지 않는다. 실행 오류는 컴파일에 성공한 뒤 DVM이 입력이나 상태를 검사할 때 발생한다.

| 단계 | 오류를 재현하는 소스 | 확인할 조건 |
|---|---|---|
| 컴파일 | [검색 경로에 없는 모듈](test/stdlib/negative/missing_module.dum) | `cannot find import`가 나오면 파일명과 `-I` 순서 확인 |
| 컴파일 | [단락 평가 안의 대입](test/backend/acceptance/cross/reject_assignment_in_short_circuit.dum) | 대입을 별도 문장으로 분리 |
| 컴파일 | [제네릭 상한 위반](test/backend/acceptance/roadmap/g4_reject_unrelated.dum) · [타입 인자 개수 오류](test/backend/acceptance/roadmap/g5_reject_explicit_arity.dum) | 타입의 상속 관계와 인자 수 확인 |
| 컴파일 | [연산자 결과에 대입](test/backend/operators/invalid/index_assign.dum) · [리플렉션 이름 변경](test/reflection/negative/readonly.dum) | 값을 쓸 수 있는 위치인지 확인 |
| 컴파일 | [동기 함수의 await](test/async/invalid/sync_await.dum) · [반환값 없는 작업을 정수로 받기](test/async/invalid/await_void.dum) | 각각 `ASYNC_CONTEXT`, `ASYNC_TYPE` |
| 컴파일 | [음수 리터럴로 지연 요청](test/async/invalid/bad_delay.dum) | `ASYNC_TYPE` |
| 실행 | [함수가 반환한 음수로 지연 요청](test/async/runtime/negative.dum) · [취소한 작업 대기](test/async/runtime/cancelled.dum) | 지연 시간과 작업 상태 확인 |
| 실행 | [문자열 범위 초과](test/string/runtime/substring.dum) · [빈 문자열 검색](test/string/runtime/replace.dum) | 각각 `index out of range`, `empty search string` |
| 실행 | [빈 구분자](test/string/runtime/split.dum) · [닫히지 않은 서식](test/string/runtime/format.dum) | `-I stdlib/text -I stdlib/collections`로 컴파일. 각각 `empty separator`, `invalid format` |

## 다른 백엔드에서 실행하기

아래 명령은 Linux에서 각 백엔드의 도구를 설치하고 빌드한 뒤 사용한다. 같은 소스를 사용하더라도 지원하는 기능과 호스트가 다르다.

| 컴파일 옵션 | 해당 백엔드가 거부하는 소스 | 진단과 대응 |
|---|---|---|
| `--backend=native-c` | [DVM 주소를 직접 할당](test/new_01.dum) | `unsupported external vmalloc.iii`가 나오면 객체나 배열을 `new`로 할당한다. |
| `--backend=wasm` | [동기 진입점](test/arr_01.dum) | `requires async Task main()`에 맞춰 비동기 진입점과 호스트를 준비한다. |
| `--backend=spirv` | [일반 main 함수](test/arr_01.dum) | `missing @compute or @computeFrames kernel`이 나오면 버퍼를 입력받는 계산 커널을 작성한다. |

### Native C와 JIT

[Native C](test/native/)로 배열 예제를 실행하면 `100`이 출력된다. [LLVM JIT 빌드](jit/BUILD.md) 후에는 [정수 계산](test/backend/perf/integer.dum)을 한 세션에서 세 번 실행한다. 결과는 `out/integer.json`의 `runs`에서 확인한다. `answer`는 `15354269`이고 `hits`는 각 실행에서 기계어로 진입한 횟수다.

```bash
out/dl --backend=native-c --native-exe --opt=2 test/arr_01.dum -o out/arr01
out/arr01
out/dumlet-jit --jit=auto --repeat=3 --jit-stats=out/integer.json test/backend/perf/integer.dum
```

### Wasm과 SPIR-V

[Node.js 호스트](test/async/wasm/host.mjs)에서 DVM 예제와 같은 시계를 지정한다. Wasm 실행 결과도 `220`이어야 한다.

```bash
out/dumletc --verify-ir --backend=wasm --opt=2 -o out/pair.wasm test/async/ok/attack_pair.dum
node test/async/wasm/host.mjs out/pair.wasm test/async/traces/attack_pair.clock ok
```

Vulkan에서는 [버퍼를 받는 @compute](test/async/vulkan/increment.dum), [여러 프레임에 걸친 @computeFrames](test/async/vulkan/frames.dum), [Tidal Halo 셰이더](samples/spirv/tidal_halo.dum)를 참고한다. [샘플 실행 안내](samples/spirv/README.md)에 따라 `./samples/spirv/run.sh --check`로 화면을 열지 않고 결과를 확인할 수 있다.

[GPU 작업을 제출하고 CPU 작업을 이어가는 예제](test/async/vulkan/submit.dum)는 [Vulkan 호스트](test/async/vulkan/host.c)가 필요하다. 이 소스를 독립 DVM으로 실행하면 실패한다. [검사 스크립트](test/async/run.py)가 독립 실행 실패와 호스트 연동 성공을 모두 확인한다.

## 중첩 조합을 더 찾는 방법

[중첩 문법 검사](test/nested/README.md)는 정상 448개와 오류 64개를 생성한다. 목록에서 이름을 고른 뒤 한 개씩 실행한다. 첫 줄에 출력되는 디렉터리 아래의 `input.dum`에 실제 코드가 있고 `cases.jsonl`에 기대 출력이나 진단이 있다. 오류 사례에는 같은 문장을 고친 `repaired.dum`도 남는다.

```bash
python3 test/nested/run.py --list --group tasks
python3 test/nested/run.py --backend all --case tasks-two-waiters-short-circuit
python3 test/nested/run.py --backend all --case objects-closure-triangle
python3 test/nested/run.py --backend jit --case storage-array-rows-neighbor-branch
python3 test/nested/run.py --case reject-switch-await-int
```

`make test-nested`는 DVM의 두 최적화 설정을 검사한다. `make test-nested-all`은 사례별로 지원하는 JIT·Native C·Wasm 경로까지 검사한다. 비동기 코드의 JIT 실행은 DVM으로 전환된다. Vulkan은 [별도 GPU 검사](test/nested/README.md#spir-v와-vulkan)로 실행한다.
