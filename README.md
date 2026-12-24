# dumlet

dumlet은 C++과 Java 문법을 바탕으로 만든 스크립트 언어입니다. C++17 컴파일러가 `.dum` 소스를 기본적으로 DVM 바이트코드로 변환하며 Native C, WebAssembly와 SPIR-V 출력도 지원합니다. 저장소에는 컴파일러 드라이버, 가상머신, 디버거와 외부 함수 연동 예제가 포함되어 있습니다.

- [빌드와 실행](#빌드와-실행)
- [Native C 실행과 호스트 연동](#native-c-실행과-호스트-연동) · [성능 보고서](docs/2026-12-24_Dumlet_Native_C_DVM_성능_비교.html)
- [백엔드 선택과 진단](#백엔드-선택과-진단)
- [구문 분석](#구문-분석)
- [언어 기능](#언어-기능) · [클래스와 상속](#클래스와-상속) · [연산자 재정의](#연산자-재정의)
- [메모리 관리](#메모리-관리)
- [기능 지원 현황](#기능-지원-현황) · [미구현 기능 목록](#미구현-기능-목록) · [구현 완료 목록](#구현-완료-목록) · [대체·취소 이력](#대체취소-이력)
- [디버깅과 반복 실행](#디버깅과-반복-실행)
- [테스트](#테스트)
- [외부 함수 연동](#외부-함수-연동)

## 빌드와 실행

### Linux와 WSL2

Ubuntu 24.04에서 다음 명령으로 C++17 컴파일러와 C 가상머신을 빌드합니다. `make test`는 `test/arr_01.dum`을 컴파일하고 실행 결과가 `100`인지 확인합니다.

```bash
sudo apt install build-essential rapidjson-dev
make -j2 test
out/dl --verify-ir -o out/arr test/arr_01.dum
out/dvm out/arr.vm
```

RapidJSON 헤더를 직접 준비했다면 `make -j2 test RAPIDJSON_INCLUDE=/path/to/rapidjson/include`를 사용합니다. [Dumlet Studio](https://github.com/seaeast2/DumletStudio)에서는 서브모듈 옆의 `../rapidjson/include`를 자동으로 찾습니다.

Linux 빌드는 [드라이버](ddriver/README.md) `dl`과 `dumletc`, `dvm`, `ddb`를 제공합니다. `out/dl`은 같은 폴더의 `dumletc`를 호출하고 출력 이름에 `.vm`을 붙입니다. 호스트에 DVM을 포함할 때는 `VM`에 이 저장소 경로를 지정하고 `vm.mk`의 `DVM_SRC`와 `DVM_FLAGS`를 사용합니다. Linux용 할당기는 단일 스레드 실행을 전제로 하며 외부 함수는 정적으로 링크합니다. Windows용 도구는 아래 Visual Studio 빌드를 사용합니다.

### Linux 내장 DVM과 의존성 기록

호스트 Makefile에서 `VM`을 Dumlet 저장소 경로로 설정하고 `$(VM)/vm.mk`, `$(VM)/embed/build.mk` 순서로 포함합니다. `$(EMBED_SRC)`를 `$(EMBED_FLAGS)`로 별도 디렉터리에 C 오브젝트로 컴파일하고 호스트에 `-lm`과 함께 링크합니다. 독립형과 같은 명령어 실행 루프를 사용합니다.

```bash
make -f embed/test.mk test
out/dumletc --verify-ir -d -I test/test_import --depfile out/import.deps -o out/import.vm test/import_04.dum
out/dvm out/import.vm
tr '\000' '\n' < out/import.deps
```

첫 명령은 ASan과 UBSan으로 내장 API를 검사합니다. 필요하면 위와 같은 `RAPIDJSON_INCLUDE`를 지정하세요. 선택 옵션 `--depfile`은 입력 파일과 직접·간접 import 파일의 경로를 파싱 순서대로 기록합니다. 마지막 경로까지 각각 NUL 바이트로 끝납니다. `-d`는 디버그 정보를 추가합니다.

[내장 C API 사용법](embed/README.md)에 따라 신뢰하는 컴파일러 출력만 로드하세요. 단일 스레드에서 호출하고 콜백을 포함해 실행 중에 VM에 재진입하지 마세요. `dvm_resume`은 명령어 수와 호출 스레드의 CPU 시간을 제한합니다. 호스트 콜백은 VM이 중간에 멈출 수 없으므로 실행 시간을 자체적으로 제한해야 합니다.

### Windows

1. Visual Studio에서 C++ 데스크톱 개발 도구와 Windows 10 SDK를 준비합니다. 기본 도구 집합은 VS 2019의 v142입니다.
2. `RapidJsonIncludeDir` 환경 변수에 RapidJSON의 `include` 경로를 지정합니다. 컴파일러가 이미 `rapidjson/document.h`를 찾을 수 있다면 이 단계를 생략합니다.
3. [dumlet.sln](dumlet.sln)을 열어 Debug와 x64를 선택하고 솔루션을 빌드합니다.

VS 2022의 Developer PowerShell에서 v143으로 빌드하려면 아래처럼 실행합니다. `RapidJsonIncludeDir`에는 `rapidjson` 폴더의 상위 경로를 지정합니다.

```powershell
msbuild dumlet.sln /m /p:Configuration=Debug /p:Platform=x64 /p:PlatformToolset=v143 /p:RapidJsonIncludeDir=C:\rapidjson\include
```

저장소 루트에서 다음 예제를 실행하면 `100`이 출력됩니다.

```powershell
.\x64Debug\dl.exe test\arr_01.dum -o x64Debug\out
.\x64Debug\dvm.exe x64Debug\out.vm
```

공식 소스 확장자는 **`.dum`**입니다. `import hello;`는 [hello.dum](test/test_import/hello.dum)을 찾습니다. `import`는 파일의 다른 선언보다 먼저 쓰고, 모듈 검색 경로가 여러 개라면 `-I`를 반복하세요.

```powershell
.\x64Debug\dl.exe -I test\test_import test\import_04.dum -o x64Debug\imported
.\x64Debug\dvm.exe x64Debug\imported.vm  # hello100
```

### 빌드 산출물

| 파일 | 역할 |
| --- | --- |
| `dl.exe` | [컴파일러 드라이버](ddriver/README.md). 입력과 옵션을 정리해 컴파일러를 한 번 실행합니다. |
| `dumlet.exe` | 스크립트에서 직접 DVM 실행 코드(`.vm`)를 생성합니다. |
| `dvm.exe` | 가상머신에서 실행 코드를 실행합니다. |
| `dvm_ffi.dll` | 가상머신과 외부 함수를 연결합니다. |
| `ddb.exe` | 디버그 정보가 포함된 스크립트를 디버깅합니다. |

## Dumlet Standard Library 1.0

기본 타입 `string`은 별도 모듈 없이 `"HP " + 75`, `message += "!"`와 내용 비교를 지원합니다. [문자열 사용법](docs/stdlib/2026-12-16_문자열_사용법_completed.md)에서 UTF-8 인덱싱과 반복 연결용 `StringBuilder`, `Split`, `Format` 예제를 확인하세요.

[표준 라이브러리](docs/stdlib/2026-12-16_Dumlet_표준_라이브러리_1.0_사용_안내_completed.md)는 리스트, 스택, 큐, 쌍, 게임 수학, 정렬과 검색을 Dumlet 소스 모듈로 제공합니다. 다음 [첫 예제](test/stdlib/collections/list_intro.dum)는 `3 10 30`을 출력합니다.

```powershell
.\x64Debug\dl.exe -I stdlib/collections test/stdlib/collections/list_intro.dum -o list_demo
.\x64Debug\dvm.exe list_demo.vm
```

배포본은 `-I script/stdlib`을 지정합니다. 기존 엔진 프로젝트는 [이전 안내](docs/stdlib/2026-12-16_기존_엔진_프로젝트_이전_completed.md)에서 모듈 검색 순서와 객체 소유권을 확인하세요.

## Native C 실행과 호스트 연동

동기 프로그램은 전역의 무인자 `int main()` 또는 `void main()`을 실행합니다. `dl --backend=native-c`는 C11 소스를, 같은 명령에 `--native-exe`를 붙이면 플랫폼 실행 파일을 만듭니다. 저장소 루트에서 아래 예제를 실행하면 `100`이 출력됩니다. 실행 파일에는 DVM이나 비동기 스케줄러가 필요하지 않습니다.

```bash
make -j4 out/dl
out/dl --backend=native-c --native-exe --opt=2 test/arr_01.dum -o out/arr01
out/arr01
```

```powershell
# Visual Studio x64 개발자 명령 환경
.\x64Release\dl.exe --backend=native-c --native-exe --opt=2 test\arr_01.dum -o arr01
.\arr01.exe
```

Linux의 기본 C 컴파일러는 `cc`이고 Windows는 `cl`입니다. `DUMLET_CC`에 실행 파일 경로를, `DUMLET_RUNTIME`에 `dvm` 디렉터리 경로를 지정할 수 있습니다. `make native-sdk NATIVE_SDK=out/native-sdk`는 컴파일러, 드라이버, 헤더, CLI 호스트와 스케줄러를 새 경로에 모읍니다. C 컴파일러와 표준 라이브러리 모듈은 별도로 준비합니다. Windows x64 검증에는 MinGW와 Wine을 사용했습니다. 실제 Windows의 MSVC Debug·Release 빌드는 CI 검사 대상으로 등록했습니다.

### C11 및 C++17 예제

운영체제 종료 코드에는 32비트 계산값 전체가 보존되지 않을 수 있습니다. 배열 예제의 반환값 `12822969`를 확인하려면 [공개 API](dvm/native/dumlet_program.h)와 [C++ 호스트](test/native/result.cpp)를 사용하세요. 생성 C는 C11로 컴파일해 연결합니다. [C 호스트](dvm/native/cli.c)에도 생성, 출력, 오류 확인과 정리의 예가 있습니다.

```bash
out/dumletc --backend=native-c --opt=2 --verify-ir --dump-ir=out/array-ir \
    -o out/array.c test/backend/perf/array.dum
cc -std=c11 -O2 -ffp-contract=off -Idvm -c out/array.c -o out/array.o
c++ -std=c++17 -Idvm test/native/result.cpp out/array.o -o out/array-host
out/array-host
```

- `dn_create`와 `dn_run`은 성공 시 1, 오류 시 -1을 반환합니다. 정상 실행에서만 결과를 씁니다. 실행 오류는 `dn_last_error`로 복사한 뒤 인스턴스를 파괴하세요. `dn_run`을 반복하면 전역 상태가 유지됩니다. 동적 초기화를 한 번만 실행하려면 `-init_once` 또는 드라이버의 `-c`를 사용하세요.
- 같은 프로그램의 여러 인스턴스를 한 스레드에서 교대로 실행할 수 있습니다. 기본 한도는 run 또는 tick당 기본 블록 100만 개, 호출 깊이 512, 논리 프레임 1 MiB, 동적 메모리 16 MiB입니다. 큰 프레임은 힙에 둡니다. 문자열에는 별도 1 MiB 상한이 있습니다. 동적 메모리 주소는 인스턴스별 32비트 오프셋입니다. 오래 실행하며 가상 주소를 소진하면 오류가 발생합니다.
- 비동기 `async Task main()`은 생성 C와 `dvm/dvm_task.c`를 함께 링크합니다. [기존 호스트](test/async/native/host.c)를 사용하거나 생성 C를 `-DDUMLET_NATIVE_CONTEXT_ONLY`로 빌드하고 `dn_tick`에 프레임 번호와 밀리초를 공급하세요. 0은 대기, 1은 완료, -1은 오류입니다. 요청·이벤트는 `dn_request`와 `dn_post_event`를 사용합니다. 작업 결과의 객체 수명 관리는 `-r -I test/lib`와 `import refcnt`가 필요합니다.
- 외부 함수는 `--native-allow=함수명`으로 명시하고 `dn_config.bindings`에 이름·원형·콜백을 등록합니다. [바인딩 예제](test/native/bindings.c)처럼 문자열과 정수 배열은 호출 동안만 읽을 수 있습니다. DVM 전용 중단 호출 `dvm_resume`, 임의의 VM 주소와 네이티브 명령 단위의 ddb 디버깅은 지원하지 않습니다.
- `native-input.txt`에는 SSA 제거 뒤의 IR이, `native-layout.txt`에는 진입점·슬롯·외부 심벌과 위치 정보가 있습니다. O2에서 `--disable-pass=native-index`로 배열 접근 결합을, `--disable-pass=native-frame`으로 재귀 호출의 프레임 인자 전달을 끌 수 있습니다.

`make test-native`로 호스트, 배열, 관리 객체, 진단과 배포 검사를 실행합니다. [구현 범위와 검증 기록](docs/2026-12-24_Dumlet_Native_C_개발계획_completed.md)과 [성능 비교 보고서](docs/2026-12-24_Dumlet_Native_C_DVM_성능_비교.html)에서 작업별 측정값과 제약을 확인하세요.

## 백엔드 선택과 진단

기본 설정은 `--opt=0 --regalloc=stack`입니다. `dl.exe`에는 `-o x64Debug\out`처럼 확장자를 뺀 이름을, `dumlet.exe`에는 `-o x64Debug\out.vm`처럼 전체 파일명을 지정합니다. 두 도구의 기본 대상은 `--backend=dvm`입니다. `--backend=native-c`, `--backend=wasm`, `--backend=spirv`도 선택할 수 있습니다. `dl`은 대상에 따라 `.vm`, `.c`, `.wasm`, `.spv`를 붙입니다. 컴파일에 실패하면 드라이버는 0이 아닌 값을 반환합니다. 기존 출력 파일이 남아 있을 수 있으므로 성공 여부를 먼저 확인하세요.

* `--ssa-roundtrip`은 O0에서 SSA 변환과 제거를 검사합니다. 디버그 옵션 `-d`와 함께 사용할 수 없습니다.
* `--opt=1`은 SSA 변환, 상수 전파, 분기·중복식·죽은 코드 정리를 수행합니다.
* `--opt=2`는 지배 관계를 이용한 공통식 제거, 지역 메모리 접근 정리, 루프 불변식 이동과 기계 명령 정리를 추가합니다. [ARC·SSA 최적화](docs/2026-12-12_Dumlet_ARC와_SSA_기반_백엔드_최적화_개발계획_completed.md)는 작은 스칼라 함수 인라이닝, 비소유 포인터 승격, Memory SSA 기반 중복 읽기 제거, 자동 참조 증감 제거, 제한적인 객체 스택 할당과 정수 루프 완전 전개를 수행합니다.
* O2에서 `--disable-pass=ssa-opt`로 공통 SSA 확장을 끌 수 있습니다. `--disable-pass=inline`처럼 `ptr-ssa`, `inline`, `memory-ssa`, `load-cse`, `arc-opt`, `stack-objects`, `unroll`을 개별 지정할 수도 있습니다. 여러 개를 끄려면 옵션을 반복하세요. `memory-ssa`를 끄면 이를 사용하는 읽기·ARC·스택 변환도 건너뜁니다. 부분 전개 실험에는 `--unroll-factor=2` 또는 `--unroll-factor=4`를 사용합니다.
* DVM 배포용으로는 `--opt=2 --regalloc=linear`를 권장합니다. O2에서 직접 분기(`dvm-branch`), 복사 정리(`dvm-move`), 선형 스캔 후 레지스터 재사용(`dvm-regalloc`), 호출 인자와 반환값의 복사 절감(`dvm-call`)을 적용합니다. `--disable-pass=dvm-call`처럼 하나씩 끌 수 있습니다. 이 네 옵션은 DVM O2 전용이며 `ssa-opt`와 독립적으로 동작합니다.
* `--regalloc=linear`로 선형 스캔 할당을 켭니다. `-d`는 `--opt=0 --regalloc=stack`에서만 동작합니다.
* `--verify-ir`는 패스별 검증을 켭니다. `--dump-ir`에 매번 새 폴더를 지정하면 소스 위치가 포함된 IR, 각 변환 결과, 기계 명령과 할당 위치를 대조할 수 있습니다.
* `stats.txt`에서 패스별 후보·적용·거부 건수와 명령·블록 증감을, `timings.txt`에서 소요 시간(ms)을 확인합니다. O2의 `memory-ssa.txt`에는 읽기 최적화 직전 각 메모리 사용·정의와 합류 지점이 기록됩니다.
* DVM의 `machine.txt`에서 비교와 분기가 결합된 `compare-branch`와 실제 VM 명령을, `allocated.txt`에서 함수별 패스 적용·거절 사유와 스필 통계를 확인합니다. [성능 측정 방법](test/backend/perf/README.md)과 [최적화 결과](docs/2026-12-24_Dumlet_DVM_성능_최적화_개발계획_completed.md)에 비교 조건과 한계를 정리했습니다.

```powershell
.\x64Debug\dl.exe --opt=1 --regalloc=linear --verify-ir --dump-ir=test\tmp\ir1 test\arr_01.dum -o x64Debug\arr
.\x64Debug\dvm.exe x64Debug\arr.vm
.\x64Debug\dl.exe --opt=0 --regalloc=stack test\arr_01.dum -o x64Debug\reference
.\x64Debug\dvm.exe x64Debug\reference.vm
```

결과가 다르면 두 실행의 명령, 소스와 덤프를 함께 보관합니다. [검사 실행 방법](test/backend/README.md)과 [전환 검증 기록](test/backend/results.md)에서 비교 대상과 기존 실패를 확인할 수 있습니다.

배포 파일을 확인하려면 네 가지 구성을 빌드하고 `.\copy_to_engine.bat test\tmp\package`처럼 **빈 준비 폴더**를 지정합니다. 인자를 생략하면 기존 엔진 경로에 직접 복사합니다. [배포 검사](test/backend/cutover.py)는 별도 임시 폴더에서 도구 목록과 DLL 의존성, 산술 스크립트의 실행 결과를 확인합니다.

## 구문 분석

[dumlet 문법](docs/2026-12-12_Dumlet_문법_completed.md)에 정의된 구문을 C++17 렉서와 재귀 하향 파서가 읽고 바로 AST를 만듭니다. 빌드나 실행에 ANTLR4, Java 또는 별도 코드 생성 과정이 필요하지 않습니다. [dumlet.g4](dumlet.g4)는 전환 당시의 문법을 비교할 수 있도록 보관합니다.

```powershell
.\x64Debug\dumlet.exe --dump-tokens test\arr_01.dum
.\x64Debug\dumlet.exe --parse-only -I test\test_import test\import_04.dum
.\x64Debug\dumlet.exe --dump-ast test\closure_05.dum
```

`--dump-tokens`는 한 파일의 토큰 배열을 JSON으로 출력합니다. `--parse-only`는 여러 입력과 import를 검사하며 `main` 함수나 출력 파일을 요구하지 않습니다. `--dump-ast`는 제네릭을 인스턴스화하기 전의 AST를 JSON으로 출력합니다. 파일 위치는 1부터 시작하는 행과 0부터 시작하는 열로 표시합니다.

## 언어 기능

### 프로그램 시작점과 출력

실행은 `main()`에서 시작합니다. 정수 결과를 반환하는 `int main()`과 반환값이 없는 `void main()`을 사용할 수 있습니다. 아래 예제를 `hello.dum`으로 저장하고 [빌드와 실행](#빌드와-실행)의 명령에서 입력 파일을 바꾸면 `sum=42`가 출력됩니다.

```dum
void printf(string format, int value);

int sum(int a, int b) {
    return a + b;
}

int main() {
    printf("sum=%d", sum(20, 22));
    return 0;
}
```

`printf`는 DVM이 제공하는 외부 함수입니다. 호출에 맞춰 인자의 타입과 개수를 선언하세요. [내장 출력 함수](dvm/dvm_ffi.c)는 정수 `%d`, 실수 `%f`, 문자 `%c`, 문자열 `%s`를 처리합니다. C의 가변 인자 선언이나 폭·정밀도 지정은 지원하지 않습니다.

### 비동기 함수와 프레임 실행

`async Task main()`을 진입점으로 사용합니다. 비동기 함수를 호출하면 작업이 준비 큐에 등록됩니다. `await`는 결과가 준비돼 있으면 바로 읽습니다. 기다려야 하면 현재 함수의 재개 위치와 필요한 값만 저장하고 다른 작업에 실행 기회를 줍니다.

```dum
void printf(string format, int value);

async Task<int> attack(int damage) {
    await delay(1000);
    damage += 50;
    await delay(500);
    return damage;
}

async Task main() {
    Task<int> a = attack(100);
    Task<int> b = attack(20);
    int first = await a;
    int second = await b;
    await nextFrame();
    printf("%d", first + second);
}
```

```bash
out/dumletc --verify-ir -d -o out/attack.vm test/async/ok/attack_pair.dum
out/dvm --async-clock=test/async/traces/attack_pair.clock out/attack.vm
python3 test/async/run.py --target dvm --all-modes --out out/async
```

두 작업은 같은 프레임에 시작해 1,500 ms에 각각 150과 70을 반환합니다. 시계 파일에 4번 프레임이 두 번 있어도 출력은 5번 프레임의 `220` 한 번입니다. 시계 파일을 생략하면 단조 시계를 쓰며 기본 프레임 간격은 16 ms입니다. `--async-trace`로 작업 생성을 비롯한 실행 순서를 표준 오류에서 확인할 수 있습니다.

- `Task`는 값 없는 완료를, `Task<T>`는 T 결과를 나타냅니다. 여러 소비자가 같은 결과를 읽을 수 있습니다. 핸들을 버린 작업도 실행되고, 마지막 작업이 끝나야 프로그램이 종료됩니다.
- `delay(0)`은 `nextFrame()`과 같습니다. `waitKey(int)`, `waitAnimation(int)`은 [내장 호스트](embed/README.md)가 신호를 전달해야 합니다. `cancel(t)`는 아직 종료되지 않은 다른 작업을 취소하면 참을 돌려줍니다. 취소된 작업에 대기하면 인스턴스가 오류로 종료됩니다.
- DVM에서는 정수·부동소수점·불리언·문자열과 ARC 객체·배열 결과를 지원합니다. 객체를 대기 중 보존하는 예제는 `-I test/lib -r`로 컴파일하세요. `await 1`, `await delay(-1)`, `int n = await nextFrame()`은 거부됩니다.
- 네이티브 C와 Wasm은 스칼라 값과 직접 호출을 지원합니다. Vulkan의 `@compute` 및 `@computeFrames`는 별도의 계산 셰이더 진입점입니다. [구현 범위와 대상별 재현 방법](docs/2026-12-24_Dumlet_async_await_개발계획_completed.md#12-진행-기록과-완료-판정)을 참고하세요.

[Tidal Halo](samples/spirv/README.md)는 픽셀마다 `await nextFrame()`으로 유성의 잔광을 보존하는 SPIR-V 예제입니다. Vulkan을 지원하는 Linux 데스크톱에서 `./samples/spirv/run.sh`로 실행하세요.

### 변수와 배열

`타입 이름` 순서로 선언합니다. 기본 타입에는 `bool`, `int`, `float`, `string`, 객체 참조를 다루는 `object`, 타입 정보를 담는 `type`이 있습니다. 반환값이 없을 때는 `void`를 씁니다. 한 줄 주석은 `//`, 여러 줄 주석은 `/* ... */`로 표시합니다.

배열은 `타입[]`으로 선언하고 0부터 인덱싱합니다. 길이를 지정해 만들거나 초기값을 나열할 수 있습니다. 다음 예제는 `7`을 출력합니다.

```dum
void printf(string format, int value);

int main() {
    int[] a = new int[3];
    int[] b = {1, 2, 3};
    int[] c = new int[] {4, 5, 6};
    a[0] = b[1] + c[1];
    printf("%d", a[0]);
    delete c;
    delete b;
    delete a;
    return 0;
}
```

### 연산자와 제어문

| 구분 | 지원 문법 |
| --- | --- |
| 산술과 비교 | `+`, `-`, `*`, `/`, `%`, `==`, `!=`, `<`, `<=`, `>`, `>=` |
| 논리와 조건 | `!`, `&&`, `||`, `조건 ? 참 : 거짓` |
| 비트 | `&`, `\|`, `^`, `~`, `<<`, `>>` |
| 대입 | `=`, `+=`, `-=`, `*=`, `/=`, `%=`, `&=`, `\|=`, `^=`, `<<=`, `>>=` |
| 분기와 반복 | `if`·`else`, `switch`·`case`·`default`, `for`, `while`, `do ... while (...);`, `break`, `continue` |

- 증감은 후위형만 허용합니다. `int a = 1; int b = a++;`를 실행하면 `b`는 1이고 `a`는 2입니다.
- 대입은 독립된 문장으로 씁니다. `if (a = b)`나 `for (i = 0; i < n; i++)`는 허용하지 않습니다. 아래처럼 반복 변수를 선언하거나 루프 앞에서 초기화하세요.

```dum
void printf(string format, int value);

int main() {
    int total = 0;
    for (int i = 0; i < 5; i++) {
        total += i;
    }
    printf("%d", total); // 10
    return 0;
}
```

[연산자 우선순위](docs/2026-12-12_Dumlet_문법_completed.md#식과-우선순위)와 [대입 문법 검사](test/backend/arc/conditions.py)에서 자세한 규칙을 확인할 수 있습니다.

### 클래스와 상속

클래스는 `extends`로 부모 클래스 하나를 상속합니다. 필드와 메서드는 `.`으로 접근합니다. 클래스 이름과 같은 함수는 생성자이고 이름 앞에 `~`가 붙은 함수는 소멸자입니다.

자식 클래스에서 상속받은 필드와 메서드는 이름으로 직접 사용하거나 `this`를 붙여 호출할 수 있습니다. 아래의 `this.value + read()`를 `value + this.read()`로 바꿔도 `42`가 출력됩니다.

```dum
void printf(string format, int n);

class Base {
    int value;
    int read() { return value; }
}

class Child extends Base {
    int result() { return this.value + read(); }
}

int main() {
    Child c = new Child();
    c.value = 21;
    printf("%d", c.result());
    delete c;
    return 0;
}
```

#### 조상 클래스의 메서드 호출

인스턴스 메서드에서 `클래스명.함수명(인자)`로 실행할 조상 구현을 직접 지정할 수 있습니다. 다음 [예제](test/backend/ancestor_calls/dispatch.dum)는 `ABC`를 출력합니다. `B.hello();`를 빼면 `AC`가 출력됩니다.

```dum
void printf(string s);
class A {
    void hello() { printf("A"); }
}
class B extends A {
    void hello() { printf("B"); }
}
class C extends B {
    void hello() {
        A.hello();
        B.hello();
        printf("C");
    }
}
int main() {
    C c = new C();
    c.hello();
    delete c;
    return 0;
}
```

- `B.hello()`는 `B`부터 부모 방향으로 구현을 찾습니다. `B`가 `A.hello`를 그대로 상속했다면 `A.hello`가 실행됩니다.
- 객체는 그대로 유지됩니다. [부모 메서드 안의 `this.hello()`](test/backend/ancestor_calls/virtual.dum)는 실제 객체가 재정의한 메서드를 호출합니다.
- 같은 이름의 변수나 필드가 보이면 그 값의 메서드를 호출합니다. 값에서 메서드를 찾지 못하면 오류가 납니다.
- 클래스 지정은 조상 인스턴스 메서드에만 적용됩니다. 필드나 생성자를 이 방식으로 지정할 수 없습니다. `super`는 일반 식별자입니다.

관련 예제는 [부모와 자식 생성자 호출 순서](test/class_06.dum), [멤버와 지역 변수 구분](test/class_07.dum), [메서드 재정의](test/class_08.dum)입니다.

### 실행 중 타입 확인

`actor`가 `Character`를 상속한 `Player` 객체를 가리킨다면 `actor is Character`는 참입니다. `actor.GetType() == typeof(Character)`는 거짓이고 `actor.GetType().Name`은 `"Player"`입니다. [전체 예제](test/reflection/ok/player.dum)는 `Character Player Player`를 출력합니다.

```dum
if (actor is Player) {
    type actual = actor.GetType();
    if (actual == typeof(Player)) printf("%s", actual.Name);
}
```

`null is Player`는 거짓입니다. `GetType()`을 호출하기 전에 빈 참조를 확인하세요. `typeof`는 `int`, `float`, `bool`, `string`, `object`, 클래스, 인터페이스, 배열과 구체화된 제네릭 타입을 받습니다. `is`와 `GetType()`은 객체 참조에 사용합니다.

이전 소스의 `instanceof`는 `is`로, 내장 타입 `Type`은 `type`으로 바꾸세요. `is`, `type`, `typeof`는 예약어입니다. 예를 들어 매개변수 `ObjectType type`은 `ObjectType objectType`으로 바꾸세요. `Type`은 이제 일반 식별자입니다. 인자 없는 `GetType()`을 인스턴스 메서드로 정의한 경우에도 이름을 바꿔야 합니다. 리플렉션을 사용하는 새 VM 파일은 새 DVM과 함께 배포하세요. [구현과 검증 결과](docs/2026-12-16_Dumlet_Reflection_1.0_구현과_검증_결과_completed.md)에서 호환 범위를 확인할 수 있습니다.

### 인터페이스와 제네릭

인터페이스에는 본문 없는 메서드를 선언합니다. 인터페이스는 `extends`로 여러 인터페이스를 상속할 수 있고, 클래스는 [여러 인터페이스를 구현](test/interface_03.dum)할 수 있습니다. `implements`에 나열한 인터페이스의 모든 메서드를 구현해야 합니다.

[제네릭 클래스](test/generics_01.dum)와 인터페이스의 타입 인자는 `Reader<int>`처럼 지정합니다. 제네릭 함수는 `<T> T identity(T value)`처럼 반환 타입 앞에 타입 매개변수를 선언합니다. 호출할 때 타입을 추론하게 하거나 `identity<int>(42)`처럼 직접 지정할 수 있습니다. 다음 예제는 `42`를 출력합니다.

```dum
void printf(string format, int n);

interface Reader<T> {
    T read();
}

class Box<T> implements Reader<T> {
    T value;
    T read() { return value; }
}

<T> T identity(T value) { return value; }

int main() {
    Box<int> box = new Box<int>();
    box.value = identity<int>(42);
    Reader<int> reader = box;
    printf("%d", reader.read());
    delete box;
    return 0;
}
```

`class Child<T> extends Parent<T>`의 부모와 `implements Reader<T>`의 인터페이스는 특수화마다 별도로 결정됩니다. `T extends Base`는 `Base` 자체와 직접·간접 하위 클래스를 허용합니다. [제약 위반 예제](test/backend/acceptance/roadmap/g4_reject_primitive.dum)처럼 `int`를 넘기면 타입을 사용한 위치에서 컴파일이 중단됩니다.

중첩 타입은 `Box<Box<int> >`처럼 닫는 꺾쇠를 띄어 씁니다. `>>`는 오른쪽 시프트 연산자입니다. [제네릭 함수](test/generics_04.dum)와 [제네릭 인터페이스](test/generics_07.dum) 예제도 참고하세요.

### 열거형과 비트 플래그

열거형은 정수 상수로 구성됩니다. 값을 생략하면 첫 항목은 0, 이후 항목은 직전 값에 1을 더한 값입니다. `Permission.Read`처럼 열거형 이름을 붙여 사용합니다.

```dum
void printf(string format, int n);
enum Permission { None, Read = 1 << 0, Write = 1 << 1 }

int main() {
    Permission flags = Permission.Read | Permission.Write;
    printf("%d", (int)flags); // 3
    return 0;
}
```

같은 열거형끼리 `&`, `|`, `^`와 대응하는 복합 대입을 사용할 수 있고, 단항 `~`도 지원합니다. 정수와 섞어 계산하거나 시프트할 때는 [명시적 변환](test/grammar/flags/permissions.dum)을 사용하세요.

### 고차 함수와 클로저

`(int)->float`는 정수 하나를 받아 실수를 반환하는 함수 타입입니다. 함수를 변수에 저장하고 인자로 넘기거나 반환할 수 있습니다. 클로저가 캡처한 변수는 바깥 함수가 끝난 뒤에도 유지됩니다.

아래 예제는 캡처한 정수 `n`을 객체로 감싸기 위해 [boxing.dum](stdlib/core/boxing.dum)의 `Int` 클래스를 사용합니다. 컴파일할 때 `-I stdlib\core`를 추가하세요.

```dum
import boxing;
void printf(string format, int n);

()->int counter() {
    int n = 0;
    return ()->int { return n++; };
}

int main() {
    ()->int next = counter();
    printf("%d", next());
    printf("%d", next()); // 두 호출의 출력은 01
    return 0;
}
```

### 연산자 재정의

클래스의 멤버 함수 또는 전역 함수로 [연산자 24종](docs/2026-12-12_Dumlet_연산자_재정의_개발계획_completed.md)을 재정의할 수 있습니다. 비트 연산자는 `&`, `|`, `^`, `~`, `<<`, `>>`, `&=`, `|=`, `^=`, `<<=`, `>>=`를 지원합니다.

```dum
class Mask {
    int bits;
    void operator|=(int mask) { bits |= mask; }
    int operator&(int mask) { return bits & mask; }
    bool operator[](int index) { return (bits & (1 << index)) != 0; }
}

int operator&(int left, Mask right) { return left & right.bits; }

int main() {
    local Mask flags = new Mask();
    flags.bits = 0;
    flags |= 5;
    if (flags[2]) {
        return (flags & 4) - (4 & flags);
    }
    return 1;
}
```

`flags & 4`는 `flags.operator&(4)`를, `4 & flags`는 `operator&(4, flags)`를 호출합니다. 복합 대입은 함수 안에서 객체를 변경합니다. `operator[]`의 결과는 읽기 전용입니다. 재정의한 `&&`와 `||`는 양쪽을 모두 평가합니다.

## 메모리 관리

### 기본 모드와 local

기본 설정에서는 `new`로 만든 객체와 배열을 사용한 뒤 `delete`로 해제합니다. 다른 변수가 같은 객체를 가리키고 있다면 해제 후 그 참조를 사용하지 마세요.

지역 변수에 `local`을 붙이면 블록을 벗어날 때 컴파일러가 해당 객체를 삭제합니다. [조기 반환](test/local_02.dum)도 처리합니다. `local`은 삭제 시점을 지정하는 키워드이며, O2의 스택 할당 여부는 컴파일러가 별도로 판단합니다.

```dum
void printf(string text);

class Item {
    ~Item() { printf("end"); }
}

int main() {
    {
        local Item item = new Item();
        printf("begin ");
    } // 여기서 소멸자가 실행되어 begin end 출력
    return 0;
}
```

### 자동 참조 카운팅(ARC)

소스 첫머리에 `import refcnt;`를 넣고 [refcnt.dum](stdlib/core/refcnt.dum)이 있는 폴더를 `-I`로 지정합니다. **컴파일과 실행 양쪽에 `-r`을 사용하세요.** [참조 배열 예제](test/refcnt_08.dum)는 원소의 소멸자에서 `01234`를 출력합니다.

```powershell
.\x64Debug\dl.exe -r -I stdlib\core test\refcnt_08.dum -o x64Debug\arc
.\x64Debug\dvm.exe -r x64Debug\arc.vm
```

- 지역 변수, 값으로 전달한 매개변수, 객체 필드, 참조 배열의 원소와 클로저의 캡처 필드가 참조를 보유합니다. ARC 모드에서 블록을 벗어나면 `local`을 포함한 지역 참조를 놓습니다. 다른 참조가 남아 있으면 객체는 계속 살아 있습니다.
- `refcnt(obj)`는 인자 계산이나 반환 중의 임시 보호를 제외한 참조 수를 보여 줍니다. 참조 수가 0이 된 객체는 수거 대기열에 들어가고 `clearmem()`이 실행될 때 해제됩니다.
- 컴파일러는 조기 반환과 `void main()`의 자연 종료를 포함한 모든 `main()` 종료 경로에서 지역 참조를 정리한 뒤 `clearmem()`을 호출합니다. 긴 루프에서는 필요 없는 참조를 `null`로 비우고 `clearmem()`을 호출해 먼저 수거할 수 있습니다.
- 서로 참조하는 객체는 한쪽 참조를 직접 끊어야 합니다. [상속된 필드의 참조 수와 수거 시점](test/backend/arc/owners/inherited_field.dum)을 확인해 보세요.

ARC를 켜고 생성한 VM 파일은 `!arc_v2`로 시작합니다. 컴파일러와 DVM을 함께 빌드하세요. 새 DVM은 이전 형식도 읽습니다. [ARC 수정 기록](docs/2026-12-12_Dumlet_ARC_메모리_관리_오류_수정_계획_completed.md)과 [수명·힙 검사](test/backend/arc/README.md)에 호환성 검사 방법과 결과가 있습니다.

## 기능 지원 현황

기능을 구현하면 해당 항목을 구현 완료 목록으로 옮기고 예제나 테스트를 연결합니다. 일부만 동작하면 남은 제약을 미구현 목록에 기록합니다. 다른 문법으로 대체하거나 개발을 취소한 항목도 이력을 남깁니다.

### 미구현 기능 목록

| 기능 | 상태 | 남은 작업 또는 현재 동작 |
| --- | --- | --- |
| 코루틴(coroutine) | 미구현 | 실행을 중단하고 재개하는 코루틴을 지원하지 않습니다. |
| 가변 인자(vararg) | 미구현 | `...`를 사용하는 함수 매개변수 선언을 지원하지 않습니다. |
| 내부 클래스(inner class) | 미구현 | 클래스 안에 다른 클래스를 선언할 수 없습니다. |
| 클래스 멤버 접근 제한자 | 미구현 | `public`, `private`, `protected`는 예약어이지만 멤버 선언에 사용할 수 없습니다. |
| `static` 한정자 | 미구현 | `static`은 예약어이지만 정적 변수와 정적 멤버를 선언할 수 없습니다. |
| 향상된 `for` | 구문만 지원 | `for (T item : items)`를 구문 분석한 뒤 컴파일을 거부합니다. |
| `is`, `type`, `typeof`, `GetType()` | 지원 | 클래스·인터페이스와 배열의 실제 타입을 검사합니다. `type` 값은 읽기 전용 `Name`과 동등 비교를 지원합니다. |
| 호출 없는 명시적 타입 인자 | 구문만 지원 | `identity<int>;` 같은 함수 참조는 지원하지 않습니다. |
| 레이블을 지정한 `break`와 `continue` | 구문만 지원 | `break outer;`, `continue outer;`를 구문 분석한 뒤 컴파일을 거부합니다. |

### 구현 완료 목록

| 기능 | 구현 범위와 확인 예제 |
| --- | --- |
| 클래스 상속 | [단일 상속과 상속 멤버 접근](#클래스와-상속), [메서드 재정의](test/class_08.dum) |
| 조상 메서드 명시 호출 | [`A.hello()`와 `B.hello()`](test/backend/ancestor_calls/dispatch.dum)로 현재 객체에서 실행할 조상 구현을 지정합니다. |
| 인터페이스(interface) | [여러 인터페이스 구현](test/interface_03.dum), [제네릭 인터페이스](test/generics_07.dum) |
| 고차 함수(higher-order function) | [함수 전달·반환과 클로저의 변수 포획](#고차-함수와-클로저) |
| 지역 변수와 매개변수의 `const` | [지역 초기화와 읽기](test/backend/acceptance/roadmap/g5_const_local_branch.dum), [재대입 거부](test/backend/acceptance/roadmap/g5_const_local_reassign.dum) |
| 제네릭 타입 치환과 제약 | [멤버 선언](test/backend/acceptance/roadmap/g1_reader_first.dum), [인터페이스](test/backend/acceptance/roadmap/g2_interface_bool_first.dum), [상속](test/backend/acceptance/roadmap/g3_parent_int_first.dum), [하위 타입](test/backend/acceptance/roadmap/g4_transitive_subtype.dum) |
| 제네릭 함수의 명시적 타입 인자 | [명시적 호출과 추론 호출](test/backend/acceptance/roadmap/g5_explicit_type_arguments.dum) |
| 제네릭(generics) | [제네릭 클래스](test/generics_01.dum), [제네릭 함수와 타입 추론](test/generics_04.dum) |
| 열거형 | [열거형 상수와 비트 플래그](#열거형과-비트-플래그) |
| 연산자 재정의 | [멤버 함수와 전역 함수로 연산자 24종 재정의](#연산자-재정의) |
| `local` 키워드 | [블록 종료와 조기 반환 시 객체 삭제](test/local_02.dum) |
| 참조 카운팅(reference counter) | [ARC 메모리 관리](#자동-참조-카운팅arc), [객체 수명과 힙 검사](test/backend/arc/README.md) |

### 대체·취소 이력

| 기존 항목 | 상태 | 결정 내용 |
| --- | --- | --- |
| `super.` 접근 | 대체 | 부모 메서드는 [`클래스명.함수명()`](#조상-클래스의-메서드-호출)으로 호출합니다. `super`는 일반 식별자입니다. `super.field`, `super.method()`, `super()`는 부모 접근 문법으로 지원하지 않습니다. |
| 가비지 컬렉션(garbage collection) | 취소 | 별도 가비지 컬렉터 도입은 취소했습니다. ARC를 사용할 때 순환 참조는 직접 끊어야 합니다. |

## 디버깅과 반복 실행

### 중단점 사용

Linux에서는 `make -j2`로 네 도구를 함께 빌드합니다. 디버거만 빌드할 때는 `make -j2 out/ddb`를 사용하세요. `-d`로 생성한 `.vm`과 `.obj.json`을 같은 폴더에 둡니다.

```bash
out/dumletc -d -o out/arr.vm test/arr_01.dum
out/ddb out/arr.vm
```

Windows에서는 `dl.exe`에 소스 파일을 전달하고 `-o` 뒤에 확장자를 뺀 출력 이름을 지정합니다. 디버깅할 때는 `-d`를 추가합니다. 생성된 `.obj.json`과 `.vm` 파일을 같은 위치에 두고 `ddb.exe`로 실행합니다.

```powershell
.\x64Debug\dl.exe -d test\arr_01.dum -o x64Debug\out
.\x64Debug\ddb.exe x64Debug\out.vm
```

디버거에서 아래 명령을 한 줄씩 입력합니다. `r`로 실행하면 [arr_01.dum](test/arr_01.dum)의 10번째 줄에서 멈춥니다. `c`로 계속 실행하면 `100`이 출력됩니다.

```text
b arr_01.dum 10
r
c
exit
```

같은 위치에 `b 파일명 줄번호`를 다시 입력하면 중단점이 해제됩니다. 멈춘 상태에서 `p`는 지역변수와 매개변수, `n`은 다음 줄 실행, `s`는 함수 안으로 진입하는 단계 실행입니다. `exit` 또는 입력 종료로 디버거를 닫습니다.

### list로 소스 보기

컴파일할 때 `-d`를 지정하고 디버거에 `--source-dir`로 원본 소스 폴더를 알려주세요. import한 파일이 다른 폴더에 있으면 옵션을 반복합니다.

```bash
out/dumletc -d -I test/test_import -o out/import.vm test/import_04.dum
out/ddb --source-dir test --source-dir test/test_import out/import.vm
```

```powershell
.\x64Debug\dl.exe -d -I test\test_import test\import_04.dum -o x64Debug\import
.\x64Debug\ddb.exe --source-dir test --source-dir test\test_import x64Debug\import.vm
```

디버거에서 다음 순서로 실행하면 `hello.dum`의 5행에 `=>`가 표시됩니다. 호출한 파일의 7행을 살펴본 뒤에도 `c`는 멈춘 위치에서 실행을 재개해 `hello100`을 출력합니다.

```text
b hello.dum 5
r
l
list import_04.dum:7
c
exit
```

| 명령 | 동작 |
|---|---|
| `list` 또는 `l` | 현재 행 주변 최대 10줄을 표시합니다. 반복하면 다음 페이지로 이동하고 새로 멈추면 현재 행으로 돌아옵니다. |
| `list 20` | 현재 중단된 소스 파일의 20행 주변을 표시합니다. |
| `list hello.dum:5` | 실행 전에도 디버그 정보에 등록된 파일을 조회할 수 있습니다. 공백이 있는 파일명은 `l "my file.dum:5"`처럼 입력하세요. |

상대 경로는 ddb를 실행한 폴더 기준입니다. 지정한 폴더에서 찾지 못하면 VM 파일이 있는 폴더와 현재 작업 폴더를 검색합니다. 후보가 여러 개면 원하는 파일이 있는 폴더 하나만 `--source-dir`로 지정해 다시 실행하세요. 원본이 없어도 디버깅은 계속할 수 있습니다. 디스크의 현재 내용을 표시하므로 소스를 수정했다면 다시 컴파일해 줄 번호를 맞추세요.

### 외부 루프에서 반복 실행

호스트가 같은 VM에서 `main()`을 여러 번 실행한다면 `dl.exe -c`를 사용해 전역 변수 초기화를 첫 실행에만 수행할 수 있습니다. 컴파일러를 직접 호출할 때는 `-init_once`를 사용합니다. 새 프로세스를 시작하면 VM 상태도 새로 만들어집니다.

`dvm.exe -t`는 같은 VM에서 두 번 실행합니다. [전역 초기화 예제](test/global_var_03.dum)의 생성자 출력은 `hello99` 한 번입니다. 실행 과정을 자세히 보려면 `-v`를 추가하세요.

```powershell
.\x64Debug\dl.exe -c test\global_var_03.dum -o x64Debug\once
.\x64Debug\dvm.exe -t x64Debug\once.vm
```

## 테스트

### Linux 전체 검사

GCC와 Python 3.9 이상이 있는 환경에서 저장소 루트에서 실행합니다. RapidJSON이 시스템 경로에 없으면 make 명령에 `RAPIDJSON_INCLUDE=/path/to/include`를 추가하세요.

```bash
make -j2 test-linux
python3 run_single_test.py out class_04.dum
python3 run_test.py out --output-dir out/regression --jobs 4
```

`test-linux`는 독립형 실행, ASan·UBSan 내장 검사, 중복·간접 import의 의존성 순서, 언어 예제, 문법과 프런트엔드, 백엔드·리플렉션·문자열·표준 라이브러리의 전체 모드를 검사합니다. `out/ddb`의 중단점 설정·해제, 호출 스택, 변수 출력, 단계 실행, 재개와 입력 종료도 검사합니다. 실제 `out/dl`로 옵션 전달과 결과 파일을 검증하고 [ARC 힙 검사](test/backend/arc/README.md)에서 72개 예제를 9가지 모드로 실행합니다. `out/arc-probe`로 게스트 객체의 미해제와 잘못된 할당·해제를 검사합니다.

언어 예제는 실패 예외 목록 없이 판정합니다. `make test-linux`와 `run_test.py`는 같은 판정 기준을 사용합니다. 위 명령으로 실행하면 실패 목록은 `out/regression/test_log.txt`에 저장됩니다.

### Windows 전체 검사

저장소 루트에서 Python 3.9 이상으로 실행합니다. 별도 패키지는 필요하지 않습니다.

```powershell
python run_single_test.py x64Debug class_04.dum
python run_test.py x64Debug --output-dir test\tmp\comparison --jobs 4
python test\grammar\run.py x64Debug\dumlet.exe
python test\frontend\lexer_test.py x64Debug\dumlet.exe
python test\frontend\parser_test.py x64Debug\dumlet.exe
python test\frontend\execution_test.py x64Debug\dumlet.exe
python test\frontend\driver_test.py x64Debug\dumlet.exe
```

[문법 검사](test/grammar/README.md)는 [공식 문법](docs/2026-12-12_Dumlet_문법_completed.md)의 구문 규칙 122개와 어휘 규칙 149개를 대조합니다. 정상 입력의 토큰·AST, 잘못된 입력의 진단, 실행 가능한 예제의 VM 출력을 검사합니다. 문법 문서에 추가된 규칙에 대응하는 사례가 없으면 실패합니다.

전체 회귀 검사는 `test` 바로 아래의 `.dum` 파일을 실행합니다. 실패한 테스트가 있으면 종료 코드 1을 반환합니다. 기본 산출물 폴더는 `test/tmp`이고 실패 목록은 루트의 `test_log.txt`에 기록합니다. `--output-dir`을 지정하면 해당 폴더에 두 결과를 모두 저장합니다.

159개 예제 중 157개는 실행 출력과 기대값을 대조합니다. [error_03](test/error_03.dum)과 [return_01](test/return_01.dum)은 구문 분석 성공 후 `// EXPECT_ERROR_HERE` 행에서 `// EXPECT_REJECT: semantic; ...`에 명시한 진단이 발생해야 합니다. 정상적인 컴파일 거부(종료 코드 1)와 결과 파일 미생성도 확인합니다. 기대값 누락은 [테스트 도구 자체 검사](test/backend/runner_test.py)에서 따로 검증합니다.

[ARC·SSA 회귀 검사 기록](docs/2026-12-12_Dumlet_ARC와_SSA_기반_백엔드_최적화_개발계획_completed.md#회귀-검사-내역)은 정비 전 결과입니다. [백엔드 검사](test/backend/README.md)와 [ARC 검사](test/backend/arc/README.md)는 Windows에서 별도로 실행합니다.

서로 다른 빌드의 토큰과 AST를 비교할 때는 두 실행 파일 모두 덤프 옵션을 지원해야 합니다. 첫 번째 빌드로 `python test/frontend/snapshots.py x64Debug/dumlet.exe test/tmp/before`를 실행하고, 다음 빌드로 출력 경로를 바꾸고 `--reference test/tmp/before`를 추가합니다. 차이가 있는 파일은 종료 코드와 함께 보고합니다.

### 테스트 파일 작성

`test` 바로 아래에 `.dum` 파일을 만들고 주석의 `>>>`와 `<<<` 사이에 예상 출력을 적습니다. 드라이버 옵션은 `@>> ... @<<`, VM 옵션은 `>>@ ... <<@` 사이에 씁니다. 예를 들어 [refcnt_08.dum](test/refcnt_08.dum)의 설정은 다음과 같습니다.

```text
/* @>> -r -I test\lib @<< */
/* >>@ -r <<@ */
/* >>>01234<<< */
```

문제를 보고할 때는 재현할 수 있는 스크립트와 빌드 구성, 실행 명령, 예상 결과와 실제 결과를 함께 남겨 주세요.

## 외부 함수 연동

가상머신은 함수 이름으로 FFI 슬롯을 찾습니다. 내장 함수는 [dvm_ffi.c](dvm/dvm_ffi.c)에, 외부 엔진 예제는 [dvm_external_ffi.c](dvm_ffi/dvm_external_ffi.c)에 등록합니다.

예를 들어 슬롯 32에 등록한 함수는 다음과 같습니다.

```c
dvm_ext_func_map[32] = "dumlet_scene_create";
ffi_converter_ptrs[32] = cv_dumlet_scene_create;
```

스크립트 쪽에서는 [ffi.dum](test/lib/ffi.dum)에 같은 이름으로 함수를 선언합니다. 호스트 프로그램은 [dvm_external_ffi.h](dvm_ffi/include/dvm_external_ffi.h)의 `set_ffi`를 통해 같은 슬롯에 실제 함수 포인터를 연결합니다. 슬롯 34의 `dumlet_image_create` 변환기는 등록된 함수를 호출하며 미등록 시 0을 반환합니다. [C 호스트 예제](test/backend/acceptance/host/host.c)는 두 VM에서 각각 스크립트를 두 번 호출합니다. 나머지 주석 처리된 엔진 호출은 각 변환기에 연결해야 합니다.

[DVM 호출 규약](dumlet/backend/dvm/Machine.cpp)에 따라 정수와 참조는 EDI, ESI, EDX, ECX, R8, R9 순서로, 실수는 XMM0부터 XMM7까지 전달합니다. 두 종류의 레지스터는 따로 셉니다. 각 한도를 넘은 인자는 호출자가 ESP부터 4바이트씩 스택에 놓습니다. 정수와 참조는 EAX로, 실수는 XMM0으로 반환합니다.
