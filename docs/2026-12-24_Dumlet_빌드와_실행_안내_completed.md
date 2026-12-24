# Dumlet 빌드와 실행 안내

[시작하기](../README.md) · [언어 사용법](../LANGUAGE.md) · [문법](../GRAMMAR.md) · [실행 예제](../EXAMPLES.md)

명령은 저장소 루트에서 실행합니다. 문서가 있는 `docs/`에서 시작한다면 먼저 상위 디렉터리로 이동하세요.

- [Linux와 WSL2](#linux와-wsl2) · [Windows](#windows) · [빌드 산출물](#빌드-산출물)
- [JIT](#같은-vm에서-반복-실행하는-jit) · [Native C 실행과 호스트 연동](#native-c-실행과-호스트-연동)
- [백엔드 선택과 진단](#백엔드-선택과-진단) · [구문 분석](#구문-분석)
- [디버깅과 반복 실행](#디버깅과-반복-실행) · [테스트](#테스트) · [외부 함수 연동](#외부-함수-연동)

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

Linux 빌드는 [드라이버](../ddriver/README.md) `dl`과 `dumletc`, `dvm`, `ddb`를 제공합니다. `out/dl`은 같은 폴더의 `dumletc`를 호출하고 출력 이름에 `.vm`을 붙입니다. 호스트에 DVM을 포함할 때는 `VM`에 이 저장소 경로를 지정하고 `vm.mk`의 `DVM_SRC`와 `DVM_FLAGS`를 사용합니다. Linux용 할당기는 단일 스레드 실행을 전제로 하며 외부 함수는 정적으로 링크합니다. Windows용 도구는 아래 Visual Studio 빌드를 사용합니다.

### Linux 내장 DVM과 의존성 기록

호스트 Makefile에서 `VM`을 Dumlet 저장소 경로로 설정하고 `$(VM)/vm.mk`, `$(VM)/embed/build.mk` 순서로 포함합니다. `$(EMBED_SRC)`를 `$(EMBED_FLAGS)`로 별도 디렉터리에 C 오브젝트로 컴파일하고 호스트에 `-lm`과 함께 링크합니다. 독립형과 같은 명령어 실행 루프를 사용합니다.

```bash
make -f embed/test.mk test
out/dumletc --verify-ir -d -I test/test_import --depfile out/import.deps -o out/import.vm test/import_04.dum
out/dvm out/import.vm
tr '\000' '\n' < out/import.deps
```

첫 명령은 ASan과 UBSan으로 내장 API를 검사합니다. 필요하면 위와 같은 `RAPIDJSON_INCLUDE`를 지정하세요. 선택 옵션 `--depfile`은 입력 파일과 직접·간접 import 파일의 경로를 파싱 순서대로 기록합니다. 마지막 경로까지 각각 NUL 바이트로 끝납니다. `-d`는 디버그 정보를 추가합니다.

[내장 C API 사용법](../embed/README.md)에 따라 신뢰하는 컴파일러 출력만 로드하세요. 단일 스레드에서 호출하고 콜백을 포함해 실행 중에 VM에 재진입하지 마세요. `dvm_resume`은 명령어 수와 호출 스레드의 CPU 시간을 제한합니다. 호스트 콜백은 VM이 중간에 멈출 수 없으므로 실행 시간을 자체적으로 제한해야 합니다.

### Windows

1. Visual Studio에서 C++ 데스크톱 개발 도구와 Windows 10 SDK를 준비합니다. 기본 도구 집합은 VS 2019의 v142입니다.
2. `RapidJsonIncludeDir` 환경 변수에 RapidJSON의 `include` 경로를 지정합니다. 컴파일러가 이미 `rapidjson/document.h`를 찾을 수 있다면 이 단계를 생략합니다.
3. [dumlet.sln](../dumlet.sln)을 열어 Debug와 x64를 선택하고 솔루션을 빌드합니다.

VS 2022의 Developer PowerShell에서 v143으로 빌드하려면 아래처럼 실행합니다. `RapidJsonIncludeDir`에는 `rapidjson` 폴더의 상위 경로를 지정합니다.

```powershell
msbuild dumlet.sln /m /p:Configuration=Debug /p:Platform=x64 /p:PlatformToolset=v143 /p:RapidJsonIncludeDir=C:\rapidjson\include
```

저장소 루트에서 다음 예제를 실행하면 `100`이 출력됩니다.

```powershell
.\x64Debug\dl.exe test\arr_01.dum -o x64Debug\out
.\x64Debug\dvm.exe x64Debug\out.vm
```

공식 소스 확장자는 **`.dum`**입니다. `import hello;`는 [hello.dum](../test/test_import/hello.dum)을 찾습니다. `import`는 파일의 다른 선언보다 먼저 쓰고, 모듈 검색 경로가 여러 개라면 `-I`를 반복하세요.

```powershell
.\x64Debug\dl.exe -I test\test_import test\import_04.dum -o x64Debug\imported
.\x64Debug\dvm.exe x64Debug\imported.vm  # hello100
```

### 빌드 산출물

| 파일 | 역할 |
| --- | --- |
| `dl.exe` | [컴파일러 드라이버](../ddriver/README.md). 입력과 옵션을 정리해 컴파일러를 한 번 실행합니다. |
| `dumlet.exe` | 스크립트에서 직접 DVM 실행 코드(`.vm`)를 생성합니다. |
| `dvm.exe` | 가상머신에서 실행 코드를 실행합니다. |
| `dvm_ffi.dll` | 가상머신과 외부 함수를 연결합니다. |
| `ddb.exe` | 디버그 정보가 포함된 스크립트를 디버깅합니다. |

## Dumlet Standard Library 1.0

모듈별 검색 경로와 API는 [표준 라이브러리](../STDLIB.md)에 정리했습니다.

기본 타입 `string`은 별도 모듈 없이 `"HP " + 75`, `message += "!"`와 내용 비교를 지원합니다. [문자열 사용법](stdlib/2026-12-16_문자열_사용법_completed.md)에서 UTF-8 인덱싱과 반복 연결용 `StringBuilder`, `Split`, `Format` 예제를 확인하세요.

[표준 라이브러리](stdlib/2026-12-16_Dumlet_표준_라이브러리_1.0_사용_안내_completed.md)는 리스트, 스택, 큐, 쌍, 게임 수학, 정렬과 검색을 Dumlet 소스 모듈로 제공합니다. 다음 [첫 예제](../test/stdlib/collections/list_intro.dum)는 `3 10 30`을 출력합니다.

```powershell
.\x64Debug\dl.exe -I stdlib/collections test/stdlib/collections/list_intro.dum -o list_demo
.\x64Debug\dvm.exe list_demo.vm
```

배포본은 `-I script/stdlib`을 지정합니다. 기존 엔진 프로젝트는 [이전 안내](stdlib/2026-12-16_기존_엔진_프로젝트_이전_completed.md)에서 모듈 검색 순서와 객체 소유권을 확인하세요.

## 같은 VM에서 반복 실행하는 JIT

Linux x86-64에서 LLVM 21 개발 패키지를 설치하면 JIT 실행기를 별도로 빌드할 수 있습니다. 기본 `make`와 기존 DVM에는 LLVM이 필요하지 않습니다. 아래 예제는 같은 프로그램을 세 번 실행하고 정답과 기계어 진입 횟수를 JSON으로 출력합니다.

```bash
make -j4 jit LLVM_CONFIG=llvm-config-21
out/dumlet-jit --jit=auto --repeat=3 --jit-stats=- test/backend/perf/integer.dum
make -j4 test-jit LLVM_CONFIG=llvm-config-21
```

세 번 모두 `answer`는 `15354269`입니다. 첫 실행에서 DVM이 반복 횟수를 관찰하고, 두 번째 실행에서 `calc`를 컴파일합니다. 세 번째 실행은 같은 코드를 재사용하므로 `runs`의 `hits`가 차례로 `0, 1, 1`입니다. 프로세스를 종료하거나 새 소스를 로드하면 기계어도 회수됩니다.

신뢰하는 로컬 `.dum` 소스만 사용하세요. 현재 O2·linear의 정수 인자 한 개와 정수 반환값을 갖는 직접 호출 중 검증된 계산 함수를 가속합니다. 비동기 프로그램과 ARC, 디버그 실행은 DVM이 처리합니다. 한 번 실행하는 작업에서는 초기화와 컴파일 비용을 함께 고려하세요.

[빌드 안내](../jit/BUILD.md) · [호스트 API](../jit/include/dumlet_jit.h) · [실행 모드와 재현 방법](../test/jit/README.md) · [구현 기록](2026-12-24_Dumlet_JIT_개발계획_completed.md) · [백엔드 성능 비교 보고서](2026-12-24_Dumlet_JIT_백엔드_성능_비교.html)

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

운영체제 종료 코드에는 32비트 계산값 전체가 보존되지 않을 수 있습니다. 배열 예제의 반환값 `12822969`를 확인하려면 [공개 API](../dvm/native/dumlet_program.h)와 [C++ 호스트](../test/native/result.cpp)를 사용하세요. 생성 C는 C11로 컴파일해 연결합니다. [C 호스트](../dvm/native/cli.c)에도 생성, 출력, 오류 확인과 정리의 예가 있습니다.

```bash
out/dumletc --backend=native-c --opt=2 --verify-ir --dump-ir=out/array-ir \
    -o out/array.c test/backend/perf/array.dum
cc -std=c11 -O2 -ffp-contract=off -Idvm -c out/array.c -o out/array.o
c++ -std=c++17 -Idvm test/native/result.cpp out/array.o -o out/array-host
out/array-host
```

- `dn_create`와 `dn_run`은 성공 시 1, 오류 시 -1을 반환합니다. 정상 실행에서만 결과를 씁니다. 실행 오류는 `dn_last_error`로 복사한 뒤 인스턴스를 파괴하세요. `dn_run`을 반복하면 전역 상태가 유지됩니다. 동적 초기화를 한 번만 실행하려면 `-init_once` 또는 드라이버의 `-c`를 사용하세요.
- 같은 프로그램의 여러 인스턴스를 한 스레드에서 교대로 실행할 수 있습니다. 기본 한도는 run 또는 tick당 기본 블록 100만 개, 호출 깊이 512, 논리 프레임 1 MiB, 동적 메모리 16 MiB입니다. 큰 프레임은 힙에 둡니다. 문자열에는 별도 1 MiB 상한이 있습니다. 동적 메모리 주소는 인스턴스별 32비트 오프셋입니다. 오래 실행하며 가상 주소를 소진하면 오류가 발생합니다.
- 비동기 `async Task main()`은 생성 C와 `dvm/dvm_task.c`를 함께 링크합니다. [기존 호스트](../test/async/native/host.c)를 사용하거나 생성 C를 `-DDUMLET_NATIVE_CONTEXT_ONLY`로 빌드하고 `dn_tick`에 프레임 번호와 밀리초를 공급하세요. 0은 대기, 1은 완료, -1은 오류입니다. 요청·이벤트는 `dn_request`와 `dn_post_event`를 사용합니다. 작업 결과의 객체 수명 관리는 `-r -I test/lib`와 `import refcnt`가 필요합니다.
- 외부 함수는 `--native-allow=함수명`으로 명시하고 `dn_config.bindings`에 이름·원형·콜백을 등록합니다. [바인딩 예제](../test/native/bindings.c)처럼 문자열과 정수 배열은 호출 동안만 읽을 수 있습니다. DVM 전용 중단 호출 `dvm_resume`, 임의의 VM 주소와 네이티브 명령 단위의 ddb 디버깅은 지원하지 않습니다.
- `native-input.txt`에는 SSA 제거 뒤의 IR이, `native-layout.txt`에는 진입점·슬롯·외부 심벌과 위치 정보가 있습니다. O2에서 `--disable-pass=native-index`로 배열 접근 결합을, `--disable-pass=native-frame`으로 재귀 호출의 프레임 인자 전달을 끌 수 있습니다.

`make test-native`로 호스트, 배열, 관리 객체, 진단과 배포 검사를 실행합니다. [구현 범위와 검증 기록](2026-12-24_Dumlet_Native_C_개발계획_completed.md)과 [성능 비교 보고서](2026-12-24_Dumlet_Native_C_DVM_성능_비교.html)에서 작업별 측정값과 제약을 확인하세요.

## 백엔드 선택과 진단

기본 설정은 `--opt=0 --regalloc=stack`입니다. `dl.exe`에는 `-o x64Debug\out`처럼 확장자를 뺀 이름을, `dumlet.exe`에는 `-o x64Debug\out.vm`처럼 전체 파일명을 지정합니다. 두 도구의 기본 대상은 `--backend=dvm`입니다. `--backend=native-c`, `--backend=wasm`, `--backend=spirv`도 선택할 수 있습니다. `dl`은 대상에 따라 `.vm`, `.c`, `.wasm`, `.spv`를 붙입니다. 컴파일에 실패하면 드라이버는 0이 아닌 값을 반환합니다. 기존 출력 파일이 남아 있을 수 있으므로 성공 여부를 먼저 확인하세요.

* `--ssa-roundtrip`은 O0에서 SSA 변환과 제거를 검사합니다. 디버그 옵션 `-d`와 함께 사용할 수 없습니다.
* `--opt=1`은 SSA 변환, 상수 전파, 분기·중복식·죽은 코드 정리를 수행합니다.
* `--opt=2`는 지배 관계를 이용한 공통식 제거, 지역 메모리 접근 정리, 루프 불변식 이동과 기계 명령 정리를 추가합니다. [ARC·SSA 최적화](2026-12-12_Dumlet_ARC와_SSA_기반_백엔드_최적화_개발계획_completed.md)는 작은 스칼라 함수 인라이닝, 비소유 포인터 승격, Memory SSA 기반 중복 읽기 제거, 자동 참조 증감 제거, 제한적인 객체 스택 할당과 정수 루프 완전 전개를 수행합니다.
* O2에서 `--disable-pass=ssa-opt`로 공통 SSA 확장을 끌 수 있습니다. `--disable-pass=inline`처럼 `ptr-ssa`, `inline`, `memory-ssa`, `load-cse`, `arc-opt`, `stack-objects`, `unroll`을 개별 지정할 수도 있습니다. 여러 개를 끄려면 옵션을 반복하세요. `memory-ssa`를 끄면 이를 사용하는 읽기·ARC·스택 변환도 건너뜁니다. 부분 전개 실험에는 `--unroll-factor=2` 또는 `--unroll-factor=4`를 사용합니다.
* DVM 배포용으로는 `--opt=2 --regalloc=linear`를 권장합니다. O2에서 직접 분기(`dvm-branch`), 복사 정리(`dvm-move`), 선형 스캔 후 레지스터 재사용(`dvm-regalloc`), 호출 인자와 반환값의 복사 절감(`dvm-call`)을 적용합니다. `--disable-pass=dvm-call`처럼 하나씩 끌 수 있습니다. 이 네 옵션은 DVM O2 전용이며 `ssa-opt`와 독립적으로 동작합니다.
* `--regalloc=linear`로 선형 스캔 할당을 켭니다. `-d`는 `--opt=0 --regalloc=stack`에서만 동작합니다.
* `--verify-ir`는 패스별 검증을 켭니다. `--dump-ir`에 매번 새 폴더를 지정하면 소스 위치가 포함된 IR, 각 변환 결과, 기계 명령과 할당 위치를 대조할 수 있습니다.
* `stats.txt`에서 패스별 후보·적용·거부 건수와 명령·블록 증감을, `timings.txt`에서 소요 시간(ms)을 확인합니다. O2의 `memory-ssa.txt`에는 읽기 최적화 직전 각 메모리 사용·정의와 합류 지점이 기록됩니다.
* DVM의 `machine.txt`에서 비교와 분기가 결합된 `compare-branch`와 실제 VM 명령을, `allocated.txt`에서 함수별 패스 적용·거절 사유와 스필 통계를 확인합니다. [성능 측정 방법](../test/backend/perf/README.md)과 [최적화 결과](2026-12-24_Dumlet_DVM_성능_최적화_개발계획_completed.md)에 비교 조건과 한계를 정리했습니다.

```powershell
.\x64Debug\dl.exe --opt=1 --regalloc=linear --verify-ir --dump-ir=test\tmp\ir1 test\arr_01.dum -o x64Debug\arr
.\x64Debug\dvm.exe x64Debug\arr.vm
.\x64Debug\dl.exe --opt=0 --regalloc=stack test\arr_01.dum -o x64Debug\reference
.\x64Debug\dvm.exe x64Debug\reference.vm
```

결과가 다르면 두 실행의 명령, 소스와 덤프를 함께 보관합니다. [검사 실행 방법](../test/backend/README.md)과 [전환 검증 기록](../test/backend/results.md)에서 비교 대상과 기존 실패를 확인할 수 있습니다.

배포 파일을 확인하려면 네 가지 구성을 빌드하고 `.\copy_to_engine.bat test\tmp\package`처럼 **빈 준비 폴더**를 지정합니다. 인자를 생략하면 기존 엔진 경로에 직접 복사합니다. [배포 검사](../test/backend/cutover.py)는 별도 임시 폴더에서 도구 목록과 DLL 의존성, 산술 스크립트의 실행 결과를 확인합니다.

## 구문 분석

[Dumlet 문법](../GRAMMAR.md)에 정의된 구문을 C++17 렉서와 재귀 하향 파서가 읽고 바로 AST를 만듭니다. [dumlet.g4](../dumlet.g4)에서 같은 EBNF를 ANTLR 4 표기로 볼 수 있습니다. 일반 빌드와 실행에는 Java가 필요하지 않습니다. [ANTLR 파서를 생성해 대조할 때](../test/grammar/README.md#antlr-4-문법-동기화)만 JDK와 ANTLR 도구를 사용합니다.

```powershell
.\x64Debug\dumlet.exe --dump-tokens test\arr_01.dum
.\x64Debug\dumlet.exe --parse-only -I test\test_import test\import_04.dum
.\x64Debug\dumlet.exe --dump-ast test\closure_05.dum
```

`--dump-tokens`는 한 파일의 토큰 배열을 JSON으로 출력합니다. `--parse-only`는 여러 입력과 import를 검사하며 `main` 함수나 출력 파일을 요구하지 않습니다. `--dump-ast`는 제네릭을 인스턴스화하기 전의 AST를 JSON으로 출력합니다. 파일 위치는 1부터 시작하는 행과 0부터 시작하는 열로 표시합니다.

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

디버거에서 아래 명령을 한 줄씩 입력합니다. `r`로 실행하면 [arr_01.dum](../test/arr_01.dum)의 10번째 줄에서 멈춥니다. `c`로 계속 실행하면 `100`이 출력됩니다.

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

`dvm.exe -t`는 같은 VM에서 두 번 실행합니다. [전역 초기화 예제](../test/global_var_03.dum)의 생성자 출력은 `hello99` 한 번입니다. 실행 과정을 자세히 보려면 `-v`를 추가하세요.

```powershell
.\x64Debug\dl.exe -c test\global_var_03.dum -o x64Debug\once
.\x64Debug\dvm.exe -t x64Debug\once.vm
```

## 테스트

### 문법과 문서 검사

`make test-docs`는 [EBNF](../GRAMMAR.md)와 [dumlet.g4](../dumlet.g4)의 동기화를 확인하고 실제 토큰열을 EBNF와 대조합니다. 안내서의 Dumlet 예제도 컴파일해 출력 또는 진단을 확인합니다. [검사 범위와 예제 작성 방법](../test/grammar/README.md)을 참고하세요.

### 문법 조합 검사

`make test-nested`는 중첩 제어 흐름, 배열과 재귀, 객체와 클로저, 비동기 작업, 오류 진단을 다루는 프로그램 512개를 DVM의 두 설정에서 검사합니다. `make test-nested-all`은 JIT·Native C·Wasm도 각자 지원하는 사례로 검사합니다. [사례별 재현 방법과 Vulkan 검사](../test/nested/README.md)에서 특정 프로그램을 골라 실행하거나 생성된 소스와 정답을 확인할 수 있습니다.

### Linux 전체 검사

GCC와 Python 3.9 이상이 있는 환경에서 저장소 루트에서 실행합니다. RapidJSON이 시스템 경로에 없으면 make 명령에 `RAPIDJSON_INCLUDE=/path/to/include`를 추가하세요.

```bash
make -j2 test-linux
python3 run_single_test.py out class_04.dum
python3 run_test.py out --output-dir out/regression --jobs 4
```

`test-linux`는 독립형 실행, ASan·UBSan 내장 검사, 중복·간접 import의 의존성 순서, 언어 예제, 문법과 프런트엔드, 백엔드·리플렉션·문자열·표준 라이브러리의 전체 모드를 검사합니다. `out/ddb`의 중단점 설정·해제, 호출 스택, 변수 출력, 단계 실행, 재개와 입력 종료도 검사합니다. 실제 `out/dl`로 옵션 전달과 결과 파일을 검증하고 [ARC 힙 검사](../test/backend/arc/README.md)에서 72개 예제를 9가지 모드로 실행합니다. `out/arc-probe`로 게스트 객체의 미해제와 잘못된 할당·해제를 검사합니다.

언어 예제는 실패 예외 목록 없이 판정합니다. `make test-linux`와 `run_test.py`는 같은 판정 기준을 사용합니다. 위 명령으로 실행하면 실패 목록은 `out/regression/test_log.txt`에 저장됩니다.

### Windows 전체 검사

저장소 루트에서 Python 3.9 이상으로 실행합니다. 별도 패키지는 필요하지 않습니다.

```powershell
python run_single_test.py x64Debug class_04.dum
python run_test.py x64Debug --output-dir test\tmp\comparison --jobs 4
python test\grammar\run.py x64Debug\dumlet.exe
python test\grammar\docs.py --bin x64Debug
python test\frontend\lexer_test.py x64Debug\dumlet.exe
python test\frontend\parser_test.py x64Debug\dumlet.exe
python test\frontend\execution_test.py x64Debug\dumlet.exe
python test\frontend\driver_test.py x64Debug\dumlet.exe
```

[문법 검사](../test/grammar/README.md)는 [공식 문법](../GRAMMAR.md)의 구문과 어휘 규칙을 대조합니다. 정상 입력의 토큰·AST, 잘못된 입력의 진단, 실행 가능한 예제의 VM 출력을 검사합니다. 문법 문서에 추가된 규칙에 대응하는 사례가 없으면 실패합니다.

전체 회귀 검사는 `test` 바로 아래의 `.dum` 파일을 실행합니다. 실패한 테스트가 있으면 종료 코드 1을 반환합니다. 기본 산출물 폴더는 `test/tmp`이고 실패 목록은 루트의 `test_log.txt`에 기록합니다. `--output-dir`을 지정하면 해당 폴더에 두 결과를 모두 저장합니다.

159개 예제 중 157개는 실행 출력과 기대값을 대조합니다. [error_03](../test/error_03.dum)과 [return_01](../test/return_01.dum)은 구문 분석 성공 후 `// EXPECT_ERROR_HERE` 행에서 `// EXPECT_REJECT: semantic; ...`에 명시한 진단이 발생해야 합니다. 정상적인 컴파일 거부(종료 코드 1)와 결과 파일 미생성도 확인합니다. 기대값 누락은 [테스트 도구 자체 검사](../test/backend/runner_test.py)에서 따로 검증합니다.

[ARC·SSA 회귀 검사 기록](2026-12-12_Dumlet_ARC와_SSA_기반_백엔드_최적화_개발계획_completed.md#회귀-검사-내역)은 정비 전 결과입니다. [백엔드 검사](../test/backend/README.md)와 [ARC 검사](../test/backend/arc/README.md)는 Windows에서 별도로 실행합니다.

서로 다른 빌드의 토큰과 AST를 비교할 때는 두 실행 파일 모두 덤프 옵션을 지원해야 합니다. 첫 번째 빌드로 `python test/frontend/snapshots.py x64Debug/dumlet.exe test/tmp/before`를 실행하고, 다음 빌드로 출력 경로를 바꾸고 `--reference test/tmp/before`를 추가합니다. 차이가 있는 파일은 종료 코드와 함께 보고합니다.

### 테스트 파일 작성

`test` 바로 아래에 `.dum` 파일을 만들고 주석의 `>>>`와 `<<<` 사이에 예상 출력을 적습니다. 드라이버 옵션은 `@>> ... @<<`, VM 옵션은 `>>@ ... <<@` 사이에 씁니다. 예를 들어 [refcnt_08.dum](../test/refcnt_08.dum)의 설정은 다음과 같습니다.

```text
/* @>> -r -I test\lib @<< */
/* >>@ -r <<@ */
/* >>>01234<<< */
```

문제를 보고할 때는 재현할 수 있는 스크립트와 빌드 구성, 실행 명령, 예상 결과와 실제 결과를 함께 남겨 주세요.

## 외부 함수 연동

가상머신은 함수 이름으로 FFI 슬롯을 찾습니다. 내장 함수는 [dvm_ffi.c](../dvm/dvm_ffi.c)에, 외부 엔진 예제는 [dvm_external_ffi.c](../dvm_ffi/dvm_external_ffi.c)에 등록합니다.

예를 들어 슬롯 32에 등록한 함수는 다음과 같습니다.

```c
dvm_ext_func_map[32] = "dumlet_scene_create";
ffi_converter_ptrs[32] = cv_dumlet_scene_create;
```

스크립트 쪽에서는 [ffi.dum](../test/lib/ffi.dum)에 같은 이름으로 함수를 선언합니다. 호스트 프로그램은 [dvm_external_ffi.h](../dvm_ffi/include/dvm_external_ffi.h)의 `set_ffi`를 통해 같은 슬롯에 실제 함수 포인터를 연결합니다. 슬롯 34의 `dumlet_image_create` 변환기는 등록된 함수를 호출하며 미등록 시 0을 반환합니다. [C 호스트 예제](../test/backend/acceptance/host/host.c)는 두 VM에서 각각 스크립트를 두 번 호출합니다. 나머지 주석 처리된 엔진 호출은 각 변환기에 연결해야 합니다.

[DVM 호출 규약](../dumlet/backend/dvm/Machine.cpp)에 따라 정수와 참조는 EDI, ESI, EDX, ECX, R8, R9 순서로, 실수는 XMM0부터 XMM7까지 전달합니다. 두 종류의 레지스터는 따로 셉니다. 각 한도를 넘은 인자는 호출자가 ESP부터 4바이트씩 스택에 놓습니다. 정수와 참조는 EAX로, 실수는 XMM0으로 반환합니다.
