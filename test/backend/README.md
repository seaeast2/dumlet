# 백엔드 검증

새 입력은 [교차 문법·차기 개발 검수](acceptance/README.md)에서도 검사한다. 이 검사군은 보관된 159개 기준선과 분리되어 있다.

저장소 루트에서 실행한다. Python 3.12와 해당 구성의 `dl.exe`, `dumlet.exe`, `dvm.exe`, `ddb.exe`, `dvm_ffi.dll`을 사용한다. 경로를 포함한 옵션은 각 인자를 분리해 전달한다. 결과가 섞이지 않도록 실행할 때마다 새 출력 폴더를 고른다.

## 조상 메서드 명시 호출

[ancestor_calls.py](ancestor_calls.py)는 [호출 예제](ancestor_calls/)를 9개 모드에서 실행하고, 오류 사례는 잘못된 토큰의 행과 열, 진단 내용, 종료 코드와 VM 파일 미생성을 검사한다. `dispatch.dum`은 최적화 전 IR의 조상 직접 호출과 일반 가상 호출, 디버거의 부모 메서드 중단점과 호출 스택까지 확인한다. ARC 예제는 해당 빌드의 계측기로 다시 실행한다. 전체 검사인 `suite.py`에서도 이 검사를 수행한다.

## 기본 검사

먼저 솔루션을 빌드한다. `semantics.py`, `ssa_matrix.py`, `expansion.py`는 [최신 계측기](arc/README.md)가 필요하다. 아래 두 빌드 명령은 해당 아키텍처의 Visual Studio 개발자 명령 프롬프트에서 실행한다. DVM이나 계측기 소스를 바꿀 때마다 계측기를 다시 빌드한다.

```powershell
test\backend\unit.cmd x64Debug
test\backend\arc\build_probe.cmd x64Debug
python test/backend/ancestor_calls.py --bin x64Debug --out test/tmp/ancestor-calls
python test/backend/machine_smoke.py --bin x64Debug --tests test/tmp/units/x64Debug/machine_tests.exe
python test/backend/runner_test.py
python test/backend/semantics.py --bin x64Debug --out test/tmp/evaluation
python test/backend/ssa_matrix.py --bin x64Debug --out test/tmp/ssa-matrix
python test/backend/expansion.py --bin x64Debug --out test/tmp/expansion
python test/backend/shapes.py --bin x64Debug --out test/tmp/shapes
python test/backend/options_test.py x64Debug
python test/backend/integration.py --bin x64Debug --out test/tmp/abi
python test/backend/generate.py --seed 704 --size 8 --count 4 --out test/tmp/generated --bin x64Debug --mode 2-linear
python test/backend/compare.py --bin x64Debug --out test/tmp/reference --jobs 4
python test/backend/compare.py --bin x64Debug --out test/tmp/candidate --opt 1 --regalloc linear --baseline test/tmp/reference/x64Debug/dvm/0-stack --jobs 4
```

[ssa_matrix.py](ssa_matrix.py)는 `stack`과 `linear`에서 기준 O2, 필요한 분석과 대상 패스만 켠 경우, 전체 적용, 대상 패스를 끈 경우를 비교한다. 수명 이벤트, 프레임 배치, 실행 계수와 분석 전용 빌드의 바이트코드를 검사한다. `matrix.json`에 판정을, 각 사례 폴더에 소스와 IR, VM, `metrics.json`과 `probe.stderr`를 보존한다. [expansion.py](expansion.py)는 호출 인자의 평가 횟수, 재귀, 정수 경계, 증가·감소 루프와 부분 전개를 검사한다. 두 검사와 [소유권 검사](ownership_cases.py)를 포함한 `semantics.py`는 `suite.py`에서도 실행한다.

기계 명령 검사에서 만든 VM을 실행할 때도 같은 구성의 `machine_tests.exe`와 `dvm.exe`를 짝지어 사용한다. 네 구성을 빌드한 별도 체크아웃의 도구 목록과 DLL 의존성은 `dumpbin.exe`를 사용할 수 있는 환경에서 확인한다. 아래 `test/tmp/clean`을 그 체크아웃의 루트 경로로 바꾼다.

```powershell
python test/backend/cutover.py --root test/tmp/clean --report test/tmp/tools.json
```

기준 없이 실행한 `compare.py`는 각 입력의 `>>> ... <<<` 출력 또는 `EXPECT_REJECT` 진단으로 판정한다. 실패가 있으면 종료 코드가 1이다. 기준을 지정하면 같은 파일의 해시·실패 단계·종료 코드·출력·오류를 비교한다. 이전부터 실패한 사례는 `failed`에 남고, 차이가 있거나 결과가 빠지면 `changed`에 들어간다. `return_01.dum`의 잘못된 반환을 새 컴파일러가 10행에서 먼저 거부하는 경우와 `refcnt_08.dum`의 빈 출력이 배열 원소 소멸 순서 `01234`와 정확히 일치하게 된 경우는 `intentional`로 분리한다. 이때도 입력 해시와 대상을 검사한다.

각 실행의 `manifest.json`에는 도구와 입력 해시, 실행 경로를 남긴다. 입력별 `result.json`과 `*.stdout`, `*.stderr`에 실제 명령, 실행 시간, 파일 크기, 원본 스트림을 보존한다. `--dump`를 추가하면 IR과 할당 지도도 함께 저장한다. `--opt ssa`는 SSA 변환과 제거만 실행하는 검사 경로다. 디버그 옵션을 명시한 파일은 기본 모드와 `0-stack`에서 디버그 옵션을 유지한다. 나머지 모드에서는 일반 프로그램으로 실행하고 `debugDisabled`를 기록한다.

## 전체 차등 검사

먼저 각 빌드와 같은 아키텍처의 Visual Studio 개발자 명령 프롬프트에서 [ARC 계측기](arc/README.md)를 빌드한다. 예를 들어 x64 Debug는 `test\backend\arc\build_probe.cmd x64Debug`를 실행한다. DVM을 변경하면 계측기도 다시 빌드한다.

```powershell
python test/frontend/snapshots.py x64Debug/dumlet.exe test/tmp/syntax --jobs 4
python test/backend/suite.py --bin x64Debug --baseline test/tmp/reference --reference dvm/0-stack --snapshots test/tmp/syntax --out test/tmp/full --jobs 4
```

`--bin`에는 빌드 폴더를 여러 개 지정할 수 있다. 각 폴더 이름이 비교 기준의 구성 이름과 일치해야 한다. 보관한 전환 전 결과를 사용할 때는 `--reference legacy/original`을 지정한다. 프런트엔드와 문법을 이전 버전과 비교하려면 `--snapshots`에 보관한 기준 스냅숏을 전달한다.

`suite.py`는 각 빌드에서 [ARC 검사](arc/README.md), [문법 검사](../grammar/README.md)와 [연산자 검사](operators.py)를 실행한다. ARC 검사는 VM 단위 검사, 기본·`2-linear` 수명과 힙 계측, ARC 켬·끔 대입 문법 및 수신 객체 캡처를 포함한다. 계측기가 없거나 결과가 누락되면 실패한다. 연산자 검사는 지정한 각 모드에서 멤버와 전역 함수, 명시적 호출, 중첩 연산, 평가 순서, 디버그 심볼과 오류 진단을 검증한다. 별도로 실행하려면 다음 명령을 사용한다.

```powershell
python test/backend/operators.py --bin x64Debug --out test/tmp/operators
```

확장자 변경 전에 저장한 기록을 비교할 때는 입력 파일명, 진단의 파일 위치와 AST의 파일명만 새 확장자에 맞춰 읽는다. 원본 해시, 문자열 리터럴, 출력과 행·열 번호는 그대로 비교한다. 예전 도구로 기준을 다시 만들려면 당시의 소스와 라이브러리도 함께 사용한다.

전환 당시의 기준 폴더와 스냅숏이 있으면 다음 명령으로 네 구성을 한 번에 비교할 수 있다. 새 체크아웃에서는 앞의 `compare.py` 명령과 같이 구성별로 `0-stack` 결과를 만들고 그 경로를 기준으로 사용한다.

```powershell
python test/backend/suite.py --bin x64Debug x64Release Win32Debug Win32Release --baseline test/tmp/baseline/0 --reference legacy/original --snapshots test/tmp/precutover/snapshots --out test/tmp/recheck --jobs 4
```

검사 대상은 기본 설정, 최적화 없음, SSA 왕복, O1, O2이며 각 명시적 수준에서 스택·선형 할당기를 모두 실행한다. 전체 모드에서 159개 사례와 별도로 ABI와 생성 입력을 대조한다. 생성 입력은 독립 정수 계산과 변수 이름 변경·임시 변수·`+ 0`을 적용한 짝을 검사한다. 실행 결과가 틀리면 같은 실패를 유지하면서 블록과 식을 축소하고 각 시도의 명령과 덤프를 저장한다.

`integration.py`의 디버거 검사는 배열 대입 10행에서 재개한 결과, 다중 파일에서 직접 호출한 함수의 인자와 복귀 뒤 지역 변수, 두 번째 인터페이스의 간접 호출로 들어가고 나오는 스택을 검사한다. FFI는 실제 내장 변환기와 각 빌드의 DLL을 사용한다. 엔진 호스트의 주석 처리된 콜백은 실행하지 않는다.

### 차기 개발 계획의 결과 확인

네 구성의 전체 검사가 끝나면 [audit_matrix.py](audit_matrix.py)로 보관된 DVM 기준 결과와 현재 도구·입력의 SHA-256을 기록한다. 각 기준 폴더에 compare.py가 저장한 manifest.json과 159개 결과가 있어야 한다. 다음 예는 위의 --out test/tmp/full을 사용한다.

~~~powershell
python test/backend/audit_matrix.py --full test/tmp/full --toolset v143 --report test/tmp/matrix-audit.json
~~~

error_03과 return_01은 구문 분석 성공, 의도한 오류의 위치와 내용, 종료 코드, VM 파일 미생성을 검사한다. new_01은 세 할당의 양수 오프셋·정렬·영역 분리, new_02는 같은 크기 블록의 해제 후 재사용을 검사한다. Linux에서는 두 예제와 수동 관리 리스트 예제를 계측기로 다시 실행해 할당·해제 균형도 확인한다. 입력과 테스트 라이브러리가 변경됐으므로 새 비교 기준을 생성한다. 이전 기록은 해당 소스 버전과 함께 보관한다.

[실제 호스트와 반복 성능 검사](acceptance/README.md#4-호스트와-성능-검사-실행)는 배포 도구 확인과 별도로 실행한다.

## 성능 측정

```powershell
python test/backend/bench.py --bin x64Release --out test/tmp/performance --samples 30 --warmup 3
```

`--legacy`에 보관한 Release 도구 폴더를 별도로 지정하면 비교군에 넣는다. 측정 순서를 회전하면서 `dl` 실행과 생성된 파일의 `dvm` 실행을 따로 재고 첫 모드를 기준으로 비교한다. `--probe test/tmp/arc-probe/x64Release/probe.exe`를 지정하면 동적 계수도 기록한다.

### O2의 최적화 효과 비교

x64 Release 계측기를 빌드한 뒤 다음 명령을 실행한다. `--baseline`에 `--bin`과 같은 폴더를 지정하면 기준 컴파일에만 `--disable-pass=ssa-opt`를 추가한다. 이전 컴파일러를 보관한 폴더를 지정하면 그 빌드의 O2를 기준으로 삼는다.

```powershell
python test/backend/bench.py --bin x64Release --baseline x64Release --modes 2-stack 2-linear --cases direct fields self_assign local_object fixed_loop --warmup 3 --samples 30 --out test/tmp/perf-paired
python test/backend/bench.py --bin x64Release --baseline x64Release --cases partial_loop --unroll-factor=2 --out test/tmp/perf-partial2
```

같은 아키텍처·할당기에서 기준과 변경 빌드를 교대로 실행한다. 두 빌드 모두 `dumlet.exe`와 `dvm.exe`의 프로세스 실행 시간을 따로 잰다. 검증과 덤프, 계측은 시간 측정 전에 별도로 수행한다. `--check-only`는 출력, IR, 기계 명령, 프레임, 스필·재적재와 실행 계수만 검사한다. 9회 누적 루프 `partial_loop`는 명시적으로 선택하고, 4배 부분 전개를 측정할 때는 `--unroll-factor=4`와 새 출력 경로를 지정한다.

입력과 할당기별로 최소 3회 예열하고 30회 측정한다. VM 실행 시간 중앙값이 5% 이상, 컴파일 시간 중앙값이나 VM 파일 크기가 10% 이상 증가하면 두 번 더 독립적으로 측정한다. 같은 지표가 세 번 중 두 번 이상 기준을 넘으면 실패한다. `samples.json`과 `performance.json`에 실행 명령, 도구 해시, 원시 시간, 중앙값·p95·MAD와 재측정 결과를 남긴다. `performance.md`에 정적 명령과 실제 실행 계수를 구분해 표시한다.
