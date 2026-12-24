# 03. QBE 비교 출력기와 컴파일 경로 선택

[전체 계획](../2026-12-12_Dumlet_C++_백엔드_개발계획_completed.md) · [이전 단계](2026-12-12_02_AST에서_타입이_있는_IR_생성_completed.md) · [다음 단계](2026-12-12_04_DVM_명령_선택과_스택_기반_코드_생성_completed.md)

**목표**  AST에서 새 IR로 옮기는 과정에서 발생한 차이를 DVM 명령 생성의 차이와 분리한다. [02](2026-12-12_02_AST에서_타입이_있는_IR_생성_completed.md)에서 기능 하나를 옮길 때마다 이 출력기로 같은 QBE를 사용해 실행한다. QBE 비교 코드는 [10](2026-12-12_10_기본_경로_전환과_QBE_제거_completed.md)에서 제거한다.

## 03.1 컴파일 요청과 출력 규칙

[dumlet/main.cpp](../../dumlet/main.cpp)에서 공통 옵션과 의미 분석까지는 한 경로를 유지한다. 그 뒤에 `CompileOptions`로 백엔드를 선택한다. `--parse-only`, `--dump-ast`, `--dump-tokens`는 기존 시점에 끝내고 백엔드 생성자도 실행하지 않는다. `-v`의 진단·덤프와 실제 산출물 스트림을 분리한다.

| 전환 중 모드 | `dumlet.exe`의 `-o` | [dl.exe](../../ddriver/ddriver_cpp/ddriver_cpp.cpp)의 `-o base` |
| --- | --- | --- |
| `legacy` | 기존 QBEIRGen으로 `out.ssa` | `base.ssa` 생성 후 기존 `qbe.exe`로 `base.vm` 생성 |
| `qbe-ir` | 새 IR을 `out.ssa`로 직렬화 | 위와 동일한 QBE 실행 파일과 옵션을 사용 |
| `dvm` | 자체 백엔드로 `out.vm` | `dumlet.exe`가 `base.vm`을 직접 생성한다. QBE 실행과 SSA 존재 검사를 생략한다. |

- 경로 선택값은 `--backend=legacy`, `--backend=qbe-ir`, `--backend=dvm`으로 한다. 이행 중 기본값은 `legacy`다. 아직 구현되지 않은 모드는 명시적으로 거부한다.
- `--opt=0`은 일반 IR에서 바로 명령을 선택한다. `--opt=1`은 SSA와 기본 최적화, `--opt=2`는 확장 최적화를 포함한다. `--regalloc=stack`과 `--regalloc=linear`는 이와 독립적으로 지정한다. 이 두 종류의 옵션은 DVM 경로 전용이다. 이행 중 생략 시 `0`과 `stack`을 사용한다.
- `-d`는 QBE 경로에서 기존 `-g` 전달을 유지한다. DVM 경로의 첫 디버그 모드는 `0 + stack`으로 고정한다. 충돌하는 명시적 요청은 진단한다. 최적화된 디버그 모드는 별도 검증을 마칠 때까지 지원하지 않는다.
- `-I` 순서와 입력 목록, `-r`, `-v`, `-c → -init_once` 변환을 보존한다. 드라이버와 컴파일러가 같은 옵션 해석표를 테스트한다. 중복·미등록 옵션과 잘못된 조합은 조용히 무시하지 않는다.
- `-d`를 쓴 경우 두 경로 모두 같은 출력 기본명에 `.obj.json`을 붙인다. 실패하면 이전 결과를 다시 실행하지 않는다. 임시 출력의 쓰기·닫기·검증이 모두 성공한 뒤에만 결과를 교체하고 새로 만든 미완성 파일은 정리한다.

`--dump-ir=<폴더>`는 `qbe-ir`와 `dvm`에서 함수와 단계별 덤프를 기록한다. `--verify-ir`는 각 변경 후 검증을 강제한다. 지원 단계는 `lowered, ssa, optimized, machine, allocated`로 구분한다. 통과하지 않은 단계의 결과를 가짜로 만들지 않는다. 명령행과 IR 출력 이름은 모두 개발 제안이다.

## 03.2 임시 출력기의 경계

`dumlet/backend/qbe/QbeTextWriter`는 검증된 `const Module&`만 읽는다. [기존 문자열 생성기](https://github.com/seaeast2/dumlet/blob/d704aa6cea6f42f5ed52cfc51512b6b7b6087deb/dumlet/QBEIRGen.cpp)를 그대로 호출하거나 기존 `.ssa`를 읽어서 새 IR을 구성하지 않는다. 비교는 별도 컴파일 프로세스로 진행해 기존 생성기가 AST에 남긴 상태를 섞지 않는다.

| IR 항목 | 로컬 QBE 출력 규칙 |
| --- | --- |
| 타입 | I32와 DVM 참조는 `w`, F32는 `s`다. IR에서 `Void` 호출은 결과가 없다. 기존 생성기가 일부 호출에 사용하지 않는 `w` 결과를 붙이므로 로컬 QBE의 허용 형식을 확인하고 필요한 변환은 출력기 안에서만 한다. [로컬 대상](https://github.com/seaeast2/dumlet/blob/d704aa6cea6f42f5ed52cfc51512b6b7b6087deb/qbe/config.h)의 주소 폭을 기준으로 한다. |
| 지역 슬롯 | 함수 진입부에서 `alloc4`와 필요한 크기를 출력한다. 타입에 따라 `loadw/storew` 또는 `loads/stores`를 사용한다. |
| 상수·연산 | 심볼과 임시 값을 각각 `$`, `%`로 구분하고 부호, 명시적 변환, 정수와 실수 비교 조건을 보존한다. 실수는 같은 비트열로 다시 읽히는지 검사한다. |
| 블록과 분기 | 서로 다른 레이블을 `@` 이름으로 만들고 `jmp`, `jnz`, `ret`로 끝낸다. 조건 평가와 단락 처리는 이미 IR에 들어 있다. |
| 호출 | 직접 호출과 함수 포인터 호출, 숨은 수신자, 매개변수별 타입과 맹글링된 이름을 그대로 출력한다. 형식을 맞출 수 없는 호출은 소스 위치와 함께 거부한다. |
| 데이터 | 정적 초기값, 문자열, 가상 함수표와 함수 참조의 순서를 보존한다. 이름 충돌과 참조 누락을 먼저 검사한다. |
| 디버그 | `dbgfile`과 `dbgloc`의 순서와 열을 유지한다. `.obj.json`은 같은 파일·함수·지역 변수 정보를 사용하는 별도 출력기로 생성한다. |

[로컬 QBE](https://github.com/seaeast2/dumlet/blob/d704aa6cea6f42f5ed52cfc51512b6b7b6087deb/qbe/main.c#L54-L114)는 입력을 읽은 뒤 자체적으로 SSA를 구성한다. 비교 출력기는 [QBE IL의 Phi 설명](https://c9x.me/compile/doc/il.html)에 따라 지역 변수 대입을 메모리 명령으로 보낸다. [07](2026-12-12_07A_지역_변수의_SSA_변환과_검증_completed.md)의 자체 SSA 기능이 없어도 이 단계를 검증할 수 있다.

## 03.3 두 경로를 대조하는 방법

구현 후 저장소 루트에서 실행할 예다. 출력 폴더는 먼저 만든다.

```powershell
New-Item -ItemType Directory -Force test\tmp\compare
.\x64Debug\dl.exe --backend=legacy -d test\arr_01.dum -o test\tmp\compare\old
.\x64Debug\dl.exe --backend=qbe-ir --verify-ir -d test\arr_01.dum -o test\tmp\compare\new
.\x64Debug\dvm.exe test\tmp\compare\old.vm
.\x64Debug\dvm.exe test\tmp\compare\new.vm
```

1. 양쪽 모두 `100`을 출력해야 한다. IR의 임시 번호는 다를 수 있다. `a[2] = 1`의 배열 기준 주소, 원소 크기 4, 변위 8과 저장값을 비교한다.
2. 두 경로에서 의미 분석 결과가 같고 IR 의미가 다르면 [02](2026-12-12_02_AST에서_타입이_있는_IR_생성_completed.md)에서 평가 순서와 타입을 검사한다. IR이 맞고 QBE 파싱에 실패하면 직렬화 형식과 로컬 확장을 검사한다.
3. `qbe.exe`가 없는 환경, 잘못된 반환 타입, 쓰기 불가 경로, 이전 파일이 남은 경우를 넣는다. 실패 단계와 종료 코드가 유지되고 다음 단계가 호출되지 않아야 한다.
4. 04부터 DVM 출력을 같은 표에 추가한다. `qbe-ir`까지만 통과할 경우 최초 차이를 명령 선택, 호출 규약, 위치 할당 중 한 곳으로 좁힌다.

## 완료 조건

- [x] 00에서 수집한 정상 파일은 `legacy`와 `qbe-ir`에서 모두 같은 관찰 결과를 낸다. 기존 실패는 최초 단계와 진단이 설명된다.
- [x] 두 경로의 디버그 중단점과 변수 값, ARC와 간접 호출의 실행 순서가 일치한다.
- [x] 새 IR을 만드는 코드에는 QBE 텍스트 조립이 없다. 임시 출력기를 빌드에서 제외해도 IR 단위 테스트가 실행된다.
