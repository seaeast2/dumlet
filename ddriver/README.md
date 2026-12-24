# ddriver

## Linux

저장소 루트에서 실행합니다. 드라이버와 컴파일러를 함께 설치할 때는 두 파일을 같은 폴더에 두세요. `dl`은 Linux의 `/proc/self/exe`를 사용해 PATH나 심볼릭 링크로 실행해도 자신의 위치에서 `dumletc`를 찾습니다.

```bash
make -j2
out/dl -v -d -I test/test_import --depfile out/import.deps test/import_04.dum -o out/import
out/dvm out/import.vm
out/ddb --source-dir test --source-dir test/test_import out/import.vm
```

`-o`에는 확장자를 뺀 이름을 넘깁니다. `-I`는 반복할 수 있고 입력 파일의 디렉터리도 import 검색에 포함됩니다. `--depfile`로 지정한 파일에는 컴파일러가 읽은 소스 경로가 NUL로 구분돼 기록됩니다. Linux에서는 경로 구분자로 `/`를 사용하세요.

## Windows

`dl.exe`는 같은 폴더의 `dumlet.exe`를 한 번 호출합니다. `-o`에 확장자를 뺀 이름을 지정하면 `.vm`이 생성됩니다. `-d`를 지정한 경우 같은 이름의 `.obj.json`도 필요합니다. 컴파일러를 직접 호출할 때는 `-o out.vm`처럼 확장자를 붙입니다.

[기본 솔루션](../dumlet.sln)을 빌드한 뒤 저장소 루트에서 실행합니다.

```powershell
.\x64Debug\dl.exe -v test\arr_01.dum -o x64Debug\out
.\x64Debug\dvm.exe x64Debug\out.vm
.\x64Debug\dl.exe -d test\arr_01.dum -o x64Debug\arr
.\x64Debug\ddb.exe x64Debug\arr.vm
```

* `-v`는 입력 경로와 자식 프로세스의 명령행을 출력합니다. `-I`로 검색 경로를 여러 개 지정할 수 있습니다.
* `-c`는 컴파일러의 `-init_once`로 전달합니다. `-r`로 참조 횟수 관리를 켰다면 실행기에도 `-r`을 전달합니다.
* `--opt=0|1|2`와 `--regalloc=stack|linear`를 독립적으로 지정합니다. 기본값은 `0`과 `stack`입니다. 디버그 모드는 이 조합만 허용합니다.
* 문제가 생기면 `--verify-ir --dump-ir=새폴더`를 추가해 [단계별 덤프](../docs/2026-12-24_Dumlet_빌드와_실행_안내_completed.md#백엔드-선택과-진단)를 확인합니다. 오류 시 드라이버는 0이 아닌 값을 반환합니다. 디스크에 남아 있는 이전 실행 파일을 이번 결과로 사용하지 마세요.

[ddriver.sln](ddriver.sln)은 인자 전달을 검사하는 별도 솔루션입니다. 이 솔루션의 `testapp1`은 전달된 인자를 출력하고 테스트용 파일을 만드는 대역입니다. 실제 스크립트 실행은 기본 솔루션으로 빌드한 도구를 사용하세요.

## 동기 프로그램을 C11 또는 실행 파일로 빌드

`--backend=native-c`를 주면 C 소스를 생성합니다. 여기에 `dl`의 `--native-exe`를 추가하면 동기 `int main()` 또는 `void main()`을 기본 호스트와 링크합니다. Linux에서는 지정한 이름으로, Windows에서는 그 이름에 `.exe`를 붙여 저장합니다. 다음 예제의 두 실행 결과는 모두 `100`입니다.

```bash
out/dl --backend=native-c --opt=2 test/arr_01.dum -o out/arr01
cc -std=c11 -O2 -ffp-contract=off -Idvm out/arr01.c dvm/native/cli.c -lm -o out/linked
out/linked
out/dl --backend=native-c --native-exe --opt=2 test/arr_01.dum -o out/arr01
out/arr01
```

Windows에서는 Visual Studio x64 개발자 명령 프롬프트에서 실행합니다.

```bat
x64Release\dl.exe --backend=native-c --native-exe --opt=2 test\arr_01.dum -o x64Release\arr01
x64Release\arr01.exe
```

- `DUMLET_CC`에 컴파일러 실행 파일 하나의 이름이나 경로를 설정하세요. 기본값은 Linux에서 `cc`, Windows에서 `cl`입니다. 인자를 포함한 명령 문자열은 받지 않습니다. `-v`로 실제 실행 인자를 확인할 수 있습니다.
- Dumlet의 `--opt`는 공통 IR 최적화를 선택합니다. 실행 파일 모드에서 GCC·Clang에는 `-std=c11 -O2 -ffp-contract=off`, MSVC에는 `/TC /std:c11 /O2 /fp:strict`를 전달합니다. C 옵션을 직접 정하려면 첫 번째 예제처럼 C를 따로 빌드하세요.
- 기본 호스트는 스크립트의 표준 출력을 전달하고 성공 시 main의 결과를 프로세스 종료 코드로 반환합니다. void 결과는 0입니다. 런타임 오류는 표준 오류에 기록하고 1로 종료합니다. 종료 코드의 범위는 운영체제에 따라 다릅니다. 전체 32비트 값과 실행 상태를 구별하려면 [공개 API](../dvm/native/dumlet_program.h)의 `dn_run`을 사용하세요.
- 비동기 진입점은 [시계와 이벤트를 제공하는 호스트](../test/async/native/host.c)와 `dvm_task.c`를 링크하세요. `--native-allow=함수명`은 직접 작성한 호스트에서 사용할 외부 함수를 허용하며 각 함수마다 따로 지정합니다.
- 실행 파일을 빌드할 때는 출력 디렉터리 안에 새 임시 폴더를 만들고 생성 C와 의존성 목록, 링크 결과를 검증한 뒤 최종 파일을 교체합니다. 오류 시 기존 실행 파일이 남을 수 있으므로 `dl`의 성공을 먼저 확인하세요.

### 배포 묶음

```bash
python3 ddriver/package.py --bin out --out out/native-sdk
DUMLET_RUNTIME="$PWD/out/native-sdk/dvm" out/native-sdk/dl \
    --backend=native-c --native-exe test/arr_01.dum -o out/app
```

새 디렉터리에 드라이버와 컴파일러, Native C 헤더, 기본 CLI, 스케줄러를 복사합니다. `native.json`에는 ABI 버전과 각 파일의 SHA-256이 기록됩니다. `DUMLET_RUNTIME`의 기본값은 작업 디렉터리의 `dvm`입니다. 묶음 외부에서 사용할 때는 위 예제처럼 경로를 지정하세요. 호스트 C 컴파일러와 플랫폼 라이브러리는 별도로 필요합니다. Windows에서 묶음을 구성할 때는 `--bin x64Release`를 사용하세요.
