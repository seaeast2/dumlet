# Dumlet 경량 JIT 실행과 검증

Linux에서 기존 DVM용 `.vm`을 읽는다. 코드 생성과 실행에는 LLVM, C++ 런타임, 어셈블러, 외부 컴파일러가 필요 없다. 신뢰할 수 있는 컴파일러 출력에만 사용한다. 구간 검증과 주소 검사는 VM 전체를 격리하는 수단이 아니다.

## 실행

저장소 루트에서 실행한다. 새 VM 파일을 만들 때는 [컴파일러 빌드 환경](../../README.md#빌드와-실행)이 필요하다.

```sh
make -j4 lightjit out/dumletc
out/dumletc --backend=dvm --opt=2 --regalloc=linear --verify-ir \
  -o out/lightjit/integer.vm test/backend/perf/integer.dum
out/dvm-lightjit --lightjit=auto --repeat=3 \
  --lightjit-stats=out/lightjit/integer.json out/lightjit/integer.vm
```

`integer.json`의 `runs`에서 세 번 모두 `eax=15354269`, `hits`는 순서대로 0, 1, 1이다. `--repeat`는 같은 VM의 전역 상태와 코드를 유지하므로 반복해도 되는 테스트에만 쓴다. 비동기 실행은 DVM의 시계와 `-t` 규칙을 유지한다.

| 옵션 | 동작 |
|---|---|
| `--lightjit=off` | 기본값. JIT 상태와 코드 페이지를 만들지 않는다. |
| `--lightjit=profile` | 직접 호출과 실제 후방 분기를 세고 구간을 검사한다. |
| `--lightjit=auto` | 직접 호출이 32회 또는 후방 분기가 4,096회를 넘으면 진입을 시도한다. 적격 함수는 다음 직접 호출에서, 나머지 루프는 헤더에서 실행한다. |
| `--lightjit-calls=N`, `--lightjit-backedges=N` | 0이면 해당 조건을 끈다. |
| `--lightjit-code-kib=N`, `--lightjit-memory-kib=N` | 기본값은 각각 256, 2,048이다. 코드 상한은 4,096까지 허용한다. 페이지 단위로 비용을 부과한다. |
| `--lightjit-stats=FILE` | 실행별 32비트 반환값과 시간, 구간별 진입·거부 사유와 코드 크기, 캐시와 메모리 통계를 기록한다. 비동기 실행은 `runs`가 비어 있다. VM이 오류로 직접 종료하면 통계 파일이 완성되지 않을 수 있다. |

## 호스트

[공개 API](../../dvm/lightjit/lightjit.h)를 포함하고 호스트와 VM을 모두 `-DDVM_ENABLE_LIGHTJIT`로 빌드한다. `out/lightjit/libdvm-lightjit.a`와 `-lm`을 링크한다. 기본 DVM·LLVM용 객체와 섞지 않는다.

1. `dvm_vm_create` 직후 `lj_options opt = lj_defaults()`로 설정을 얻고 `opt.mode = LJ_AUTO`로 바꾼다. `lj_configure(vm, &opt)`가 0이면 설정이 잘못됐다. 메모리 부족은 `lj_read(vm).disabled`에서 확인한다.
2. 기존 FFI를 등록하고 `dvm_interpret`으로 로드한 뒤 `dvm_run`을 호출한다. ARC는 컴파일러와 실행기 양쪽에 `-r`을 준다. 새 프로그램 로드는 이전 세대의 매핑과 프로파일을 버린다.
3. 프레임 사이에만 컴파일하려면 설정 전에 `opt.deferred = 1`을 지정한다. VM이 실행 중이지 않을 때 `lj_poll(vm)`을 호출하면 대기 요청 하나를 처리한다. 생성이 1ms를 넘으면 해당 요청은 해석을 유지한다. 페이지 공개와 운영체제 지연까지 제한하는 실시간 보장은 없다.
4. `lj_read`나 `lj_report`로 통계를 읽고 `dvm_vm_destroy`로 종료한다. VM 소유 스레드는 하나다. 실행 중 재로드, 중첩 실행과 다른 스레드의 진입은 지원하지 않는다.

내장 호스트에서는 `make lightjit-embedded`로 [전용 라이브러리](../../dvm/lightjit/build.mk) `out/lightjit/libdvm-embedded-lightjit.a`를 빌드하고 `-DDVM_ENABLE_LIGHTJIT -Idvm -Iembed`로 [내장 API](../../embed/dvm_embed.h)를 포함한다. `dvm_program_load`는 기본 off다. `dvm_program_load_lightjit`에 옵션을 전달하면 루프만 가속한다. 각 인스턴스는 카운터와 코드 캐시를 독립적으로 갖는다. `dvm_lightjit_poll`과 `dvm_lightjit_stats`는 인스턴스를 받는다. 중단과 시간·명령 한도 검사는 기존 내장 API가 수행한다.

## 실행 범위

- x86-64 SysV에서 32비트 정수·비트 연산, 비교, 이동, 나눗셈과 나머지, 단정밀도 연산과 변환, 검증한 직접 자기 재귀를 지원한다. 다른 호출은 DVM에서 처리한다. 재귀는 호스트 재귀 호출 없이 VM 스택에 호출 PC와 프레임 포인터를 기록한다.
- ARM926과 AArch64는 정수 연산과 워드 이동을 지원한다. AArch64는 부호 있는 정수 나눗셈과 나머지, 단정밀도 사칙연산·비교·정수 변환도 지원한다. ARM926은 실수와 정수 나눗셈을 해석하고 x86-32는 전체를 해석한다.
- Linux x86-64·AArch64·ARM926의 일반 호스트는 함수당 직접 자기 호출 지점을 최대 4개까지 처리한다. VM 스택에 원래 호출 PC와 부모 EBP를 남긴다. 프레임 크기와 레지스터 보존이 확인되면 기저 조건에서 추가 호출 없이 돌아오는 경로를 호출 지점에서 처리한다. 상호 재귀·간접 호출과 내장 호스트의 함수 호출은 DVM에서 실행한다.
- 고정 스택 접근은 현재 프레임과 예약 크기를 확인한다. ARM에서 정렬되지 않은 스택 워드는 바이트 단위로 옮긴다. 직접 전역 접근은 로더가 단일 숫자 `.int`로 확인한 심벌과 주소가 일치해야 한다. 한 프로그램에서 최대 1,024개를 기록한다.
- 힙은 VM 주소 앞 128KiB에 대해 살아 있는 정렬된 워드마다 남은 할당 크기를 최대 252바이트까지 기록한다. 할당·회수 시 갱신하며 헤더, 패딩과 ARC 참조 배열은 제외한다. 인덱스는 4배로 확대하기 전에 검사한다. 별도의 곱셈과 덧셈으로 낮춘 주소 계산도 같은 기본 블록에서 확인할 수 있으면 각 연산 전에 검사한다. 검증되지 않은 접근은 DVM이 처리한다.
- 이미 정수로 전달된 주소에서는 현재 워드의 유효성만 확인할 수 있다. 원래 객체 타입, 소스 배열 길이나 재사용 전 포인터의 출처를 복원할 수 없다. ARC 참조 갱신, 할당, 문자열 API, 간접·외부 호출은 기존 DVM이 처리한다. 비동기, 디버거, 소스 위치가 있는 프로그램은 해석한다.
- 프로그램당 합성 종료 전 32,767명령, 코드 레이블 8,192개, 함수와 루프 합계 512개까지 추적한다. 구간당 256명령, 보수적으로 계산한 32블록·16출구를 초과하면 해석한다. 초과·미지원 사유는 `disabled`와 `fallback_reason`에 남는다. `hits`는 C에서 생성 코드로 진입한 횟수다. 생성 코드 내부의 반복·재귀는 해석기 카운터에 포함되지 않는다.
- 실행 페이지는 RW로 작성하고 명령 캐시 동기화와 RX 전환이 모두 끝나면 공개한다. 상한 초과 시 사용 중이지 않은 가장 오래된 페이지부터 폐기한다. 같은 세대에서 퇴출된 구간은 재컴파일하지 않는다. `peak_bytes`는 상태·작업 공간·실행 페이지와 4KiB 여유분의 합계다. 프로세스 RSS는 별도 `peak_kib`다.

## 회귀 검사

```sh
make -j4 test-lightjit
make -j4 test-lightjit-language
make -j4 test-lightjit-arc
python3 test/lightjit/run.py --suite recursion
python3 test/lightjit/variants.py
LJ_TRACE_RESULTS=out/lightjit/trace.json python3 test/lightjit/trace.py
python3 test/lightjit/run.py --target arm926 --suite all
python3 test/lightjit/run.py --target aarch64 --suite all
python3 test/lightjit/studio.py
```

- [실행기](run.py)는 명령 경계, 루프, 잘못된 입력, 캐시, 1,000회 재로드와 [내장 중단·재개](embedded.c)를 검사한다. [호스트](host.c)는 기본 해석 결과와 레지스터 전체, FLAGS, remainder, 메모리를 대조한다. [참조 실행기](reference.h)는 생성한 시험 루프에 별도 입력을 주고 첫 출구의 상태를 비교한다.
- [메모리 검사](payload.h)는 같은 코드를 재진입하면서 별칭, 인덱스 넘침, 워드 경계, 이전 저장의 보존, 해제와 짧은 슬롯 재사용을 확인한다. [ARC 검사](arc.py)는 기준 DVM과 동일한 VM 파일을 실행해 출력·진단·전체 이벤트와 종료 시 힙을 대조한다. [게임 모의 입력](events.dum)은 입력과 음향 콜백 순서, 호출에 따른 레지스터 변경, 소멸자 호출을 검사한다.
- [AArch64 검사](abi.S)는 생성 코드 호출 전후의 스택 정렬, 보호값과 보존 레지스터를 확인한다. 실수에서 정수로 변환할 수 없는 값은 생성 코드에서 직접 복귀 지점을 검사한다.
- [재귀 시험](recursion.py)은 입력 경계, 인자와 반환 지점이 다른 재귀, 디버그와 상호 호출을 확인한다. [직접 진입 시험](recursion.h)은 VM 스택 하한, 잘못된 EBP와 반환 PC를 검사한다. `variants.py`의 `LJ_REC_AUDIT` 빌드에서는 깊이별로 일곱 지점에서 강제 복귀한다. AArch64와 ARM926에서는 [호출 규약 검사](abi.S)를 거친다.
- [언어 검사](language.py)는 승격 문턱을 1로 낮추고 기존 비동기·문법·문서·중첩·언어·리플렉션·문자열·표준 라이브러리의 출력과 진단을 확인한다. 구문 검사, 컴파일 거부, 런타임 오류, 해석 실행과 기계어 진입을 구분한다. 비동기 실행에서 기계어에 진입하면 실패로 처리한다.
- [변형 검사](variants.py)는 이동 최적화와 비교 결합 옵션, ASan·UBSan, 할당과 보호 전환 실패, 강제 복귀 지점을 검사한다. [트레이스](trace.py)는 x86-64 전용 실험 빌드이며 일반 빌드에서는 빠진다. 두 빌드 모두 명령 결합을 끄고 같은 한도에서 루프 전체 변환과 경로 기록을 비교한다. `LJ_TRACE_RESULTS`를 지정하면 모의 프레임과 분기별 원자료를 저장한다.
- ARM 검사는 Linux 교차 GCC, 대응 libc 개발 패키지와 QEMU user가 필요하다. 기본 sysroot는 `/usr/arm-linux-gnueabi`와 `/usr/aarch64-linux-gnu`다. [Studio 모의 실행](studio.py)은 추가로 GCC의 `-m32` 환경이 필요하다. 카누 실기나 실제 Studio 플레이어를 사용한 결과는 아니다.

## 성능 재현

```sh
make -j4 out/dumletc lightjit
python3 test/lightjit/bench.py --bin out --out out/lightjit/runs/local --crossover
```

Linux x86-64에서 LuaJIT을 설치하고 새 결과 디렉터리를 지정한다. `out/dumlet-jit`이 있으면 LLVM auto도 측정한다. [Lua 원본](reference.lua)은 같은 입력을 계산한다. Lua의 수 표현과 테이블은 DVM의 단정밀도 값과 배열과 다르므로 작업 단위 처리량으로 비교한다. 모든 반복에서 정답을 확인한다.

시드별로 순서를 섞어 작업·모드당 5개 프로세스를 실행한다. 프로세스마다 첫 2회와 예열 5회를 제외하고 9회씩 총 45개 표본의 중앙값과 p95를 보관한다. `base`와 `control`은 같은 DVM 바이너리다. 시간은 실행 본문 기준이며 소스 컴파일, VM 로드와 통계 파일 쓰기를 제외한다. `--crossover`는 별도 프로세스에서 1,000회까지 누적 실행 시간을 비교한다.

L7·L10 검증 후 [측정 요약](l710/results.json), [압축 원자료](l710/samples.jsonl.gz), [트레이스 실험](l710/trace.json.gz)을 보관했다. 초기 버전의 [요약](results.json)과 [원자료](samples.jsonl.gz)도 비교에 사용할 수 있다.

### 재귀 호출 비용 비교

별도 디렉터리에 기준 커밋을 풀고 같은 도구로 빌드한다. 아래 명령은 저장소 루트에서 실행한다. ARM 비교는 앞에서 두 ARM 대상의 회귀 검사를 실행해 만든 객체를 사용한다.

```sh
base=$(mktemp -d)
git archive 2f0f92f | tar -x -C "$base"
make -C "$base" -j4 lightjit
make -j4 out/dumletc lightjit-hosts
python3 test/lightjit/recursion_bench.py --base "$base/out/dvm-lightjit" --out out/lightjit/runs/recursion
python3 test/lightjit/recursion_bench.py --arm --out out/lightjit/runs/arm.json
python3 test/lightjit/recursion_repeat.py --baseline "$base" --out out/lightjit/runs/confirm.json
python3 test/lightjit/recursion_bench.py --latency --out out/lightjit/runs/latency.json
python3 test/lightjit/recursion_bench.py --counters --out out/lightjit/runs/counters.json
```

[비교 도구](recursion_bench.py)는 실행 순서를 섞어 동일한 VM을 기준 빌드로 두 번(`base`, `control`), 현재 빌드(`auto`)와 최적화 조합별로 측정한다. 숫자 모드는 생성기 컴파일 옵션 `LJ_REC`의 비트 합이다. 1은 공통 복귀 코드, 2는 잎 호출 단축, 4는 고정 프레임 주소 계산, 8은 부모 복원 공유 실험이다. 0에도 새 검증과 프레임 검사가 들어 있다. 비교 자료의 `layout`은 PC별 생성 코드 범위와 정적 메모리 명령 수다. PC −1은 진입 코드이며 마지막 PC에는 함수 뒤의 복귀 코드도 포함한다. QEMU의 시간은 실기 성능 지표로 사용하지 않는다.

[비재귀 재검사](recursion_repeat.py)는 두 버전이 공개한 코드 바이트를 비교하고 순서를 교대해 시드·작업·빌드별 45개 프로세스를 측정한다. 마지막 `--counters` 명령은 Linux가 현재 스레드의 사용자 모드 하드웨어 카운터 접근을 허용하는 환경에서 실행한다. [계측기](counters.c)는 이벤트마다 32회를 묶어 5회 측정한다. 측정 실패나 카운터가 실행되지 않은 구간을 포함한 표본은 오류로 처리한다. [교차 측정](recursion-results/paired.json)과 [전체 비교](recursion-results/results.json)에 실행 파일과 VM 해시가 있다.

[재귀 최적화 완료 보고서](../../docs/2026-12-27_Dumlet_경량_JIT_재귀_호출_최적화_개발계획_completed.md)에서 최적화별 비용, 첫 진입 지연, 비재귀 작업 재측정과 ARM 검증 범위를 확인할 수 있다.
