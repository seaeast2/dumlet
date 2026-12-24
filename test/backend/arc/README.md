# Dumlet ARC 테스트

## Linux에서 실행하기

`make -j2 test-linux`는 실제 드라이버와 VM을 빌드하고 계측기 자체 검사, ARC 조건식과 72개 수명 예제의 9개 모드, 백엔드·문자열·리플렉션·표준 라이브러리의 힙 검사를 실행한다. ARC 수명 검사 보고서만 보관하려면 다음 명령을 실행한다. `--out`에는 새 폴더를 지정한다.

```bash
make -j2 all out/arc-probe
out/arc-probe --self-test
python3 test/backend/arc/conditions.py --bin out --out out/arc-conditions
python3 test/backend/arc/run.py --bin out --probe --all-modes --out out/arc-results
```

`out/arc-results/matrix.json`에서 결과를 확인하고 개별 사례의 `heap.json`에서 할당·해제 횟수, 최대 사용 블록 수, 남은 블록과 잘못된 접근을 확인한다. `out/arc-probe`는 테스트 전용이다. 계측한 VM과 일반 VM에서 같은 바이트코드를 실행해 출력도 비교한다. Windows용 빌드와 DLL 검증은 아래 절차를 따른다.

힙 고갈 경계는 `machine_smoke.py --heap-boundary <probe.exe>`로 검사한다. 고정 풀에서 블록을 얻지 못하면 Debug의 단언 또는 Win32의 디버거 중단이 VM 오류보다 먼저 발생할 수 있다. 계측기는 `--expect-error "VM heap exhausted"`를 지정하고 실제로 풀이 가득 차서 블록을 돌려주지 못했을 때만 이 중단을 건너뛴다. 이후 VM의 오류 문구와 발생 시점의 할당 수를 확인한다. 일반 계측과 배포용 DVM은 원래 오류 처리를 유지한다. 의도한 오류 직전의 힙 상태는 정상 종료 후의 누수 검사와 별도로 기록한다.

검사 대상은 `import refcnt;`와 컴파일·실행 양쪽의 `-r`을 사용하는 프로그램이다. [수정 전 조사](../../../docs/2026-12-12_Dumlet_대입식과_ARC_조사_completed.md)와 [수정 및 검증 기록](../../../docs/2026-12-12_Dumlet_ARC_메모리_관리_오류_수정_계획_completed.md)을 참고한다. 모든 명령은 저장소 루트에서 실행하며 `--out`은 실행마다 새 디렉터리를 지정한다. 새 ARC 바이트코드는 `!arc_v2`로 시작하며 같은 버전의 DVM과 계측기를 사용한다.

## 1. 현재 대입 문법 확인

```powershell
python test/backend/arc/conditions.py --bin x64Debug x64Release Win32Debug Win32Release --out test/tmp/conditions-current
```

[conditions.py](conditions.py)는 ARC를 켜고 끈 상태에서 18개 입력을 각각 검사한다. 대입문을 본문에 쓴 예제와 `for` 선언을 사용한 예제는 실제로 실행한다. 현재 지원하지 않는 대입식은 `--parse-only`와 일반 컴파일에서 오류의 종류, 행과 열, VM 파일 미생성을 확인한다. 테스트 데이터의 `@`는 예상 오류 위치를 표시하며 소스 파일에는 들어가지 않는다.

## 2. 수명과 해제 검사

```powershell
python test/backend/arc/run.py --bin x64Debug --out test/tmp/arc-output
```

| 샘플 | 수 | 확인할 동작 |
| --- | ---: | --- |
| [기본 대입](basics/) | 13 | 자기 대입, 우변의 같은 슬롯 변경, 별칭, 스코프, 일괄·반복 해제 |
| [제어 흐름](flow/) | 18 | 조건, 단락 평가, 중첩 반복문과 switch, `continue`, `break`, 조기 반환 |
| [소유 관계](owners/) | 20 | 다차원 배열과 초기화 목록, 명시적 삭제, 중첩 수거, 필드, 상속, 전역 변수, 순환을 끊은 뒤의 해제 |
| [함수 호출](calls/) | 21 | 인자와 수신 객체, 재귀, 반환값 선택, 공유 캡처, 기본 타입 박싱, 연산자 |

`--groups flow owners` 등으로 그룹을 제한할 수 있다. [run.py](run.py)는 `dumletc` 또는 `dumlet.exe`를 직접 실행하며 `--verify-ir`를 사용한다. 각 파일의 `>>> ... <<<`는 올바른 출력의 기대값이다. 참조 수, 소멸 순서 또는 호출 횟수 중 하나라도 다르면 실패한다. 컴파일 제한 시간은 15초다. 오류나 시간 초과가 있어도 나머지 샘플을 계속 검사한다. 결함을 감추는 예외 목록은 없으며 하나라도 실패하면 종료 코드는 1이다.

[this를 캡처하는 클로저](calls/call_closure_receiver.dum)는 ARC를 켜면 `V12D12E0`, 끄면 `V12E0`을 출력해야 한다. [전체 백엔드 검사](../suite.py)는 두 경로를 모두 확인한다.

## 3. 실제 VM 힙 반납 확인

먼저 `dumlet.sln`을 빌드한다. 해당 플랫폼의 Visual Studio 개발자 명령 프롬프트에서 [build_probe.cmd](build_probe.cmd)를 실행한다.

```bat
rem x64 developer prompt
test\backend\arc\build_probe.cmd x64Debug
test\backend\arc\build_probe.cmd x64Release
rem x86 developer prompt
test\backend\arc\build_probe.cmd Win32Debug
test\backend\arc\build_probe.cmd Win32Release
```

```powershell
python test/backend/arc/run.py --bin x64Debug x64Release Win32Debug Win32Release --modes default 2-linear --probe --out test/tmp/arc-matrix
```

`--probe`를 추가하면 일반 DVM에서 실행한 바이트코드를 [테스트용 DVM](probe.c)에서 한 번 더 실행한다. 원본 DVM의 할당·반납 함수에 계수기를 연결하고, 주소의 재사용과 이미 반납한 주소의 중복 반납을 구분한다. 유효하지 않은 반납을 감지하면 그 요청을 중단한다. VM의 전체 메모리 공간을 프로세스 종료 시 반환하는 일은 개별 블록의 반납으로 세지 않는다. 힙 계수는 VM 블록을 대상으로 하며 호스트 프로그램의 메모리 사용량 전체를 측정하지 않는다.

- `matrix.json`과 각 빌드·모드의 `summary.json`에 사례별 결과를 남긴다.
- 각 사례의 `result.json`, `compile.*`, `execute.*`, `ir/lowered.txt`에서 명령과 실행 결과, 삽입한 참조 연산을 확인한다.
- `heap.json`은 총 할당 `alloc`, 총 반납 `free`, 마지막 미반납 `live`, 동시 사용 최대치 `peak`, 유효하지 않은 요청 `invalid`를 기록한다. 컴파일이 실패하면 이 파일은 생성되지 않는다.

### 단위 검사와 진단

```powershell
test/tmp/arc-probe/x64Debug/probe.exe --self-test
test/tmp/arc-probe/x64Debug/probe.exe --trace -r test/tmp/arc-matrix/x64Debug/default/calls/call_temporary_sibling/out.vm
test/tmp/arc-probe/x64Debug/probe.exe --counts -r test/tmp/arc-matrix/x64Debug/default/calls/call_temporary_sibling/out.vm
```

[`--self-test`](vm_tests.h)는 빈 큐, 재취득과 재등록, 할당 풀 전체를 반복 사용한 순서, 주소 재사용, 임시 보호, 중첩 수거, 명시적 삭제와 참조 배열을 검사한다. 0에서 감소하거나 65,535에서 증가하는 오류도 정상 수명 사례와 분리해 검사한다. 같은 프로세스에서 VM을 32번 생성·종료한다. Debug 구성에서는 CRT 힙 차이도 확인한다. 성공하면 `ARC_VM_OK`를 출력한다.

`--counts`는 표준 오류의 `ARC_HEAP`과 별도로 `DVM_COUNTS` JSON 한 줄을 기록한다. 실행 명령, 직접·간접·외부 호출, 분기, 실제로 실행한 역방향 분기와 참조 수·임시 보호 횟수의 변경을 센다. `backedges`는 호출과 반환을 제외한다. `incref`·`decref`는 참조 배열 정리를 포함하며 `null`에 대한 무동작은 제외한다.

[소유권 검사](../ownership_cases.py)는 의도적으로 메모리 오류를 재현할 때만 `--expect-error "예상 메시지"`를 쓴다. 해당 DVM 오류가 발생하면 `DVM_EXPECTED_ERROR`와 실제 메시지를 기록하고 종료 코드 71을 반환한다. [최적화 비교](../README.md#o2의-최적화-효과-비교)에는 같은 구성으로 새로 빌드한 계측기가 필요하다. 스택 할당 전용 사례에서는 기준 O2의 힙 할당과 변경 O2의 승격 통계·프레임 배치를 확인한 뒤 할당 0회를 검사한다. 일반 ARC 수명 검사에서는 계속 할당 0회를 오류로 처리한다.

`--trace`는 표준 오류에 할당 순번, 주소, 이벤트, 변경 전후 값을 남긴다. 같은 주소를 다시 할당하면 새 순번을 부여한다. `pin`과 `unpin`에 기록된 값은 임시 보호 횟수다. `--probe`로 정상 검사를 실행하면 저장된 결과 파일까지 대조한다. [heap_reuse](basics/heap_reuse.dum)는 할당과 반납이 각 1,024회이고 최대 동시 사용량이 1이어야 한다.

## 4. 대입식 실험 재현

아래 명령은 수정 전 커밋 `13c830d`에서 수행한 실험의 재현용이다. 현재 컴파일러에는 새 값을 먼저 보유하는 순서가 이미 적용됐다. 실험 결과는 정식 검사에 포함하지 않는다. 해당 커밋을 x64 Debug로 빌드한 뒤 x64 Visual Studio 개발자 PowerShell에서 실행한다. [build_candidate.ps1](build_candidate.ps1)은 `test/tmp`에 복사한 파일만 변경하고 기존 오브젝트에 다시 링크한다. RapidJSON 경로가 필요한 환경에서는 `-RapidJsonIncludeDir`로 지정한다.

```powershell
.\test\backend\arc\build_candidate.ps1
.\test\backend\arc\build_candidate.ps1 -RetainFirst
python test/backend/arc/conditions.py --bin x64Debug --candidate test/tmp/arc-poc/candidate.exe --out test/tmp/conditions-parser
python test/backend/arc/conditions.py --bin x64Debug --candidate test/tmp/arc-retain/candidate.exe --out test/tmp/conditions-retain
python test/backend/arc/run.py --bin x64Debug --candidate test/tmp/arc-poc/candidate.exe --probe --out test/tmp/lifetime-parser
python test/backend/arc/run.py --bin x64Debug --candidate test/tmp/arc-retain/candidate.exe --probe --out test/tmp/lifetime-retain
```

첫 번째 변형은 파서의 대입식 허용 가능성을 확인한다. 두 번째 변형은 대입 시 오른쪽 값을 먼저 확보한 뒤 이전 참조를 반납한다. `conditions.py --candidate`는 실행 가능한 17건의 출력과 객체를 조건으로 직접 쓰는 한 건의 타입 오류를 확인한다. 두 실험은 문법 허용 범위를 넓혀 가능성을 확인하는 용도다. 배포용 문법과 전체 수명 규칙은 별도로 결정해야 한다.
