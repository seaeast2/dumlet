# 04. DVM 명령 선택과 스택 기반 코드 생성

[전체 계획](../2026-12-12_Dumlet_C++_백엔드_개발계획_completed.md) · [이전 단계](2026-12-12_03_QBE_비교_출력기와_컴파일_경로_선택_completed.md) · [다음 단계](2026-12-12_05_DVM_호출_규약과_런타임_호환성_completed.md)

이 단계의 목표는 타입 정보가 있는 IR을 입력으로 받아 QBE를 실행하지 않고도 기존 `dvm.exe`에서 동작하는 `.vm`을 출력하는 것이다.
먼저 모든 중간값을 스택에 두는 `--regalloc=stack` 경로를 만들고, 이후 레지스터 할당과 최적화의 실행 결과를 비교할 기준으로 유지한다.

## 1. 구현 순서와 자료 구조

1. `dumlet/backend/ir`의 검증을 통과한 `Module`을 입력으로 받는다. `Function`마다 `BasicBlock` 순서와 `Instruction`의 소스 위치를 보존한다. AST 해석과 단락 평가 순서 결정은 `dumlet/backend/lowering`에서 마친다.
2. `dumlet/backend/dvm`에 `MachineFunction`과 `MachineInstr`를 둔다. 첫 순회에서 `SymbolId`별 함수·데이터 이름과 `BlockId`별 레이블을 예약하고, 다음 순회에서 `ValueId`를 가상 레지스터에 연결한다. 즉시값은 피연산자로 직접 표현할 수 있다.
3. 명령에는 연산 코드, 읽고 쓰는 가상 레지스터, 고정 물리 레지스터, 즉시값, 슬롯, 심벌과 분기 대상을 구분해 담는다. `cmpi`의 플래그와 `modi`의 나머지처럼 다음 명령이 읽는 암묵적 결과도 기록한다. 출력 문자열은 마지막에 만든다.
4. `SlotId`로 식별하는 지역 변수와 가상 레지스터를 저장할 임시 슬롯을 구분한다. 주소를 얻은 지역 변수의 위치는 함수 실행 중 고정한다. 슬롯 배치, 명령 치환, 텍스트 출력을 각각 독립적으로 검사할 수 있게 한다.
5. 06단계에서는 같은 기계 명령에 선형 스캔 할당기를 적용한다. 07단계에서 SSA를 켜면 `dumlet/backend/passes`에서 분기 경로별 `ParallelCopy`로 φ를 제거한 뒤 할당기로 보낸다. 현재 단계는 φ가 남은 입력을 위치와 함께 거부한다.

## 2. 프레임 배치와 명령 선택

- `ValueType`의 `I32`, `F32`, `Ptr`는 각각 4바이트다. `Void`에는 슬롯을 배정하지 않는다. bool은 0 또는 1인 `I32`로 유지한다. `Ptr`로 데이터에 접근할 때는 호스트의 포인터 크기와 무관하게 DVM 메모리의 32비트 바이트 오프셋을 쓴다.
- 지역 변수부터 차례로 `-4(%ebp)`, `-8(%ebp)`에 배치하고 임시값마다 별도 슬롯을 더한다. 초기 구현에서는 슬롯 재사용을 생략한다. 저장할 레지스터가 없는 일반 함수의 프레임은 [기존 계산식](https://github.com/seaeast2/dumlet/blob/d704aa6cea6f42f5ed52cfc51512b6b7b6087deb/qbe/dvm32/emit_dvm32.c#L624-L654)에 맞춰 전체 바이트 수를 16의 배수로 올림한다. 오프셋과 크기의 정수 범위도 검사한다.
- `push %ebp`, `movi %esp, %ebp` 순서로 시작하고 프레임이 있으면 `subi $크기, %esp`를 쓴다. 각 반환 경로에서 결과를 옮긴 뒤 `leave`, `ret`를 실행한다. [DVM의 leave](../../dvm/dvm.c#L741-L750)가 스택 포인터와 이전 프레임 포인터를 복원한다.
- 연산 직전에 피연산자를 `%eax`, `%ecx` 또는 `%xmm0`, `%xmm1`에 읽고 결과는 즉시 슬롯에 기록한다. 호출이나 블록 경계를 넘는 값이 임시 레지스터에만 남지 않게 한다. 인자 수신과 송신 중에는 해당 레지스터를 임시 작업에 사용하지 않는다.

| IR 동작 | DVM으로 옮기는 규칙 |
| --- | --- |
| `LoadSlot`, `StoreSlot` | 슬롯과 임시 레지스터 사이에서 정수·주소는 `movi`, 실수는 `movf`로 복사한다. `StoreSlot`은 기존 변수 슬롯에 기록한다. |
| `AddressOfSlot`, `PtrAdd` | `lea -4(%ebp), %eax`로 슬롯 주소를 얻고 `addi`로 바이트 변위를 더한다. 배열 원소 크기를 곱하는 위치를 IR 생성 쪽으로 고정해 중복 계산을 막는다. |
| `Load`, `Store` | 주소를 `%ecx`로 가져온 뒤 `movi 0(%ecx), %eax` 또는 `movi %eax, 0(%ecx)`로 한 번 역참조한다. 실수는 같은 주소 형식에 `movf`를 쓴다. |
| 산술·형 변환 | 왼쪽 값을 목적지로 복사한 뒤 `subi 우변, 목적지`처럼 원본, 목적지 순서로 쓴다. 정수는 `addi/subi/muli/divi`, 실수는 `addf/subf/mulf/divf`, 수치 변환은 `i2f/f2i`를 사용한다. |
| 나머지·비트 연산 | `modi 우변, 좌변` 직후 `rem 목적지`로 나머지를 읽는다. `and/or/xor/not`, `shl/shr`를 사용한다. 가변 시프트 횟수에는 `%ecx`처럼 전체 레지스터 이름을 쓴다. |
| 비교·`Branch` | `a < b`는 `cmpi b, a`, `jl 참레이블`, `jmp 거짓레이블`로 옮긴다. 실수 비교는 `cmpf`를 쓴다. 이미 계산한 bool에 분기한다면 `cmpi $0, %eax` 뒤 `jnz`를 쓴다. |
| 비교 결과 저장·`Jump` | 비교 결과가 값으로 쓰이면 두 경로에서 같은 결과 슬롯에 1 또는 0을 써 합류한다. 무조건 분기는 `jmp`로 명시하고 블록 배치에 따른 생략은 뒤로 미룬다. |

[명령·레지스터 목록](../../dvm/dvm_parser.c#L25-L115)과 [실행기](../../dvm/dvm.c#L326-L562)를 기준으로 지원 형식을 검사한다. DVM에는 `%cl`, `negi`, `setz`, `xorps`가 없다. 정수 부호는 `neg`, 실수 부호는 `-1.0f`를 곱하는 경로로 검증한다.
나눗셈의 피연산자 순서, 음수의 오른쪽 시프트, 실수 비교는 호스트나 x86의 동작을 추정하지 말고 [기존 명령 선택](https://github.com/seaeast2/dumlet/blob/d704aa6cea6f42f5ed52cfc51512b6b7b6087deb/qbe/dvm32/isel_dvm32.c)과 실제 VM 출력을 대조한다.

## 3. 함수와 데이터 출력

- 함수마다 `.text`, `.globl 이름`, `이름:`, 본문, `.type`, `.size`를 순서대로 출력한다. [진입점 탐색](../../dvm/dvm_parser.c#L895-L916)은 `main.` 접두어를 사용하므로 기존 맹글링을 유지한다. 전역 초기화 함수 호출은 IR에 있는 순서와 횟수를 따른다.
- 코드와 데이터가 같은 이름 표를 쓴다. 블록 이름에는 함수 번호와 블록 번호를 모두 넣고 생성한 이름이 사용자 심벌과 겹치지 않게 한다. [렉서](../../dvm/dvm_lexer.c#L152-L217)의 허용 문자와 길이를 검사한다. 출력 전에 중복 정의와 해소되지 않은 참조를 진단한다.
- `DataObject`는 심벌 순서를 고정해 `.data`에 기록하고 마지막에 `.section .end`를 붙인다. 정수는 `.int`, 실수는 32비트 비트 패턴을 `std::memcpy`로 옮긴 `.int`로 출력한다. 문자열은 큰따옴표와 이스케이프를 처리한 `.ascii` 뒤에 `.byte 0`을 둔다.
- [데이터 파서](../../dvm/dvm_parser.c#L226-L383)는 `.byte`도 4바이트를 소비하며 레이블 앞의 `.balign`은 건너뛴다. 문자열은 따옴표 제거 전 길이를 기준으로 4바이트 단위로 올린다. 연속된 데이터의 주소와 실제 읽은 값을 함께 확인한다. `.int 심벌+0`은 먼저 정의된 심벌만 참조하게 한다.
- [현재 파서의 가산 변위 처리](../../dvm/dvm_parser.c#L290-L335)는 `+숫자`를 건너뛴다. `DataObject`의 변위가 0이 아니면 주소를 안전하게 확정할 수 있을 때만 미리 계산하고 나머지는 진단한다. 같은 레이블에서 음수 부호가 다음 값까지 남을 수 있으므로 `.int -1` 다음에 `.int 2`를 둔 입력도 실제 메모리에서 검증한다. 표현할 수 없는 초기값은 조용히 잘못 출력하지 않는다.
- 최소 `Call`에서는 [기존 인자 배치](https://github.com/seaeast2/dumlet/blob/d704aa6cea6f42f5ed52cfc51512b6b7b6087deb/qbe/dvm32/abi_dvm32.c#L274-L357)에 따라 정수·주소를 `%edi, %esi, %edx, %ecx, %r8, %r9`, 실수를 `%xmm0`부터 `%xmm7`까지 별도로 센다. 수신 값은 함수 진입 직후 슬롯으로 복사한다. `Return`의 정수·주소는 `%eax`, 실수는 `%xmm0`에 둔다.
- 직접 호출은 `call 심벌`로 출력한다. [외부 함수 판별](../../dvm/dvm_parser.c#L495-L536)과 [printf 구현](../../dvm/dvm_ffi.c#L270-L300)에 맞춰 형식 문자열 주소와 첫 정수 인자로 출력을 확인한다. 초과 인자의 스택 전달, `CallIndirect`, 전체 FFI와 디버그 정보는 05단계에서 완성한다. 미구현 호출을 만나면 해당 위치에 진단을 남기고 출력 생성을 중단한다.

## 4. 첫 실행 예제

`void printf(string s, int n); int main(){ printf("%d", 2+3*4); return 0; }`의 곱과 합을 각각 첫째와 둘째 임시 슬롯에 보관한다.
아래는 기존 DVM에서 단독 실행할 수 있는 예시다. x64와 Win32의 Debug·Release 실행 파일에서 모두 표준 출력 `14`와 종료 코드 0을 확인했다. 이 프로그램에는 초기화할 전역 변수가 없어 초기화 함수는 바로 반환한다.

```asm
.text
.globl main.i
main.i:
    push %ebp
    movi %esp, %ebp
    subi $16, %esp
    call __global_var_init.v
    movi $3, %eax
    muli $4, %eax
    movi %eax, -4(%ebp)
    movi $2, %eax
    addi -4(%ebp), %eax
    movi %eax, -8(%ebp)
    lea glo0, %edi
    movi -8(%ebp), %esi
    call printf.vsi
    movi $0, %eax
    leave
    ret
.type main.i, @function
.size main.i, .-main.i
.text
.globl __global_var_init.v
__global_var_init.v:
    push %ebp
    movi %esp, %ebp
    leave
    ret
.type __global_var_init.v, @function
.size __global_var_init.v, .-__global_var_init.v
.data
.balign 8
glo0:
    .ascii "%d"
    .byte 0
.section .end
```

## 5. 검증과 완료 조건

1. `test/backend`에 명령 선택과 프레임 배치 테스트를 추가한다. 피연산자 방향, 음수 변위, 슬롯 중복, 미정의 레이블, 호출 전후에 살아 있는 값, 분기 합류 후 bool 값을 확인한다. 출력 직전에는 가상 레지스터와 미해결 슬롯이 남아 있으면 실패시킨다.
2. 저장소 루트 아래에 빈 `test\tmp\codegen` 폴더를 만들고 위 원문을 그 안에 `input.dum`로 저장한다. 구현 뒤 저장소 루트에서 드라이버와 컴파일러 직접 실행을 확인한다. 자동 검사에서는 새 임시 디렉터리를 사용하며 시간 제한을 둔다.

```powershell
.\x64Debug\dl.exe --backend=dvm --opt=0 --regalloc=stack test\tmp\codegen\input.dum -o test\tmp\codegen\base
.\x64Debug\dvm.exe test\tmp\codegen\base.vm
.\x64Debug\dumlet.exe --backend=dvm --opt=0 --regalloc=stack test\tmp\codegen\input.dum -o test\tmp\codegen\out.vm
.\x64Debug\dvm.exe test\tmp\codegen\out.vm
```

3. 두 실행 모두 종료 코드 0과 표준 출력 `14`를 요구한다. DVM 경로는 `qbe.exe`가 없는 도구 디렉터리에서도 통과해야 한다. 별도 비교 환경에서는 `legacy`와 `qbe-ir`의 `.ssa`를 기존 QBE로 변환해 같은 VM에 입력한다.
4. [기존 연산자 회귀](../../test/frontend/execution_test.py)에 백엔드 선택을 전달할 수 있게 하고 [정수](../../test/int_01.dum), [실수](../../test/float_04.dum), [전역 변수](../../test/global_var_01.dum), [직접 호출](../../test/function_01.dum), [반복문](../../test/for_while_04.dum), [switch](../../test/switch_02.dum)에서 기대 출력과 일치하는지 검사한다.
5. 실패 사례에서는 0이 아닌 종료 코드와 원본 위치를 검사하고, 이전 실행 산출물이나 빈 파일을 성공으로 세지 않는다. x64·Win32의 Debug·Release 결과를 기록하고 차이가 남으면 해당 IR, 기계 명령, VM 텍스트를 함께 보관한다.
