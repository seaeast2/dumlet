# Native C 검증

저장소 루트에서 빌드한 `dumletc`, `dl`, `dvm`을 사용한다. Windows에서는 `--bin x64Debug` 또는 `--bin x64Release`와 `--cc cl`을 사용한다. [드라이버와 배포 묶음](../../ddriver/README.md)에서 기본 호스트 사용법을 확인할 수 있다.

```bash
make -j2 out/dumletc out/dl out/dvm
python3 test/native/run.py --bin out --out out/native-c --suite deploy
python3 test/native/run.py --bin out --out out/native-c --cc gcc --matrix --jobs 2
python3 test/native/run.py --bin out --out out/native-c --cc clang --matrix --sanitize --jobs 3
```

- 매번 고유 하위 폴더를 만든다. `environment.json`, `commands.jsonl`, `summary.json`, `sha256.json`에 빌드 환경, 도구와 입력 해시, 명령과 종료 상태, 원시 출력 및 검사 결과가 남는다. 실패한 단계의 생성 C와 IR은 해당 폴더에 유지한다. 다른 작업에서 컴파일러를 다시 링크하는 경우 먼저 세 실행 파일을 별도 디렉터리에 복사해 `--bin`으로 지정한다.
- `--suite`의 기본값은 `all`이다. 기본 실행에서는 동기 입력을 Dumlet 기본과 C O0, Dumlet O2와 C O2로 검사한다. `--matrix`는 Dumlet 기본·O0·SSA 왕복·O1·O2와 C O0·O2의 조합으로 확장한다. 호스트 연동과 명시적 실패 검사는 고정된 조건으로 검증한다. `--jobs`는 독립적인 조합에 적용한다.
- `--sanitize`는 GCC 또는 Clang으로 컴파일·링크하는 모듈, 호스트, 스케줄러에 ASan과 UBSan을 적용한다. Linux에서 LeakSanitizer가 동작하도록 ptrace 제약이 없는 환경에서 실행한다. `deploy`는 제품용 드라이버가 선택한 일반 C 옵션을 그대로 시험한다.
- `test/async/run.py --target native-c --all-modes`에서도 `--cc`와 `--sanitize`를 사용할 수 있다. Wasm의 import와 export, 브라우저 호환성은 이 검사와 분리한다.

| 검사 | 확인하는 계약 |
|---|---|
| sync | 진입점 거부, 실패 시 이전 출력 보존, 네 정수 반환 벤치마크, C++17 호스트에서 두 인스턴스의 초기화와 100회 반복 |
| numeric | 32비트 산술, 부호·NaN·무한대, 형변환 및 실행 한도, 오류 뒤 빈 출력과 결과 값 보존 |
| array | 16개 원소를 사용하는 원본 벤치마크, 다차원 stride, 0·30·31·4096개 원소, 범위·할당·해제 오류 |
| object | 객체 배열, 가상 호출, 클로저, 소멸자, 스택 배치와 간접 호출의 주소·함수 ID·시그니처 거부 |
| text | UTF-8 누적 결과 및 출력 비교 |
| managed | 기존 호스트와 DVM의 이벤트 기록 비교, 고정·동적 작업 풀, 두 인스턴스, 취소와 중도 파괴, 폐기한 토큰 거부 |
| ffi | 호출 허용 목록, 바인딩 누락·중복·타입 오류, 문자열 및 버퍼 수명, 비동기 콜백 |
| deploy | 기본 호스트와 패키지, 한글·공백 경로, 출력 교체, 실패 시 파일 보존과 임시 파일 정리 |

[기존 언어·라이브러리 차등 검사](library.py)와 [최적화 비교](tune.py)는 별도 실행한다. 위 검사에서 `dn_run`의 전체 반환값을 확인하는 [C 호스트](host.c)와 [C++ 호스트](instance.cpp)는 생성된 C11 코드를 별도 번역 단위에서 컴파일한 뒤 링크한다.

## Linux에서 Windows PE64 검증

MinGW-w64의 x86-64 POSIX 도구, windres, RapidJSON, Wine 64비트 실행 환경이 필요하다. 아래의 `RAPIDJSON_INCLUDE`는 RapidJSON 헤더를 설치한 경로로 지정한다. 설치된 도구 이름이 다르면 Make의 `MINGW_CXX`, `WINDRES`와 Python의 `--cc`, `--cxx`, `--wine`을 지정한다.

```bash
make -j2 -f test/native/mingw.mk RAPIDJSON_INCLUDE=../rapidjson/include
python3 test/native/wine.py --bin out/native-c/mingw --out out/native-c
```

이 검사는 PE64 `dl.exe`와 `dumlet.exe`를 Wine으로 실행하고 생성된 C를 Linux에서 MinGW로 컴파일·링크한 뒤 PE64 결과도 Wine에서 실행한다. 다섯 벤치마크의 32비트 반환값, CLI 출력, 비동기 공격 예제의 출력과 이벤트 수, 관리 배열 및 C++ 호스트를 검사한다. Windows의 실제 파일 잠금과 MSVC를 사용하는 `dl --native-exe`는 [Windows CI](../../.github/workflows/compiler.yml)에서 별도로 확인한다. MSVC는 생성 C를 `/TC /std:c11`로 빌드하며 [Microsoft C 호환성 표](https://learn.microsoft.com/en-us/cpp/overview/visual-cpp-language-conformance?view=msvc-170#c-compiler-features)에서 복합 리터럴 지원을 확인할 수 있다.
