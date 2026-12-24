# Dumlet JIT 빌드와 검증

JIT 전용 CMake 프로젝트의 진입점은 `jit/CMakeLists.txt`다. 저장소 루트에서 명령을 실행한다. CMake는 의존성을 다운로드하지 않는다. 기존 DVM과 JIT용 DVM의 오브젝트 파일을 섞으면 호출 규약이 달라지므로 별도의 빌드 폴더를 사용한다.

## 준비

- x86-64 운영체제와 64비트 C11, C++17 컴파일러, CMake 3.21 이상을 준비한다. 아래 예제는 Ninja를 쓴다.
- `LLVM_DIR`은 LLVM 21.1 개발 패키지의 `LLVMConfig.cmake`가 들어 있는 폴더다. X86 코드 생성기, ORC JIT, JITLink, 최적화 패스의 헤더와 라이브러리가 필요하다. LLVM 빌드 트리의 `lib/cmake/llvm`도 사용할 수 있다.
- `RAPIDJSON_INCLUDE`는 `rapidjson/document.h`를 포함하는 폴더다. CI는 RapidJSON 1.1.0을 사용한다.

## Linux

```sh
cmake -S jit -B out/jit-cmake -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DLLVM_DIR="$(llvm-config-21 --cmakedir)" \
  -DRAPIDJSON_INCLUDE="$PWD/../rapidjson/include"
cmake --build out/jit-cmake --parallel 2
ctest --test-dir out/jit-cmake --output-on-failure --no-tests=error
out/jit-cmake/dumlet-jit --jit=auto --repeat=3 --jit-stats=- test/backend/perf/array.dum
```

공유 라이브러리로 배포된 LLVM은 실행 시에도 로더가 찾을 수 있어야 한다. Linux x86-64, GCC 15.2, LLVM 21.1.8, CMake 4.2.3의 Release 구성에서 CTest 8건을 확인했다.

## Windows x64

Visual Studio 2022의 **x64 Native Tools Command Prompt**에서 실행한다. 예제 경로를 설치 위치에 맞춘다. LLVM의 C++ 헤더, 라이브러리, MSVC 도구 집합, 런타임과 `_ITERATOR_DEBUG_LEVEL`을 Dumlet 구성에 맞춘다. 기본 MSVC 설정에서는 Release에 `/MD`, Debug에 `/MDd`가 필요하다.

```bat
cmake -S jit -B out/jit-msvc-release -G Ninja -DCMAKE_BUILD_TYPE=Release ^
  "-DLLVM_DIR=C:/deps/llvm-release/lib/cmake/llvm" ^
  "-DRAPIDJSON_INCLUDE=C:/deps/rapidjson/include"
cmake --build out/jit-msvc-release --parallel 2
ctest --test-dir out/jit-msvc-release --output-on-failure --no-tests=error
out\jit-msvc-release\dumlet-jit.exe --jit=auto --repeat=3 --jit-stats=- test/backend/perf/array.dum
```

Debug는 빌드 경로를 `out/jit-msvc-debug`, 빌드 형식을 `Debug`, LLVM 경로를 일치하는 Debug 패키지로 바꾼다.

[Windows 워크플로](../.github/workflows/jit.yml)는 GitHub Actions에서 **Dumlet JIT on Windows**를 수동 실행할 때만 작동한다. 각 작업이 LLVM 21.1.8 소스에서 필요한 X86 라이브러리를 빌드하고, 같은 구성으로 Dumlet을 빌드한 뒤 CTest를 실행한다. Debug와 Release의 로그는 각각 `jit-msvc-Debug`, `jit-msvc-Release` 아티팩트에서 확인할 수 있다. 로컬 개발 패키지가 있으면 위 CMake 명령만으로 검사할 수 있다.

Linux에서 다섯 샘플의 최적화 전후 LLVM IR을 Win64 COFF로 변환하고 외부 프로세스 심볼 없이 링크했다. 이 검사는 코드 생성과 링크만 검증한다. 실제 Windows의 MSVC 빌드, 호출 규약과 실행 메모리 권한은 해당 워크플로의 결과로 판단해야 한다. 현재 `/proc/self/status`에서 얻는 메모리 지표는 Windows에서 0으로 표시된다.

## 검사 기준과 산출물

- `orc-test`는 C 호스트에서 네이티브 함수를 호출하고 코드 페이지의 읽기·실행 권한 및 해제, 숫자 연산, 배열 정리와 강제 실패 경로를 검사한다.
- `vm-test`는 DVM과 네이티브 함수의 호출 경계 및 실패 시 상태를 검사한다.
- `api-test`는 C API로 1,000회 재로딩과 해제를 검사한다.
- `jit-integer`, `jit-primes`, `jit-motion`, `jit-fib`, `jit-array`는 세 번 모두 정답을 내고 차례대로 JIT 호출 성공 횟수가 0, 1, 1인지 검사한다.

CLI와 정적 라이브러리만 필요하면 구성할 때 `-DBUILD_TESTING=OFF`를 지정한다. 라이브러리 타깃은 `dumlet-jit-lib`, 결과 파일은 Linux에서 `libdumlet-jit.a`, Windows에서 `dumlet-jit-lib.lib`다. C 호스트는 [공개 헤더](include/dumlet_jit.h)를 사용한다. 외부 호스트를 같은 CMake 프로젝트에서 연결할 경우 `target_link_libraries(host PRIVATE dumlet-jit-lib)`를 사용하면 필요한 LLVM 라이브러리도 함께 연결된다.
