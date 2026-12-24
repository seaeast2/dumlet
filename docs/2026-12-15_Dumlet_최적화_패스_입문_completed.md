# Dumlet 최적화 패스 입문: 어느 단계에서 코드가 줄어들까?

[SSA 입문](2026-12-15_Dumlet_SSA_입문_completed.md) · [기본 최적화 설계](backend/2026-12-12_08A_패스_관리와_스칼라_최적화_completed.md) · [ARC·SSA 확장 기록](2026-12-12_Dumlet_ARC와_SSA_기반_백엔드_최적화_개발계획_completed.md)

**먼저 볼 부분:** 3절의 상수 분기 예제와 7절의 덤프 읽기. 그림 속 IR은 원리 설명용이며, 실제 덤프의 값 번호와 어떤 단계에서 먼저 바뀌는지는 다를 수 있다.

## 1. 패스는 IR에 한 가지 작업을 적용하는 단계다

IR은 컴파일러가 소스와 DVM 명령 사이에서 다루는 중간 표현이다. 어떤 패스는 코드를 바꾸고, 어떤 단계는 값을 바꾸지 않고 관계만 조사한다. 예를 들어 `load-cse`는 중복 읽기를 없애지만, 이를 위한 Memory SSA는 어떤 쓰기가 읽기에 영향을 주는지 분석한다.

```mermaid
flowchart LR
    A[".dum 소스"] --> B["파싱과 타입 검사"]
    B --> C["IR 생성"]
    C --> D["SSA와 최적화<br/>옵션에 따라 실행"]
    D --> E["DVM 명령 선택"]
    E --> F["레지스터·스택 위치 결정"]
    F --> G[".vm 출력"]
```

| 설정 | 의미 |
| --- | --- |
| `--opt=0 --regalloc=stack` | 기본값. SSA와 이 문서의 IR 최적화 패스는 건너뛴다. |
| `--opt=0 --ssa-roundtrip` | SSA 구성과 `Phi` 제거를 시험한다. |
| `--opt=1` | SSA를 만들고, 상수·분기·중복 계산·죽은 코드를 정리한 뒤 `Phi`를 제거한다. |
| `--opt=2` | O1의 앞부분을 실행하고, 전역 공통식·메모리·루프 등 추가 변환을 적용한 뒤 `Phi`를 제거한다. |
| `--regalloc=stack\|linear` | **값을 어디에 놓을지** 정한다. O2/stack과 O2/linear는 같은 최적화 수준에 다른 할당기를 쓰는 조합이다. |

`-d`는 일반 O0/stack에서만 가능하다. `--disable-pass`와 `--unroll-factor`는 O2에서만 지정한다. 설정과 실제 순서는 [옵션 정의](../dumlet/backend/CompileOptions.h)와 [Pipeline.cpp](../dumlet/backend/passes/Pipeline.cpp)를 기준으로 설명한다.

## 2. O1과 O2의 실제 순서

### O1: 상수를 발견한 뒤 필요 없어진 코드까지 없앤다

```mermaid
flowchart LR
    A["ssa<br/>지역 슬롯 승격"] --> B["propagate<br/>값 전파"]
    B --> C["sccp<br/>상수와 실행 가능한 경로 분석"]
    C --> D["simplify<br/>식과 분기 단순화"]
    D --> E["local-cse<br/>블록 안 중복식 재사용"]
    E --> F["simplify → dead<br/>최대 3회, 변경 없으면 종료"]
    F --> G["edges<br/>Phi를 간선별 복사로 변환"]
```

- **`propagate`와 `sccp`:** 둘 다 알려진 값을 활용한다. SCCP는 상수뿐 아니라 어떤 분기 간선에 실행이 도달할 수 있는지 함께 분석한다.
- **`simplify`와 `dead`:** 조건을 알게 된 분기를 정리하고, 결과를 아무도 쓰지 않으며 제거해도 안전한 명령을 없앤다. 결과를 쓰지 않는다는 이유로 출력 호출까지 지우지는 않는다.
- **`local-cse`:** 한 블록 안에서 이미 계산한 같은 식을 재사용한다. CSE는 공통 부분식 제거라는 뜻이다.
- **`edges`:** SSA를 끝내기 위한 단계다. `Phi`를 간선별 복사로 바꾸며, 복사를 실제 이동 명령으로 푸는 일은 뒤에서 한다.

### O2: 함수와 블록 경계 너머도 보고, 끝에서 다시 정리한다

아래는 확장 패스를 켠 O2 기준이다. O1의 마지막 `edges`는 O2의 추가 단계가 모두 끝날 때까지 실행하지 않는다.

```mermaid
flowchart TD
    A["O1 앞부분: ssa부터 첫 정리까지"] --> B["ptr-ssa → inline"]
    B --> C{"인라이닝에 성공했나?"}
    C -->|"예"| D["바뀐 호출자에만<br/>propagate → sccp → 정리"]
    C -->|"아니요"| E["global-cse → memory"]
    D --> E
    E --> F["Memory SSA 분석과 선택적 덤프"]
    F --> G["load-cse → arc-opt → stack-objects"]
    G --> H["licm → unroll"]
    H --> I["propagate → sccp → 정리"]
    I --> J["edges"]
```

| 패스 | 무엇을 줄이나 | 어떤 경우에는 그대로 두나 |
| --- | --- | --- |
| `ptr-ssa` | 안전한 비소유 포인터 슬롯의 읽기·쓰기 | 주소가 노출되거나 소유권 추적이 필요할 때 |
| `inline` | 작은 스칼라 함수의 직접 호출 | 재귀, 간접 호출, FFI 또는 효과가 있는 함수 등 |
| `global-cse` | 여러 블록의 중복 계산 | 먼저 계산한 값이 이후 모든 경로에서 존재한다고 보장할 수 없을 때 |
| `memory` | 제한된 지역 저장소의 불필요한 읽기·쓰기 | 주소 겹침, 접근 범위 또는 관찰 가능한 효과가 불명확할 때 |
| `load-cse` | 같은 메모리 상태에서의 중복 읽기 | 사이에 겹치는 쓰기가 있을 수 있거나 앞선 읽기를 못 지날 때 |
| `arc-opt` | 일부 자동 참조 수 증감 쌍 | `refcnt`, 수거, 호출 등에서 참조 수 변화가 보일 수 있을 때 |
| `stack-objects` | 아주 제한된 지역 객체의 힙 할당 | 객체가 반환·캡처되거나 크기·수명 등 조건을 증명할 수 없을 때 |
| `licm` | 루프에서 매번 반복하는 불변 계산 | 루프가 0회일 때 밖에서 먼저 계산하면 동작이 달라질 수 있을 때 |
| `unroll` | 반복 횟수를 증명한 작은 정수 루프의 역방향 분기 | 오버플로, 코드 크기, 중첩·부작용 등의 제한에 걸릴 때 |

- `--disable-pass=ssa-opt`는 **확장 묶음만** 끈다. O1 기반과 `global-cse`, `memory`, `licm`은 남는다. O0로 바뀌지 않는다.
- `--disable-pass=memory-ssa`는 이에 의존하는 `load-cse`, `arc-opt`, `stack-objects`의 변환도 건너뛰게 한다. 패스마다 옵션을 반복해서 지정할 수 있다.
- 그림의 Memory SSA는 **논리적인 분석 위치**다. 별도 `memory-ssa` 단계는 덤프·단계별 검증을 요청했거나 `load-cse`를 끈 조건에서 실행되며, 확장과 해당 분석이 활성화되어 있어야 한다. 이를 쓰는 변환들은 필요할 때 분석을 다시 계산한다.

## 3. 예제 A: 상수 하나로 분기와 계산이 줄어든다

```dum
void printf(string fmt, int n);

int main() {
    int n = 3;
    int result = 0;
    if (n > 0) {
        result = n + 4;
    } else {
        result = 99;
    }
    printf("%d", result);
    return 0;
}
```

```mermaid
flowchart TD
    A["SSA: 합류에서 result 값 선택"] --> B["전파: n은 3"]
    B --> C["상수 접기: 3 > 0은 참, 3 + 4는 7"]
    C --> D["거짓 경로는 도달하지 않음"]
    D --> E["합류에 남는 값은 7"]
    E --> F["printf로 7 출력"]
```

SSA 직후에는 합류의 `Phi`에 참·거짓 양쪽 입력이 보일 수 있다. 조건이 참으로 확정되면 거짓 경로를 지울 수 있고, 합류는 7로 단순화된다. O0에서도 출력은 `7`이어야 한다. **출력이 같은지**와 **어떤 계산이 없어졌는지**는 각각 VM 실행과 덤프로 확인한다.

## 4. 예제 B: 함수를 펼쳐도 인자는 한 번만 평가한다

`twice(n)`이 `n + n`을 반환한다고 하자. 호출 `twice(visits++)`를 `visits++ + visits++`로 바꾸면 증가가 두 번 일어나서 틀린 변환이다. 인라이닝은 호출부에서 **한 번 계산한 값**을 함수 본문의 두 사용처에 연결한다.

```mermaid
flowchart LR
    A["visits++ 한 번 평가"] --> B["증가 전 값 v"]
    B --> C["원래: twice(v) 호출"]
    B --> D["인라이닝 후: v + v"]
```

[패스 회귀 테스트](../test/backend/ssa_matrix.py)는 인라이닝과 반복에서 평가 횟수 및 출력이 유지되는지 확인한다. 호출이 사라지면 뒤 패스의 변환 후보가 달라질 수 있어, 파이프라인은 인라이닝 후 **바뀐 호출자**를 다시 정리한다.

## 5. 예제 C: 같은 주소를 두 번 읽어도 항상 합칠 수는 없다

**값 SSA**는 “이 값이 어디서 정의됐나?”를, **Memory SSA**는 “이 읽기가 관찰하는 메모리 상태는 어느 쓰기의 영향을 받았나?”를 추적한다. 분석 덤프의 `MemoryDef`는 메모리를 바꿀 수 있는 명령, `MemoryUse`는 메모리 상태를 읽는 명령, `MemoryPhi`는 여러 경로의 메모리 상태가 합쳐지는 지점을 나타낸다.

```mermaid
flowchart TD
    A["첫 읽기: a = load p"] --> B{"두 번째 읽기까지<br/>p에 영향을 줄 수 있나?"}
    B -->|"영향 없음을 증명"| C["앞선 읽기가 항상 실행됐다면<br/>b = load p 대신 b = a"]
    B -->|"겹칠 수 있는 쓰기나 미확인 호출"| D["두 번째 읽기를 유지"]
```

주소가 겉보기에는 같아도 시작 주소·변위, 폭, 정렬, 타입을 따져야 한다. 가운데의 `store q`가 `p`와 겹칠 수 있으면 기존 읽기를 재사용하지 않는다. 앞의 읽기가 뒤의 읽기보다 먼저 실행됨도 보장해야 한다. [중복 읽기 구현](../dumlet/backend/passes/MemorySSA.cpp)에서 실제 비교 조건을 볼 수 있다.

참조 수 최적화에도 비슷한 관찰 기준이 있다. 중간에서 참조 수를 읽거나 수거·소멸 동작을 관찰할 수 있다면, 증가와 감소가 나중에 상쇄되더라도 원래 연산을 유지한다.

```mermaid
flowchart LR
    A["자동 참조 수 증가와 감소"] --> B{"사이의 참조 수·수명 변화를<br/>관찰할 수 있나?"}
    B -->|"refcnt, 수거, 미확인 호출 등"| C["증감 유지"]
    B -->|"관찰 불가이며 나머지 조건 충족"| D["자동 증감 쌍 제거 가능"]
```

## 6. LICM과 루프 전개는 다른 일을 한다

루프 안에서 `a + b`가 매번 같고, 루프가 돌지 않아도 미리 계산해도 안전하다면 LICM은 그 식만 앞으로 옮긴다. 반면 루프 전개는 여러 번 반복할 본문을 펼쳐 되돌아가는 분기를 줄인다. 루프가 0회일 수 있으면 본문의 `100 / n`을 밖에 옮겨 예전에는 없던 오류를 만들어서는 안 된다.

```mermaid
flowchart TD
    A["루프 최적화"] --> B["LICM: 반복과 무관한 계산"]
    A --> C["전개: 안전한 반복 횟수"]
    B --> D["k = a + b를 밖에서 한 번<br/>sum += k는 매번 실행"]
    C --> E["본문을 펼쳐 분기 감소<br/>대신 코드 크기가 커질 수 있음"]
```

`--unroll-factor=2`, `--unroll-factor=4`는 부분 전개를 비교하기 위한 O2 옵션이다. 항상 전개된다는 뜻은 아니다. [메모리·루프 설계](backend/2026-12-12_08B_메모리_루프_DVM_최적화_completed.md)와 [전개 구현](../dumlet/backend/passes/Unroll.cpp)을 참고한다.

## 7. 직접 덤프로 패스 따라가기

Windows에서 x64 Debug 도구를 빌드한 뒤, 예제 A를 `test\tmp\pass-demo.dum`으로 저장한다. 저장소 루트에서 아래를 실행한다. 다시 실행할 때는 새 덤프 폴더를 지정한다.

```powershell
.\x64Debug\dl.exe --opt=0 --regalloc=stack --verify-ir --dump-ir=test\tmp\pass-o0 test\tmp\pass-demo.dum -o test\tmp\pass-o0-result
if ($LASTEXITCODE -ne 0) { throw "O0 빌드 실패" }
.\x64Debug\dvm.exe test\tmp\pass-o0-result.vm

.\x64Debug\dl.exe --opt=2 --regalloc=stack --verify-ir --dump-ir=test\tmp\pass-o2 test\tmp\pass-demo.dum -o test\tmp\pass-o2-result
if ($LASTEXITCODE -ne 0) { throw "O2 빌드 실패" }
.\x64Debug\dvm.exe test\tmp\pass-o2-result.vm
```

```mermaid
flowchart LR
    A["출력과 종료 결과 비교"] --> B["lowered.txt → ssa.txt<br/>IR과 SSA의 출발점"]
    B --> C["번호-패스명.txt<br/>어느 단계에서 바뀌었나"]
    C --> D["optimized.txt → 마지막 edges 덤프<br/>Phi 제거 전후"]
    D --> E["machine.txt · allocated.txt<br/>명령과 할당 위치"]
```

| 파일 | 확인할 내용 |
| --- | --- |
| `lowered.txt` | 최적화 이전의 IR. 일반 O0에서도 생성된다. |
| `ssa.txt` | 일반 슬롯 승격 직후. O1/O2 및 SSA 왕복에서 생성된다. |
| `번호-패스명.txt` | 각 단계 직후의 IR. 순번은 켠 옵션과 실제 반복 횟수에 따라 달라진다. |
| `optimized.txt` | O1/O2 최적화 후, `Phi` 제거 전. 마지막 `*-edges.txt`는 제거 후다. |
| `memory-ssa.txt` | 해당 분석을 덤프했을 때의 함수별 메모리 상태와 관계. |
| `stats.txt` · `timings.txt` | 크기 증감과 후보·적용·거부 내역, 패스 시간(ms). 모든 패스가 상세 거부 사유를 기록하는 것은 아니다. |
| `machine.txt` · `allocated.txt` · `final.txt` | 기계 표현, 할당 결과, 최종 VM 텍스트. |

특정 패스의 효과를 살펴보려면 같은 O2·할당기를 유지한 채 `--disable-pass=inline`처럼 한 가지만 바꾸고 새 폴더에 덤프한다. 마지막 VM 파일만 비교하면 뒤 패스에서 생긴 변화까지 섞인다. 먼저 해당 단계의 앞뒤 IR을 비교한다. `--verify-ir`는 IR 구조의 검사이고, 프로그램 의미가 같다는 판단은 기대 출력·오류·객체 수명 검사로 별도로 내린다.

**속도를 볼 때:** `timings.txt`는 컴파일러가 패스에 쓴 시간이다. VM 실행 시간은 아니다. 정적 명령 수가 줄어도 시작 비용, 실제 실행 경로, 스필에 따라 더 빨라지지 않을 수 있다. [백엔드 벤치마크 절차](../test/backend/README.md)와 [측정 기록](../test/backend/results.md)을 참고한다. 문서 작성 중에는 새 Windows 실행이나 시간 측정을 하지 않았다.
