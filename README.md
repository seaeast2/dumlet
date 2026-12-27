# Dumlet

Dumlet은 C++과 Java 문법을 바탕으로 만든 스크립트 언어입니다. C++17로 작성한 컴파일러가 `.dum` 소스를 기본적으로 DVM 바이트코드로 변환합니다. Native C, WebAssembly와 Vulkan용 SPIR-V도 지원합니다.

## 문서 안내

| 하려는 일 | 먼저 읽을 문서 |
| --- | --- |
| Dumlet으로 코드 작성 | [LANGUAGE.md](LANGUAGE.md)에서 타입, 함수, 배열, 클래스, 비동기 실행과 메모리 관리 확인 |
| 정확한 구문과 우선순위 확인 | [GRAMMAR.md](GRAMMAR.md)의 EBNF와 문맥별 제약, 같은 규칙을 ANTLR 4로 읽는 [dumlet.g4](dumlet.g4) |
| 모듈과 함수 선택 | [STDLIB.md](STDLIB.md)에서 `import`, 검색 경로, API와 객체 수명 확인 |
| 동작하는 코드 찾기 | [EXAMPLES.md](EXAMPLES.md)에서 실행 명령, 기대 출력과 오류 예제 확인 |
| 컴파일러 빌드, 디버깅, 호스트 연동 | [빌드와 실행 안내](docs/2026-12-24_Dumlet_빌드와_실행_안내_completed.md) |
| AI와 작업 | [AGENTS.md](AGENTS.md)에서 참고 문서와 코드 검증 순서 확인 |

## 첫 프로그램

`hello.dum`으로 저장하세요. DVM이 제공하는 `printf`는 호출하려는 인자에 맞게 선언합니다. 아래 프로그램은 `Hello, Dumlet! 42`를 출력합니다.

<!-- dumlet {"output":"Hello, Dumlet! 42"} -->
```dum
void printf(string format, int value);

int main() {
    printf("Hello, Dumlet! %d", 6 * 7);
    return 0;
}
```

## 빌드와 실행

저장소 루트에서 실행합니다. 소스를 저장하지 않고 시작하려면 명령의 `hello.dum`을 [test/arr_01.dum](test/arr_01.dum)으로 바꾸세요. 배열 예제의 출력은 `100`입니다.

### Linux와 WSL2

```bash
sudo apt install build-essential rapidjson-dev
make -j2 test
out/dumletc --verify-ir -o out/hello.vm hello.dum
out/dvm out/hello.vm
```

RapidJSON을 직접 설치했다면 `make` 명령에 `RAPIDJSON_INCLUDE=/path/to/rapidjson/include`를 추가하세요. [드라이버](ddriver/README.md)를 사용할 때는 `out/dl --verify-ir -o out/hello hello.dum`처럼 출력 이름을 씁니다. 드라이버가 `.vm`을 붙입니다.

### Windows

Visual Studio 2022에서 C++ 데스크톱 개발 도구와 Windows SDK를 설치하고 Developer PowerShell에서 실행합니다. RapidJSON 헤더 경로를 환경에 맞게 바꾸세요.

```powershell
msbuild dumlet.sln /m /p:Configuration=Debug /p:Platform=x64 /p:PlatformToolset=v143 /p:RapidJsonIncludeDir=C:\rapidjson\include
.\x64Debug\dumlet.exe --verify-ir -o x64Debug\hello.vm hello.dum
.\x64Debug\dvm.exe x64Debug\hello.vm
```

## 다음 단계

- 기존 `.vm`을 Linux에서 가속하려면 [경량 JIT 실행과 검증](test/lightjit/README.md)을 참고하세요. 기본 DVM은 그대로 사용할 수 있습니다.
- [프로그램 시작점과 함수](LANGUAGE.md#프로그램-시작점과-출력)부터 읽고 [배열과 제어 흐름](EXAMPLES.md#배열과-제어-흐름), [컬렉션](STDLIB.md#컬렉션과-객체-수명), [비동기 작업](EXAMPLES.md#비동기-작업)을 실행해 보세요.
- [대상별 지원 범위](LANGUAGE.md#기능-지원-현황)와 [Native C, JIT, Wasm, SPIR-V 실행 예제](EXAMPLES.md#다른-백엔드에서-실행하기)를 확인하세요. GPU 예제로는 [Tidal Halo](samples/spirv/README.md)가 있습니다.
- [DVM 내장](embed/README.md), [Native C 호스트 연동](docs/2026-12-24_Dumlet_빌드와_실행_안내_completed.md#native-c-실행과-호스트-연동), [LLVM JIT 빌드](jit/BUILD.md), [디버거 사용법](docs/2026-12-24_Dumlet_빌드와_실행_안내_completed.md#디버깅과-반복-실행)을 참고하세요.
- [Native C 성능 비교](docs/2026-12-24_Dumlet_Native_C_DVM_성능_비교.html)와 [JIT 성능 비교](docs/2026-12-24_Dumlet_JIT_백엔드_성능_비교.html)는 로컬 브라우저로 열 수 있습니다.

## 테스트

Python 3.9 이상이 필요합니다. 각 명령은 독립적으로 실행할 수 있습니다.

| 명령 | 검사 범위 |
| --- | --- |
| `make test-docs` | [EBNF와 ANTLR 4 문법의 동기화](test/grammar/README.md#antlr-4-문법-동기화), 실제 소스 대조, 문서 예제의 출력과 오류 진단 |
| `make test-nested` | [중첩 문법 프로그램 512개](test/nested/README.md)를 두 DVM 설정에서 검사 |
| `make test-linux` | [Linux 회귀 검사](docs/2026-12-24_Dumlet_빌드와_실행_안내_completed.md#linux-전체-검사)와 호스트 연동 |
| `python test/grammar/run.py x64Debug/dumlet.exe` | Windows 문법 검사 |
| `python test/grammar/docs.py --bin x64Debug` | Windows 문서 예제와 실제 소스 대조 |

[Windows 전체 검사](docs/2026-12-24_Dumlet_빌드와_실행_안내_completed.md#windows-전체-검사)와 [테스트 파일 작성법](docs/2026-12-24_Dumlet_빌드와_실행_안내_completed.md#테스트-파일-작성)도 참고하세요.
