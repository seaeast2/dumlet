# JIT 실행과 검증

저장소 루트에서 실행한다. Linux x86-64, C11·C++17 컴파일러, GNU Make, Python 3, RapidJSON과 LLVM 21 개발 패키지가 필요하다. RapidJSON을 별도로 설치했다면 `RAPIDJSON_INCLUDE`를 `rapidjson/document.h`가 들어 있는 디렉터리로 지정한다. CMake와 Windows 준비 방법은 [빌드 안내](../../jit/BUILD.md)에 있다.

```bash
make -j4 jit LLVM_CONFIG=llvm-config-21
out/dumlet-jit --jit=auto --repeat=3 --jit-stats=out/jit/integer.json \
  --dump-ir=out/jit/integer-ir test/backend/perf/integer.dum
python3 -m json.tool out/jit/integer.json
```

`--repeat`는 같은 VM의 `main`을 반복한다. 정적 초기값은 로드할 때 한 번 설정하고, 동적 전역 초기화는 매번 실행한다. `-init_once`는 동적 초기화도 한 번으로 제한한다. 출력과 외부 효과도 반복될 수 있다. `--jit-stats=-`는 JSON을 프로그램 출력 뒤에 쓴다. 자동화에서는 별도 파일이 편리하다.

## 모드와 한도

| 옵션 | 동작 |
|---|---|
| `--jit=off` | 동일한 실행기에서 DVM으로 실행한다. SSA 보관과 LLVM 초기화를 생략한다. |
| `--jit=profile` | 적격 여부와 호출·반복 횟수를 기록한다. |
| `--jit=auto` | 기본값이다. 완료한 호출 32회 또는 역방향 분기 4,096회에 도달하면 다음 외부 직접 호출에서 컴파일한다. |
| `--jit=eager` | 로드한 모듈의 적격 함수를 미리 컴파일한다. |
| `--jit=background` | 작업 스레드 하나가 컴파일하는 동안 DVM을 실행한다. 다음 호출 경계에서 준비된 코드가 있으면 사용한다. |
| `--jit-calls=N`, `--jit-backedges=N` | 각 임계값을 지정한다. 0은 해당 조건을 끈다. |
| `--jit-budget=N`, `--jit-depth=N` | 동기 실행마다 함수 진입과 역방향 분기에 한도를 적용한다. 기본 예산 0은 무제한이다. 깊이는 1~512이고 기본값은 512이다. |
| `--jit-max-functions=N`, `--jit-code-bytes=N`, `--jit-ir-bytes=N` | 기본값은 128개, 코드·데이터 16 MiB, 보관할 SSA와 소스 추정치 32 MiB이다. LLVM 내부 메모리와 전체 프로세스 RSS는 별도로 측정한다. |
| `--jit-llvm-opt=0`, `--jit-llvm-opt=2` | LLVM IR의 최적화 파이프라인을 선택한다. 기본값은 2이다. |

신뢰할 수 있는 로컬 소스만 사용한다. 기존 DVM의 FFI 및 전역 상태 때문에 프로세스당 세션 하나만 열고, 생성한 스레드에서 순서대로 호출한다. [C API 예제](api.c)는 `dj_create → dj_load → dj_run → dj_finish → dj_destroy`와 재로드를 보여 준다. `dj_run`의 성공 여부와 32비트 정답은 별개다. 실패 시 결과 칸은 바뀌지 않는다. 이 실행기는 임의의 코드를 격리하는 샌드박스를 제공하지 않는다.

`functions`에서 적격성, 거부 사유, 해석 완료, 컴파일 시도, 첫 사용 회차와 기계어 진입 횟수를 확인한다. `runs[].hits`는 전체 프로그램 실행 한 번에 외부에서 기계어로 진입한 횟수다. 내부 자기 재귀는 포함하지 않는다. `compile_ns`는 컴파일·링크 경과 시간, `compiler_cpu_ns`는 초기화를 포함한 컴파일 스레드의 CPU 시간이다. `background_pending_ns`는 요청부터 VM이 결과를 받기까지의 시간이며 `background_join_ns`는 종료 시 기다린 시간이다. 시간 구간이 겹칠 수 있다.

## 회귀 검사

```bash
make -j4 test-linux
make test-native
make -j4 test-jit
python3 test/native/run.py --bin out --cc gcc --matrix --jobs 3 --out out/jit/native
python3 test/native/run.py --bin out --cc clang --sanitize --jobs 3 --out out/jit/native
for target in native-c wasm arm arm926 vulkan; do
    python3 test/async/run.py --bin out --target "$target" --all-modes --out out/jit/targets || exit 1
done
python3 test/async/wasm/browser.py
```

추가 대상에는 해당 크로스 컴파일러와 QEMU, Clang의 Wasm 도구와 Node.js, Firefox, Vulkan SDK와 장치 드라이버가 필요하다. 장치가 여럿이면 `VK_DRIVER_FILES`에 사용할 ICD JSON 경로를 지정해 Vulkan 검사를 반복한다. DVM·임베디드 비동기 검사는 `test-linux`에 포함된다.

`make test-jit`는 C 호출 규약, LLVM 검증과 해제, 메모리 보호 권한, 호출 표 손상, C API 1,000세대 교체, CLI 차등 시험과 ddb 검사를 실행한다. `out/jit/tests/jit-*/`에 입력, 명령, IR과 JSON을 보관한다. 다음 명령은 생성 함수 100개의 입력 1,000개만 다시 검사한다.

```bash
python3 test/jit/run.py --bin out --suite generated --out out/jit/tests
```

Linux에서 JIT 호스트와 DVM 연결부를 ASan·UBSan으로 검사할 때는 별도 빌드 폴더를 사용한다. 공통 컴파일러 오브젝트와 LLVM 라이브러리, 실행 중 생성한 기계어는 이 플래그로 계측되지 않는다. 누수 검사는 같은 프로세스의 할당도 추적한다.

```bash
make -j2 jit out/jit-san/api-test out/jit-san/vm-test out/jit-san/orc-test \
  JIT_OUT=out/jit-san JIT_BIN=out/jit-san/dumlet-jit \
  JIT_OPT="-O1 -g0 -ffp-contract=off -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer" \
  LDFLAGS="-fsanitize=address,undefined -no-pie"
for t in vm-test orc-test api-test; do out/jit-san/"$t" || exit 1; done
for f in dumletc dvm arc-probe dl; do ln -sf "../$f" "out/jit-san/$f"; done
python3 test/jit/run.py --bin out/jit-san --out out/jit-san/tests
```

## 성능 보고서 재현

사용 가능한 논리 CPU를 선택하고 매번 새 경로에서 순서대로 실행한다. GCC, G++, Rust, Python 3, Node.js가 필요하다. `--quick`은 실행 확인용이며 성능 판정에서 제외한다.

```bash
work=$(mktemp -d out/jit/bench-XXXXXXXX)
python3 test/jit/bench.py --bin out --cpu 4 --out "$work/sync"
python3 test/jit/portable.py --bin out --cpu 4 --out "$work/portable"
python3 test/jit/gpu.py --bin out --out "$work/gpu"
python3 test/jit/report.py "$work/sync" --extras "$work/portable/extras.json" \
  --extras "$work/gpu/extras.json" --out "$work/report.html"
```

`bench.py`는 시드 20261224와 20261225로 순서를 바꾸며 두 번 측정한다. `results.json`의 매 호출 정답, 진입 여부, 자원 회수 상태를 보고서 생성 시 다시 검증한다. CPU 동기 비교만 필요하면 첫 명령과 마지막 명령을 실행하고 `--extras`를 생략한다. 비동기 한 틱 비교와 GPU 전용 Tidal Halo 측정은 각각 독립적으로 추가할 수 있다. GPU 하나만 사용한다면 `--driver intel` 또는 `--driver nvidia`를 지정한다. 별도 회귀 결과는 [보고서 생성기](report.py)의 `checks` 형식으로 추가한다. 이전 실행의 검사 결과는 자동으로 복사하지 않는다.
