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
* 문제가 생기면 `--verify-ir --dump-ir=새폴더`를 추가해 [단계별 덤프](../README.md#백엔드-선택과-진단)를 확인합니다. 오류 시 드라이버는 0이 아닌 값을 반환합니다. 디스크에 남아 있는 이전 실행 파일을 이번 결과로 사용하지 마세요.

[ddriver.sln](ddriver.sln)은 인자 전달을 검사하는 별도 솔루션입니다. 이 솔루션의 `testapp1`은 전달된 인자를 출력하고 테스트용 파일을 만드는 대역입니다. 실제 스크립트 실행은 기본 솔루션으로 빌드한 도구를 사용하세요.
