# Dumlet SSA 입문: `x`에 대입한 값은 어디로 갈까?

[최적화 패스 입문](2026-12-15_Dumlet_최적화_패스_입문_completed.md) · [SSA 설계 기록](backend/2026-12-12_07A_지역_변수의_SSA_변환과_검증_completed.md) · [SSA 제거 설계 기록](backend/2026-12-12_07B_SSA_제거와_병렬_복사_completed.md)

**먼저 볼 그림:** 1절의 ① 초기 IR → ② SSA IR → ③ SSA 제거. 같은 `if`문을 세 번 읽으면 각 단계의 역할을 구분할 수 있다.

SSA(Static Single Assignment)는 **IR의 값 이름 하나에 정의를 하나만 두는 표현 방식**이다. `.dum`에서 같은 변수에 여러 번 대입해도 된다. 컴파일러가 대입으로 생긴 값을 서로 다른 이름으로 표현한다. IR은 소스와 DVM 명령 사이에서 컴파일러가 다루는 중간 표현이다.

```mermaid
flowchart LR
    A[".dum 소스"] --> B["초기 IR<br/>가변 지역 변수는 슬롯에 읽고 쓰기"]
    B --> C["SSA 승격<br/>슬롯 대신 값 사용, 필요한 합류에 Phi"]
    C --> D["O1 또는 O2 최적화"]
    C -->|"O0 + SSA 왕복 검사"| E["SSA 제거<br/>Phi를 경로별 복사로 바꾸기"]
    D --> E
    E --> F["DVM 명령 선택과 위치 할당"]
    B -->|"기본 O0는 SSA를 건너뜀"| F
    F --> G[".vm 파일"]
```

## 1. 같은 프로그램을 세 번 읽기

아래를 `choose.dum`으로 저장한다. `choose(true, 4, 9)`는 5, `choose(false, 4, 9)`는 10을 반환한다. 예상 출력은 `5 10`이다.

```dum
void printf(string format, int value);

int choose(bool c, int a, int b) {
    int x = 0;
    if (c) {
        x = a;
    } else {
        x = b;
    }
    return x + 1;
}

int main() {
    printf("%d ", choose(true, 4, 9));
    printf("%d", choose(false, 4, 9));
    return 0;
}
```

아래 그림의 `x`, `yes`, `no`, `join`과 값 번호는 설명용이다. 실제 덤프에서는 슬롯·블록·값에 번호가 붙고 초기화, 인자 저장, 상수 명령 등이 더 보일 수 있다.

### ① 초기 IR: 두 경로가 같은 슬롯에 쓴다

**슬롯**은 지역 변수의 값을 보관하는 IR의 저장 위치다. 명령 묶음을 **블록**, 한 블록에서 다음 블록으로 가는 화살표를 **간선**이라고 한다. 이 지도가 제어 흐름 그래프(CFG)다.

```mermaid
flowchart TD
    E["entry<br/>x 초기화, c 검사"]
    Y["yes<br/>StoreSlot x, a"]
    N["no<br/>StoreSlot x, b"]
    J["join<br/>v0 = LoadSlot x<br/>v1 = Add v0, 1<br/>Return v1"]
    E -->|"참"| Y
    E -->|"거짓"| N
    Y --> J
    N --> J
```

`v0`와 `v1` 같은 임시값은 여기서도 각각 한 번 정의된다. 여러 번 바뀔 수 있는 것은 **`x` 슬롯에 담긴 값**이다.

### ② SSA IR: 합류한 경로에 따라 값을 고른다

컴파일러가 `x` 슬롯을 안전하게 없앨 수 있다면, 슬롯 읽기와 쓰기를 값 연결로 바꾼다. 이 변환이 **승격**이다. 합류 지점의 `Phi`(파이)는 방금 어느 블록에서 왔는지에 따라 입력을 고른다.

```mermaid
flowchart TD
    E["entry<br/>c 검사"]
    Y["yes"]
    N["no"]
    J["join<br/>x1 = Phi: yes면 a, no면 b<br/>v1 = Add x1, 1<br/>Return v1"]
    E -->|"참"| Y
    E -->|"거짓"| N
    Y -->|"a를 전달"| J
    N -->|"b를 전달"| J
```

| 실제로 지난 경로 | `Phi`가 받는 값 | 반환 |
| --- | --- | --- |
| `entry → yes → join` | `a = 4` | 5 |
| `entry → no → join` | `b = 9` | 10 |

`Phi`는 조건 `c`를 다시 검사하지 않는다. 앞에서 이미 선택한 **진입 간선**이 입력을 결정한다.

### ③ SSA 제거: 합류 전에 각 경로가 공통 위치에 복사한다

DVM은 `Phi`를 실행하지 않는다. 컴파일러가 `Phi`를 없애고 각 간선에 해당하는 복사를 넣는다. 이 예에서는 `yes`와 `no`의 후속 블록이 각각 하나라서, 두 블록의 끝에 놓으면 된다.

```mermaid
flowchart TD
    E["entry<br/>c 검사"]
    Y["yes<br/>경로별 복사: x1 ← a"]
    N["no<br/>경로별 복사: x1 ← b"]
    J["join<br/>v1 = Add x1, 1<br/>Return v1"]
    E -->|"참"| Y
    E -->|"거짓"| N
    Y --> J
    N --> J
```

같은 `x1`을 두 곳에서 쓸 수 있는 것은 이 단계가 이미 SSA 밖이기 때문이다. 한 번의 실행에서는 두 복사 중 하나만 지나간다. 이 복사는 명령 선택에서 병렬 복사 그룹으로 전달되고, 할당 이후 실제 레지스터나 스택 위치 사이의 이동으로 바뀐다.

## 2. dumlet은 어디에 Phi를 넣을까?

**지배 관계**는 “이 블록에 도착하려면 저 블록을 반드시 지나야 하는가?”다. 위 예제의 `entry`는 `join`을 지배하지만 `yes`는 지배하지 않는다. `no`를 통해서도 `join`에 도착할 수 있다. **지배 경계**는 한 블록이 전체를 지배하지는 않지만 일부 유입 경로를 지배하는 합류점을 찾는 데 쓰인다. 위 그림에서는 `join`이 `yes`와 `no`의 지배 경계에 있다.

[SSA.cpp](../dumlet/backend/passes/SSA.cpp)의 `promoteSlots`와 `place`는 다음 순서로 움직인다.

1. **그래프를 정리한다.** 도달 불가 블록과 무효해진 `Phi` 입력을 정리한다. 기존 진입 블록으로 돌아오는 간선이 있으면 그 앞에 새 진입 블록을 둔다.
2. **후보 슬롯을 고른다.** 일반 `ssa`는 포인터가 아닌 슬롯부터 본다. 주소를 쓰거나 노출한 슬롯, 고정 슬롯·프레임 객체, 중단점이 붙거나 4바이트 폭·정렬 조건과 맞지 않는 접근은 승격하지 않는다. 저장 전에 읽힐 수 있는 경로가 있어도 기존 슬롯을 보존한다.
3. **합류하고 이후에 읽히는 곳에만 `Phi`를 넣는다.** 저장 블록들의 지배 경계를 따라가되, 들어온 값이 쓰이기 전에 덮어써진다면 넣지 않는다. 새 `Phi`도 정의이므로 다음 합류 후보에 영향을 줄 수 있다.
4. **지배 트리를 순회하며 현재 값을 넘겨준다.** 저장을 만나면 현재 값을 바꾸고, 읽기를 만나면 사용처를 그 값에 연결한다. 후속 블록의 `Phi`에 현재 값을 입력한 뒤, 블록을 떠날 때 이전 상태를 복원한다. 이 복원 때문에 한쪽 분기의 대입이 다른 분기로 새지 않는다.

```mermaid
flowchart TD
    Y["yes에서 x 저장"] --> J["join: 서로 다른 정의가 합류"]
    N["no에서 x 저장"] --> J
    J --> Q{"들어온 x를 나중에 읽는가?"}
    Q -->|"새 저장 전에 읽을 수 있음"| P["x에 Phi 배치"]
    Q -->|"읽기 전에 반드시 덮어씀"| S["x의 Phi 생략"]
```

O2의 별도 `ptr-ssa`는 안전하다고 판정한 **비소유(`Borrowed`) 포인터 슬롯**만 더 승격한다. 값 SSA가 모든 객체 필드와 배열 원소를 별도의 SSA 값으로 바꾸는 것은 아니다. 그런 메모리 읽기에 영향을 주는 쓰기를 추적하는 **Memory SSA**는 [패스 입문](2026-12-15_Dumlet_최적화_패스_입문_completed.md)에서 따로 다룬다.

## 3. 반복문의 Phi: 처음과 다음 바퀴

`i = 0`으로 시작해 `i < n` 동안 `i++`를 실행한다고 하자. 루프 헤더에 처음 들어갈 때는 0, 한 바퀴 뒤 돌아올 때는 그 바퀴에서 계산한 `i + 1`이 필요하다.

```mermaid
flowchart TD
    E["entry<br/>초기값 0"] -->|"첫 진입"| H["header<br/>i1 = Phi: entry면 0, back이면 i2<br/>i1과 n 비교"]
    H -->|"계속"| B["back<br/>i2 = i1 + 1"]
    B -->|"되돌아오는 간선"| H
    H -->|"종료"| X["exit"]
```

`n = 2`이면 헤더가 읽는 값은 0, 1, 2 순서다. `n = 0`이면 본문을 돌지 않아 `i2`를 읽지 않는다. 덤프에서 `i2`의 정의가 `Phi`보다 뒤에 보여도 정상이다. [IR 검증기](../dumlet/backend/ir/Verify.cpp)는 `Phi`의 입력을 **그 선행 블록의 끝에서** 사용한 것으로 검사한다. 일반 명령의 사용 지점 검사와 다른 부분이다.

## 4. 복사를 둘 위치와 두 값의 교환

| 간선 `P → J` | 복사 위치 |
| --- | --- |
| `P`의 후속 블록이 하나 | `P`의 끝 |
| `P`의 후속 블록이 여럿이고 `J`의 선행 블록은 하나 | `J`의 시작 |
| `P`의 후속과 `J`의 선행이 모두 여럿 | 간선을 나눠 새 블록에 배치 |

마지막 경우를 **임계 간선**이라 한다. `P` 끝에 넣으면 다른 목적지로 갈 때도 복사가 실행되고, `J` 앞에 넣으면 다른 곳에서 온 경로에도 적용된다. 중간 블록을 두면 정확히 `P → J`였던 경로에만 복사가 실행된다.

```mermaid
flowchart LR
    P["P: 분기"] -->|"J로 갈 때만"| S["새 블록<br/>경로별 복사"]
    P --> O["다른 목적지"]
    S --> J["J: 합류"]
    Q["다른 선행 블록"] --> J
```

같은 간선의 여러 복사는 **동시에** 일어나는 의미다. `r1 ← r2, r2 ← r1`을 그대로 차례로 실행하면 원래 `r1`을 잃는다. 실제 이동으로 풀 때에는 임시 위치로 값을 보존한다.

```mermaid
flowchart LR
    A["시작<br/>r1 = 3, r2 = 7"] --> B["tmp ← r1<br/>tmp = 3"]
    B --> C["r1 ← r2<br/>r1 = 7"]
    C --> D["r2 ← tmp<br/>r2 = 3"]
```

## 5. 직접 덤프로 확인하기

Windows 빌드를 완료한 뒤 저장소 루트에서 실행한다. 위 예제를 `test\tmp\choose.dum`에 둔다. `dl.exe`의 `-o`에는 `.vm`을 붙이지 않는다.

```powershell
.\x64Debug\dl.exe --opt=0 --regalloc=stack test\tmp\choose.dum -o test\tmp\choose-base
if ($LASTEXITCODE -ne 0) { throw "기준 빌드 실패" }
.\x64Debug\dvm.exe test\tmp\choose-base.vm

.\x64Debug\dl.exe --opt=0 --regalloc=stack --ssa-roundtrip --verify-ir --dump-ir=test\tmp\choose-ssa-dump test\tmp\choose.dum -o test\tmp\choose-ssa
if ($LASTEXITCODE -ne 0) { throw "SSA 왕복 빌드 실패" }
.\x64Debug\dvm.exe test\tmp\choose-ssa.vm
```

두 실행의 예상 출력은 `5 10`이다. 다시 실행할 때는 새 출력 이름과 덤프 폴더를 사용한다. 그림과 출력은 소스에서 설명을 위해 구성한 예이며, 이 문서 작성 중 Windows 실행 결과를 새로 채집하지 않았다.

```mermaid
flowchart LR
    A["lowered.txt<br/>x 슬롯 읽기·쓰기"] --> B["ssa.txt / 1-ssa.txt<br/>승격된 슬롯과 Phi"]
    B --> C["2-edges.txt<br/>Phi 대신 간선별 복사"]
    C --> D["machine.txt · allocated.txt<br/>기계 명령과 할당 정보"]
    D --> E["final.txt<br/>최종 VM 텍스트"]
```

`--ssa-roundtrip`은 중간 최적화 없이 SSA 구성과 제거를 시험한다. 그래서 일반 O0에는 `ssa.txt`가 없고, O0 왕복에는 `optimized.txt`가 없다. `-d`나 O1/O2와 왕복 옵션을 함께 쓰지 않는다. [컴파일 진입점](../dumlet/main.cpp), [옵션 정의](../dumlet/backend/CompileOptions.h), [패스 실행 순서](../dumlet/backend/passes/Pipeline.cpp)에서 파일명과 옵션을 확인할 수 있다.

**읽는 순서:** `lowered.txt`에서 `choose`의 `x` 슬롯을 찾고, `ssa.txt`에서 입력이 어느 간선에서 오는지 본 뒤, `2-edges.txt`에서 그 간선의 복사를 찾는다. 최적화로 IR이 어떻게 더 바뀌는지는 [패스 입문](2026-12-15_Dumlet_최적화_패스_입문_completed.md)으로 이어진다.
