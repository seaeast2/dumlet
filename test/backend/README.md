# 백엔드 검증

저장소 루트에서 실행한다. Python 3.12와 해당 구성의 `dl.exe`, `dumlet.exe`, `dvm.exe`, `ddb.exe`, `dvm_ffi.dll`을 사용한다. 경로를 포함한 옵션은 각 인자를 분리해 전달한다. 결과가 섞이지 않도록 실행할 때마다 새 출력 폴더를 고른다.

## 기본 검사

```powershell
test\backend\unit.cmd x64Debug
python test/backend/machine_smoke.py --bin x64Debug --tests test/tmp/units/x64Debug/machine_tests.exe
python test/backend/runner_test.py
python test/backend/semantics.py --bin x64Debug --out test/tmp/evaluation
python test/backend/shapes.py --bin x64Debug --out test/tmp/shapes
python test/backend/options_test.py x64Debug
python test/backend/integration.py --bin x64Debug --out test/tmp/abi
python test/backend/generate.py --seed 704 --size 8 --count 4 --out test/tmp/generated --bin x64Debug --mode 2-linear
python test/backend/compare.py --bin x64Debug --out test/tmp/reference --jobs 4
python test/backend/compare.py --bin x64Debug --out test/tmp/candidate --opt 1 --regalloc linear --baseline test/tmp/reference/x64Debug/dvm/0-stack --jobs 4
```

`unit.cmd <구성>`은 솔루션을 빌드한 뒤 대상 아키텍처에 맞는 Visual Studio 개발자 명령 프롬프트에서 실행한다. 기계 명령 검사에서 만든 VM을 실행할 때도 같은 구성의 `machine_tests.exe`와 `dvm.exe`를 짝지어 사용한다. 네 구성을 빌드한 별도 체크아웃의 도구 목록과 DLL 의존성은 `dumpbin.exe`를 사용할 수 있는 환경에서 확인한다. 아래 `test/tmp/clean`을 그 체크아웃의 루트 경로로 바꾼다.

```powershell
python test/backend/cutover.py --root test/tmp/clean --report test/tmp/tools.json
```

기준 없이 실행한 `compare.py`는 각 입력의 `>>> ... <<<` 기대값으로 판정한다. 알려진 실패가 있으면 종료 코드가 1이다. 기준을 지정하면 같은 파일의 해시·실패 단계·종료 코드·출력·오류를 비교한다. 이전부터 실패한 사례는 `failed`에 남고, 차이가 있거나 결과가 빠지면 `changed`에 들어간다. `return_01.dum`의 잘못된 반환을 새 컴파일러가 10행에서 먼저 거부하는 경우와 `refcnt_08.dum`의 빈 출력이 배열 원소 소멸 순서 `01234`와 정확히 일치하게 된 경우는 `intentional`로 분리한다. 이때도 입력 해시와 대상을 검사한다.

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

## 성능 측정

```powershell
python test/backend/bench.py --bin x64Release --out test/tmp/performance --samples 30 --warmup 3
```

`--legacy`에 보관한 Release 도구 폴더를 별도로 지정하면 비교군에 넣는다. 대상마다 먼저 체크섬을 검사하고 별도 컴파일로 명령 수·프레임·스필·재적재와 패스별 시간을 수집한다. 측정 시에는 검증·덤프 옵션을 빼고 순서를 회전하면서 `dl` 실행과 생성된 파일의 `dvm` 실행을 따로 잰다. `samples.json`과 `performance.json`에 원시 시간, 중앙값, p95, MAD, 첫 모드 대비 증감률을 남긴다. `performance.md`에서 요약을 볼 수 있다. 동적 명령 수는 계측하지 않으므로 `null`이다.
