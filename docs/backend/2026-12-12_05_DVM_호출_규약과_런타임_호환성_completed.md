# 05. DVM 호출 규약과 런타임 호환성

[전체 계획](../2026-12-12_Dumlet_C++_백엔드_개발계획_completed.md) · [이전 단계](2026-12-12_04_DVM_명령_선택과_스택_기반_코드_생성_completed.md) · [다음 단계](2026-12-12_06_생존_분석과_선형_스캔_레지스터_할당_completed.md)

목표는 04단계에서 만든 DVM 명령으로 함수 경계를 넘어도 인자, 반환값, 객체 수명과 디버거 상태가 유지되도록 하는 것이다. 이 단계의 기준 실행은 `--backend=dvm --opt=0 --regalloc=stack`이다. 기존 DVM과 ddb를 그대로 사용하고, 필요한 런타임 수정은 재현 사례와 함께 별도 변경으로 다룬다.

## 1. 먼저 고정할 호출 규약

아래 표는 [기존 인자 분류와 호출 변환](https://github.com/seaeast2/dumlet/blob/d704aa6cea6f42f5ed52cfc51512b6b7b6087deb/qbe/dvm32/abi_dvm32.c#L195-L357), [대상 레지스터 정의](https://github.com/seaeast2/dumlet/blob/d704aa6cea6f42f5ed52cfc51512b6b7b6087deb/qbe/dvm32/all_dvm32.h), [DVM 레지스터 이름](../../dvm/dvm_parser.c#L81-L116)을 대조한 결과다. 일반 스칼라 함수에 적용하며, 표의 레지스터 이름은 DVM 텍스트 표기다.

| 용도 | 현재 규칙 | 새 백엔드에서 확인할 사항 |
| --- | --- | --- |
| 정수·참조 인자 | `%edi %esi %edx %ecx %r8 %r9` 순서 | 메서드의 숨은 `this`도 한 자리를 차지한다. |
| 실수 인자 | `%xmm0`부터 `%xmm7`까지 | 정수와 실수 인덱스를 각각 증가시킨다. |
| 반환 | 정수·참조는 `%eax`, 실수는 `%xmm0` | 다음 호출 전에 반환값을 옮긴다. `void` 호출에는 읽을 결과가 없다. |
| 호출자가 보존할 값 | 위 정수 인자 레지스터와 `%eax %r10 %r11`, `%xmm0`부터 `%xmm14`까지 | 호출 뒤에도 필요한 값을 스택 슬롯에 보관한다. |
| 피호출자가 보존할 값 | `%ebx %r12 %r13 %r14 %r15` | 사용한 레지스터만 저장하고 모든 반환 경로에서 역순으로 복원한다. |
| 예약 | `%ebp %esp`는 프레임과 스택, `%xmm15`는 기존 실수 교환용 임시 레지스터 | 일반 할당 후보에서 제외한다. DVM의 `%eip`도 후보에서 제외한다. |

새 코드에서는 `dumlet/backend/dvm/`에 인자와 반환값의 위치를 계산하는 `DvmAbi`를 둔다. 함수 진입과 호출 명령이 같은 계산 결과를 사용하게 한다. QBE와 DVM의 레지스터 열거 순서가 다르므로 이름별로 대응시키고 정수 열거값을 복사하지 않는다.

### 혼합 호출 예제

다음은 새로 추가할 실행 사례다. 첫 호출의 정수 인덱스와 두 번째 호출의 정수 인덱스가 독립적으로 시작하는지 확인한다.

```cpp
void printf(string fmt, int n, float x);
float mix(int a, float x, int b, float y) {
    return (float)a + x + (float)b + y;
}
int main() {
    printf("%d %f", 7, mix(1, 0.5f, 2, 0.25f));
    return 0;
}
```

1. `mix` 진입 시 `%edi=1`, `%xmm0=0.5`, `%esi=2`, `%xmm1=0.25`여야 한다.
2. `mix`가 `%xmm0`에 `3.75`를 반환한다. 먼저 계산한 바깥쪽 인자가 있다면 내부 호출 중에 덮어쓰지 않도록 보존한다.
3. `printf` 호출 직전 `%edi`에는 포맷 문자열의 VM 주소, `%esi`에는 `7`, `%xmm0`에는 `3.75`를 배치한다. 기존 QBE 경로로 x64와 Win32의 Debug·Release 네 구성에서 줄바꿈 없는 `7 3.750000`과 종료 코드 0을 확인했다. 새 경로에서도 같은 출력과 종료 상태를 요구한다.

## 2. 프레임과 초과 인자

[기존 프레임 출력](https://github.com/seaeast2/dumlet/blob/d704aa6cea6f42f5ed52cfc51512b6b7b6087deb/qbe/dvm32/emit_dvm32.c#L623-L700)은 `push %ebp`, `movi %esp, %ebp`, 지역 공간 예약, 보존 레지스터 저장 순서다. 반환 시 보존 레지스터를 복원하고 `leave`, `ret`을 실행한다. [DVM의 직접·간접 호출](../../dvm/dvm.c#L562-L619)은 복귀할 명령 인덱스를 직접 저장한다. 외부 호출은 변환 함수를 실행하고 돌아온다.

두 가지 단위 차이를 먼저 검증한다.

- [DVM 메모리 접근과 스택 매크로](../../dvm/dvm.c#L101-L118)에서 일반 주소는 바이트 변위로 계산한다. 반면 `VM_STACK_PUSH/POP`은 `%esp`를 1씩 바꾸고 `int32_t*` 인덱스로 사용한다. [초기 스택 설정](../../dvm/dvm.c#L31-L40)과 [leave](../../dvm/dvm.c#L742-L750)도 함께 조사한다. `push` 한 번을 기계적으로 `subi $4, %esp`로 바꾸지 않는다.
- [호출 측](https://github.com/seaeast2/dumlet/blob/d704aa6cea6f42f5ed52cfc51512b6b7b6087deb/qbe/dvm32/abi_dvm32.c#L378-L485)은 초과 스칼라에 8바이트씩 계산하고 전체 영역을 16바이트 단위로 맞춘다. [피호출 측](https://github.com/seaeast2/dumlet/blob/d704aa6cea6f42f5ed52cfc51512b6b7b6087deb/qbe/dvm32/abi_dvm32.c#L552-L583)은 `SLOT(-4)`부터 두 슬롯씩 이동하고 [슬롯 변위 계산](https://github.com/seaeast2/dumlet/blob/d704aa6cea6f42f5ed52cfc51512b6b7b6087deb/qbe/dvm32/emit_dvm32.c#L173-L185)은 첫 변위를 `+16`으로 출력한다. 이 계산만으로 실제 DVM의 저장 주소와 읽기 주소가 일치한다고 결론 내릴 수 없다.

구현 순서는 다음과 같다.

1. 테스트용 DVM 실행에서 호출 전후의 `%esp`, `%ebp`, 복귀 인덱스와 각 인자의 실제 읽기·쓰기 주소를 기록한다. 정수 5·6·7개, 실수 7·8·9개, 두 한도를 동시에 넘는 호출, 재귀 호출을 포함한다. 서로 다른 인자값과 양쪽 경계의 표시값으로 덮어쓰기를 검출한다.
2. `MachineFunction`마다 `FrameLayout`을 작성한다. 인자 보관, 지역 변수, 임시값, 보존 레지스터, 호출 인자 영역을 구분하고 슬롯 번호와 바이트 변위를 별도 필드로 둔다. 모든 반환 경로에서 진입 전 상태로 돌아가는지 검사한다.
3. 호출자와 피호출자가 같은 주소를 쓰는 형태만 허용한다. 지원하지 못하는 호출은 해당 소스 위치에 인자 종류와 개수를 진단하고 코드 생성을 중단한다. 언어가 사용하지 않는 QBE의 가변 인자·구조체 값 전달 규칙은 이 단계에서 추가하지 않는다.

## 3. 객체, 간접 호출과 ARC

주소의 기준은 [컴파일러의 POINTER_SIZE](../../dumlet/Common.h#L25)와 [DVM의 ADDR_SIZE](../../dvm/include/dvm.h#L36)다. 둘 다 4바이트다. [할당기](../../dvm/dvm_memory.c#L53-L87)가 반환하는 값은 `mem_space` 시작점에서 객체 데이터까지의 바이트 오프셋이다. Win32와 x64에서 동일한 폭으로 저장한다.

| 데이터 시작 주소를 `p`로 둔 위치 | 보존할 내용 |
| --- | --- |
| `p - 4` | 상위 16비트 참조 횟수, 하위 16비트 가상 함수 테이블 개수 |
| `p - 8` | 타입 정보용 예약 공간. 할당기가 유효한 타입 값을 채운다고 가정하지 않는다. |
| `p - 12` | 클래스의 기본 가상 함수 테이블 주소 |
| `p - 16 - 4*i` | 0부터 세는 인터페이스 `i`의 테이블 주소 |
| `p + 필드 변위` | 의미 분석에서 확정한 상속 필드와 자체 필드의 위치 |

- `dumlet/backend/lowering/`에서 [클래스와 배열 할당](https://github.com/seaeast2/dumlet/blob/d704aa6cea6f42f5ed52cfc51512b6b7b6087deb/dumlet/QBEIRGen.cpp#L1209-L1289)을 구분한다. 클래스는 기본 테이블과 인터페이스별 테이블을 예약하고, 배열은 테이블 개수 0을 넘긴다. [테이블 초기화 순서](https://github.com/seaeast2/dumlet/blob/d704aa6cea6f42f5ed52cfc51512b6b7b6087deb/dumlet/QBEIRGen.cpp#L2480-L2509)와 생성자 호출 순서를 보존한다.
- [가상 호출](https://github.com/seaeast2/dumlet/blob/d704aa6cea6f42f5ed52cfc51512b6b7b6087deb/dumlet/QBEIRGen.cpp#L785-L801)은 수신 객체에서 테이블 주소를 읽고 `4 * 메서드 인덱스`를 더한다. `call (%eax)`는 해당 주소의 메모리에서 명령 인덱스를 읽으므로 호출 직전에 한 번 더 역참조하면 안 된다. 직접 호출 심벌, 테이블 슬롯 주소, 외부 함수 심벌을 서로 다른 피연산자로 표현한다.
- [인터페이스 변환](https://github.com/seaeast2/dumlet/blob/d704aa6cea6f42f5ed52cfc51512b6b7b6087deb/dumlet/QBEIRGen.cpp#L613-L619)은 `p - 4*(i+1)`을 넘긴다. [메서드와 소멸자 중계 함수](https://github.com/seaeast2/dumlet/blob/d704aa6cea6f42f5ed52cfc51512b6b7b6087deb/dumlet/QBEIRGen.cpp#L2376-L2448)는 반대 방향으로 `this`를 보정한다. 두 번째 인터페이스에서 `p - 8`로 호출한 뒤 본문과 해제 함수가 원래 `p`를 받는지 확인한다.
- [클로저 변환](../../dumlet/ClosureResolver.cpp)이 만든 객체와 캡처 필드를 그대로 사용한다. [지역 변수와 ARC 처리](../../dumlet/LocalResolver.cpp)가 넣은 참조 횟수 변경, 소멸자 호출, 해제 순서를 IR에 보존한다. `MachineInstr`의 단순 값 복사나 레지스터 교체는 참조 횟수를 바꾸지 않는다.

## 4. FFI와 디버거

[외부 심벌 해석](../../dvm/dvm_parser.c#L668-L683)과 [내장 함수 등록](../../dvm/dvm_ffi.c#L225-L270)에 맞춰 원래 외부 이름을 유지한다. `vmalloc`은 `%edi`와 `%esi`에서 크기와 테이블 개수를 읽고 `%eax`에 주소를 반환한다. 외부 함수는 각 변환기가 읽는 레지스터와 반환 위치를 따로 검사한다.

[출력 함수](../../dvm/dvm_ffi.c#L273-L308)는 포맷 이외의 정수·문자열 계열 5개와 실수 5개만 배열에 담는다. FFI 주석의 `XMM0~XMM14`나 일반 함수의 실수 인자 8개를 그대로 적용하면 안 된다. 상한을 초과하는 상수 포맷은 실행 전에 거부하고 동적 포맷의 범위 검사는 런타임 검증 항목으로 남긴다. [엔진용 변환기](../../dvm_ffi/dvm_external_ffi.c#L104-L133)에는 호출이 주석 처리된 예가 있으므로 실제 호스트 연동 여부는 테스트용 변환기와 구분해 보고한다.

디버그 빌드는 다음 세 지점을 함께 연결한다.

1. IR의 `Instruction`에서 `MachineInstr`까지 원본 파일과 행·열을 전달한다. [DVM 파서](../../dvm/dvm_parser.c#L748-L795)가 읽을 `.file`과 `.loc`를 출력하고 프레임 설정이나 임시값 저장에 가짜 중단점을 만들지 않는다.
2. [기존 JSON 작성기](https://github.com/seaeast2/dumlet/blob/d704aa6cea6f42f5ed52cfc51512b6b7b6087deb/dumlet/DebugObjWriter.cpp#L375-L387)는 매개변수와 지역 변수의 등록 순서로 변위를 계산한다. [ddb의 변수 조회](../../ddb/DebugCommander.cpp#L188-L211)는 `%ebp - offset`에서 정수로 읽는다. 새 경로는 최종 슬롯의 실제 변위를 기록하고, 변수의 값이 중단 가능 지점에서 해당 슬롯에 있도록 한다. 실수의 표시 형식은 원시 비트와 구분해 확인한다.
3. [디버그 실행 루프](../../dvm/dvm.c#L1498-L1545)에서 직접 호출과 간접 호출의 진입·복귀 깊이를 비교한다. [기존 드라이버 테스트](../../test/frontend/driver_test.py#L30-L50)를 확장해 `dvm` 단독 실행과 `ddb` 재개 후의 출력도 대조한다.

## 5. 완료 조건

`test/backend/` 아래에 호출 규약별 입력과 비교 실행기를 추가한다. 같은 입력과 플래그로 `--backend=legacy`, `--backend=qbe-ir`, `--backend=dvm`을 별도 디렉터리에서 실행한다. 다음 표의 기대값과 실제 결과를 플랫폼별로 기록한다.

| 검사 | 통과 기준 |
| --- | --- |
| 호출·복귀 | 혼합 예제와 [실수 반환](../../test/float_03.dum)의 출력이 일치한다. 한도 안의 인자 누락, 보존 레지스터 변경, 복귀 후 스택 차이가 모두 0건이다. 초과 인자는 정확한 전달 또는 명시적 미지원 진단 중 하나로 판정한다. |
| 객체·배열 | [다중 인터페이스](../../test/interface_03.dum)는 `hi99hi1hello99hello1world99`, [인터페이스 삭제](../../test/delete_04.dum)는 `worldgooddie`, [중첩 배열](../../test/arr_06.dum)은 `19`를 출력한다. [할당 주소](../../test/new_01.dum)는 같은 플랫폼의 기존 결과와 비교한다. |
| 클로저·수명 | [중첩 클로저](../../test/closure_11.dum)는 `world99hello99world100hello100`을 출력한다. [ARC](../../test/refcnt_03.dum)는 컴파일과 VM 모두 `-r`로 실행해 `hello`가 한 번만 출력되고 해제 중복이 없음을 확인한다. |
| 디버거 | [배열 예제](../../test/arr_01.dum#L10) 10행에서 중단 후 재개하면 `100`을 출력한다. [다중 파일 디버그](../../test/debug_01.dum)에서 `mul` 진입 시 인자 2와 50, 복귀 후 대입을 마친 `a`의 값 100을 확인한다. |

기존에 통과한 프로그램의 새 실패가 없고, 위 검사를 Win32와 x64에서 통과한 뒤 06단계로 넘어간다. 기존 실패와 새 미지원 진단은 파일명·최초 실패 단계·근거를 남긴다. 이후 실행 검사는 `--regalloc=linear`와 `--opt=1`, `--opt=2`에서도 반복한다. 디버거 검사는 [03의 옵션 규칙](2026-12-12_03_QBE_비교_출력기와_컴파일_경로_선택_completed.md)에 따라 `-d`와 `0 stack`으로 유지한다.
