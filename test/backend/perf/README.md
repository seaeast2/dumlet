# DVM 및 Native C 실행 성능 측정

[2026-12-24 교차 측정 요약](results-2026-12-24.json)에는 두 회차의 빌드 및 입력 해시, 시간 분포, 순회별 중앙값과 종합 시간비가 있다. 개별 측정과 판단 근거는 [개발 계획의 완료 기록](../../../docs/2026-12-24_Dumlet_DVM_성능_최적화_개발계획_completed.md#완료-점검표)을 참고한다. [명령 계측과 실행 루프](profile.md), [내장 DVM과 비동기 작업](real/README.md)은 별도 절차로 측정한다.

Linux 저장소 루트에서 실행한다. 기본 측정에 Python 3.9 이상, GCC와 G++, GNU make, RapidJSON 헤더가 필요하다. 시스템 경로에 헤더가 없으면 `RAPIDJSON_INCLUDE`에 `rapidjson/` 디렉터리의 부모 경로를 절대 경로로 설정한다. 다섯 언어를 모두 측정하려면 Node.js와 Rust 1.66 이상도 설치한다.

## 실행

아래 첫 명령으로 현재 트리의 컴파일러와 검사기를 빌드한 뒤 DVM의 기본 설정과 `--opt=2 --regalloc=linear`, Python을 비교한다. 결과 경로는 매번 새로 지정한다. 기존 디렉터리는 덮어쓰지 않는다.

```bash
python3 test/backend/perf/compare.py --out out/dvm-perf/local
python3 test/backend/perf/compare.py --out out/dvm-perf/languages --all-languages
```

`--cpu`를 생략하면 이 프로세스에 허용된 첫 논리 CPU를 선택한다. 다른 장비에서는 아래 예시의 4를 사용 가능한 번호로 바꾼다. 시간 측정은 한 번에 하나씩 실행한다.

기준 소스를 분리해 저장하면 기존 컴파일러와 실행기로도 후보 코드를 검사할 수 있다. 아래 예시는 새 체크아웃에서 한 번 실행하는 절차다. 현재 작업 트리의 파일은 그대로 둔다.

```bash
set -eu
ref=out/dvm-perf/reference
mkdir -p "$ref/src"
git rev-parse 5ea9af3 > "$ref/commit.txt"
git archive 5ea9af3 | tar -xC "$ref/src"

# 기준 커밋에서 다섯 언어와 동적 명령 수를 확인한다.
python3 test/backend/perf/compare.py --candidate "$ref/src" --cpu 4 \
  --all-languages --native legacy --check-baseline --out "$ref/languages"

# 같은 빌드를 두 이름으로 실행해 측정 잡음을 확인한다.
python3 test/backend/perf/compare.py --baseline "$ref/src" --candidate "$ref/src" \
  --cpu 4 --check-baseline --out "$ref/noise"

# 기준과 현재 트리에서 생성한 바이트코드를 두 실행기에서 각각 돌린다.
python3 test/backend/perf/compare.py --baseline "$ref/src" --candidate . \
  --cpu 4 --check-baseline --out out/dvm-perf/cross

# 동일 소스에서 한 패스를 끈 경우와 전체를 켠 경우를 대조한다.
python3 test/backend/perf/compare.py --baseline . --candidate . \
  --baseline-disable-pass dvm-branch --cpu 4 --out out/dvm-perf/branch
```

- `--baseline`이 있으면 측정 레이블은 `설정:컴파일러/실행기` 순이다. `opt:base/base`가 기준이다. `opt:new/base`는 코드 생성기, `opt:base/new`는 런타임을 교체한 결과이고 `opt:new/new`는 둘을 모두 교체한 결과다. `default`는 최적화 옵션을 생략한 경우다.
- `--check-baseline`은 첫 소스 트리에서 생성한 바이트코드 열 개의 동적 명령 수를 5ea9af3 기준값과 대조한다. `--baseline`이 없으면 후보 트리를 검사하므로 새 최적화 버전만 실행할 때는 생략한다.
- `--disable-pass NAME`과 `--baseline-disable-pass NAME`은 각각 후보와 기준의 DVM O2에만 적용한다. 여러 번 지정할 수 있다.
- 컴파일러와 별도 계측기는 각 트리의 Makefile을 사용한다. 별도 경로의 실행 파일을 지정하려면 `--baseline-compiler`, `--baseline-probe`, `--candidate-compiler`, `--candidate-probe`를 사용한다. 컴파일러 빌드 옵션까지 바꾸려면 별도 소스 트리에서 빌드한다.
- 시간 측정용 호스트는 각 소스 트리의 `vm.mk`를 사용해 GCC `-O3 -DNDEBUG -ffp-contract=off`로 새로 빌드한다. `--runtime-flag=-DDVM_FAST_MOV`, `--baseline-runtime-flag=...`로 빌드 플래그를 추가할 수 있다. 미리 만든 호스트는 `--candidate-host PATH`나 `--baseline-host PATH`로 지정한다. 해당 호스트의 빌드 플래그는 동시에 지정할 수 없다.
- 별도 호스트는 `make -f test/backend/perf/bench.mk VM=. HOST=out/perf-host`로 빌드할 수 있다. 실행 인자는 VM 파일, 예열 횟수, 측정 횟수 순이다. 각 측정의 나노초와 반환값은 표준 출력에, DVM 초기화·로딩과 출력 시간 등은 표준 오류의 `BENCH_NS` 행에 남는다.

## Native C와 DVM의 변화 비교

[오프라인 HTML 보고서](../../../docs/2026-12-24_Dumlet_Native_C_DVM_성능_비교.html)는 최적화 전 DVM(`5ea9af3`), 최적화 후 DVM(`e455cbf`), 현재 DVM과 Native C를 대조한다. 한 회차에 DVM 3버전 × 2설정 × 5작업, C++·Rust·JavaScript·Python 각 5작업, 현재 Native C 동기·비동기 각 5작업, `e455cbf` Native C 비동기 4작업을 실행한다. 총 64개 조합에 45개씩, 두 회차에서 **5,760개**의 측정 결과를 검증한다. 추가 입력, 예열, 실사용 검사는 이 개수에 포함하지 않는다.

아래 명령으로 새 디렉터리에 두 번 독립 측정하고 보고서를 생성한다. 이전 커밋의 DVM과 Native C는 해당 커밋의 컴파일러·헤더·런타임으로 각각 빌드한다. `--history`는 세 트리의 결과만 비교하며 트리 간 바이트코드 교차 실험은 위의 `--baseline` 단독 명령을 사용한다. 일반 CPU 점수에 실사용 검사를 추가하려면 `real.py`와 보고서의 `--real` 인자를 함께 사용한다.

```bash
set -eu
mkdir -p out
work="$(mktemp -d "$PWD/out/native-report-XXXXXXXX")"
for rev in 5ea9af3 e455cbf; do
    mkdir -p "$work/$rev/src"
    git rev-parse "$rev" > "$work/$rev/commit.txt"
    git archive "$rev" | tar -xC "$work/$rev/src"
done
for seed in 20261224 20261225; do
    python3 test/backend/perf/compare.py --cpu 4 --seed "$seed" --all-languages --native both \
        --history "$work/5ea9af3/src" --baseline "$work/e455cbf/src" --out "$work/$seed"
    python3 test/backend/perf/real.py --cpu 4 --seed "$seed" --native --modes opt \
        --base "$work/e455cbf/src" --out "$work/real-$seed"
done
python3 test/backend/perf/report.py --out "$work/report.html" "$work/20261224" "$work/20261225" \
    --real "$work/real-20261224" "$work/real-20261225"
```

보고서 생성기는 회차별 시드, 순회와 표본 수, 반환값, 원시 시간에서 다시 계산한 요약값, 입력·도구·실행기 해시를 대조한다. 회차 사이에 소스나 빌드를 바꾸면 비교를 다시 시작한다. HTML 안의 데이터 저장 버튼으로 원시 ns와 요약을 내려받을 수 있다.

### 비교 범위 선택

- `--all-languages`는 현재 트리의 두 Native C 경로를 모두 포함한다. 단독 실행 기준으로 40개 조합, 1,800개 표본이다. `--native sync` 또는 `--native async`로 하나를 고르면 35개 조합, 1,575개 표본이다.
- `--native legacy`는 `--candidate`로 명시한 이전 커밋의 비동기 경로만 측정한다. 현재 버전과 비교할 때는 `--legacy-baseline`으로 이전 `--baseline`에만 적용한다. `--history`는 `e455cbf`에만 이 예외를 적용한다. 배열 컴파일이 종료 상태 1과 `portable backend: unsupported external vmalloc` 진단을 내는 경우만 이전 버전의 미지원으로 처리한다. 현재 동기와 비동기 배열은 반드시 실행해 12,822,969를 확인한다.
- `--native-only`는 기본적으로 동기만 측정한다. C++이나 DVM을 빌드하지 않고 두 생성기 또는 패스를 대조할 수 있다. `--native-disable-pass`, `--native-opt`, `--native-c-opt`는 각각 생성기 패스, Dumlet 최적화 수준, GCC 최적화 수준을 바꾼다. 기준 트리에는 `--baseline-native-...`을 붙인다. [패스별 비교기](../../native/tune.py)는 여러 조건을 한꺼번에 비교한다.
- `--native-study AA FIRST SECOND`를 보고서 생성기에 추가하면 초기 NC4 빌드 간 비교와 NC4·NC9의 동기 실행 두 회차를 함께 표시한다. NC4의 로컬 스냅샷(`out/dumletc`와 같은 시점의 `dvm/`)이 있어야 한다. NC4는 별도 릴리스 커밋이 아니며 해당 실험의 원시 시간과 해시는 보고서에 들어 있다. 스냅샷이 없는 환경에서는 위의 세 트리 비교만 실행한다.

```bash
# 두 빌드의 동기 실행 비용을 별도로 측정한다.
nc4=out/native-work/nc4
python3 test/backend/perf/compare.py --native-only --cpu 2 --baseline "$nc4" \
    --baseline-compiler "$nc4/out/dumletc" --candidate "$nc4" \
    --candidate-compiler "$nc4/out/dumletc" --out "$work/aa"
for seed in 20261224 20261225; do
    python3 test/backend/perf/compare.py --native-only --cpu 2 --seed "$seed" \
        --baseline "$nc4" --baseline-compiler "$nc4/out/dumletc" --out "$work/nc9-$seed"
    python3 test/backend/perf/variable.py "$work/nc9-$seed" --out "$work/variable-$seed"
done
python3 test/backend/perf/report.py --out "$work/full.html" "$work/20261224" "$work/20261225" \
    --real "$work/real-20261224" "$work/real-20261225" \
    --native-study "$work/aa" "$work/nc9-20261224" "$work/nc9-20261225" \
    --variable "$work/variable-20261224" "$work/variable-20261225"
```

[`variable.py`](variable.py)는 두 빌드의 런타임 입력용 실행 파일을 해시로 확인한 후 같은 CPU와 시드로 각각 5회 순회한다. 입력 두 개 × 작업 다섯 개 × 빌드 두 개 × 45회 × 두 회차로 측정한 1,800개 결과는 고정 입력 점수와 별도로 제시한다.

### 선택 검사와 보고서에 추가하는 방법

아래의 검사들은 첫 번째 비교가 끝난 다음에 실행한다. [MinGW와 Wine 설치 조건](../../native/README.md#linux에서-windows-pe64-검증), [ARM용 컴파일러·QEMU 설정](../../async/native/toolchain.py)을 확인한다. `--variants`, `--pool`, `--validation`은 서로 독립적이다. 필요한 검사만 수행하고 해당 옵션만 추가해도 된다.

```bash
for seed in 20261224 20261225; do
    python3 test/native/tune.py --cpu 2 --seed "$seed" --out "$work/tune-$seed"
done
python3 test/async/native/benchmark.py --cpu 5 --out "$work/pools"
make -j2 out/dumletc out/dvm
python3 test/native/library.py --bin out --cc gcc --out "$work/library"
make -j2 -f test/native/mingw.mk
python3 test/native/wine.py --out "$work/windows"
python3 test/backend/perf/report.py --out "$work/combined.html" "$work/20261224" "$work/20261225" \
    --real "$work/real-20261224" "$work/real-20261225" \
    --variants "$work/tune-20261224" "$work/tune-20261225" \
    --pool "$work/pools"/bench-* --validation "$work/library/summary.json" "$work/windows"/wine-*
```

초기 동기 빌드 스냅샷이 있으면 위 마지막 명령에 `--native-study`와 `--variable`도 함께 추가한다. 보고서는 NC9 실행 파일과 기본 패스를 적용한 실행 파일이 본 측정의 동기 실행 파일과 같은지 확인한다. 컴파일러가 다시 링크된 경우에도 기본 패스 비교에서 생성한 C와 실행 파일의 해시는 모두 일치해야 한다. ARM은 QEMU로, Windows는 Wine으로 검사하므로 실제 기기에서 측정한 값과 구분한다.

## 입력과 검증

| 입력 | 작업 | 정답 |
|---|---|---:|
| [integer](integer.dum) | 정수 누적 120,000회 | 15,354,269 |
| [motion](motion.dum) | 중력·반사를 포함한 이동 80,000회 | 6,080,752 |
| [primes](primes.dum) | 8,192 이하 소수의 합 | 3,908,641 |
| [fib](fib.dum) | 재귀로 F(24) 계산 | 46,368 |
| [array](array.dum) | 정수 16개를 100,000회 갱신 | 12,822,969 |

Dumlet과 C++은 같은 계산 함수 본문을 사용한다. C++은 배열 선언과 해제만 바꾸고 호스트와 별도 번역 단위에서 빌드한다. Rust는 `black_box`로 입력과 결과를 소비한다. 이동 계산은 CPython·Node.js에서 배정밀도, 나머지는 단정밀도로 수행한다. Native C 동기는 원본 `int main()`을 같은 인스턴스에서 `dn_run`으로 반복한다. 비동기는 계산 함수를 그대로 사용하되 `async Task main()`으로 감싸고 새 인스턴스의 `dumlet_tick(0,0)` 한 번과 정수 결과 콜백을 잰다. 동기 경로는 스케줄러 없이 링크한다. 비동기 경로는 해당 트리의 `dvm_task.c`와 링크한다. 배열의 할당과 해제 비용은 측정에 포함한다. 비정상 종료, 그 밖의 컴파일 실패, 계산 오류가 있으면 측정을 중단한다.

검증·덤프를 켠 컴파일과 평소 컴파일의 바이트코드 및 생성 C가 각각 일치해야 한다. 수행 시간에 포함하지 않는 별도 검사에서는 각 작업에 다른 두 n을 전달한다. 동기는 별도로 컴파일한 C 호스트의 `bench_input` 콜백, 비동기는 `waitKey(42)` 이벤트를 사용한다. C++도 같은 두 입력을 받아 Python의 별도 구현과 결과를 비교한다. 이 검사는 다른 n에서도 같은 계산이 맞는지 확인한다. 고정 n 실행 파일에서 C 컴파일러가 수행하는 모든 최적화를 배제한다는 의미는 없다.

별도 `arc-probe --counts`에서 한 번 실행할 때와 `-t`로 두 번 실행할 때의 동적 계수, 힙 할당·해제 균형을 검사한다. 더 자세한 분석은 최신 계측기로 아래 명령을 실행한다.

```bash
python3 test/backend/perf/profile.py --probe out/arc-probe \
  --out out/dvm-perf/local/profile.json out/dvm-perf/local/candidate
```

## 결과 해석

기본 `--seed 20261224 --passes 5 --samples 9 --warmup 5 --js-warmup 50`에서 순회마다 작업과 구현의 실행 순서를 섞는다. 각 조합을 별도 프로세스에서 예열한 후 아홉 번 측정한다. DVM은 같은 인스턴스를 이용하고 각 `dvm_run` 직후 EAX를 읽는다. 예열을 포함해 반환값을 모두 확인한다. 기준 커밋에서 `--all-languages --native legacy`를 사용하면 34개 조합을 45회씩 측정한다. 교차 실험에서 비교 언어를 Python만 사용하면 45개 조합을 45회씩 측정한다.

| 산출물 | 내용 |
|---|---|
| `metadata.json` | CPU, OS, 도구 버전, 입력과 도구 해시, 실행 인자와 시드 |
| `commands.jsonl` | 명령별 인자, 종료 상태, 경과 시간, 표준 출력과 오류. 실패 시에도 남는다. |
| `builds.json` | 소스 커밋·변경 파일, 실행 파일과 바이트코드 해시, 크기, 컴파일 시간, 정적·동적 명령 수, 할당 통계 |
| `baseline/`, `candidate/` | 각각의 컴파일러, 계측기, 호스트, 바이트코드, `*-ir/machine.txt`와 `allocated.txt` 등 덤프 |
| `results.json` | 전체 메타데이터, 빌드 정보, 원시 시간과 정답, 작업별 중앙값·MAD·p10·p90·순회별 중앙값, 비교 기준별 시간비 |

`summary[작업][레이블].median_ns`는 프로세스 시작과 측정용 콘솔 출력을 제외한 실행 시간이다. `native:sync/new`와 `native:async/new`는 각각 현재 동기·비동기이고 `/base`는 기준 빌드다. `builds[트리].native[모드].cases[작업]`에는 생성 C와 실행 파일의 크기·해시, C 생성·컴파일·링크 시간이 있다. 호스트와 스케줄러 오브젝트는 별도 빌드한다. `instances`는 프로세스당 생성한 인스턴스 수다. `init_ns`, `destroy_ns`는 예열을 포함한 프로세스별 총합이며 `peak_kib`는 프로세스의 최대 RSS다. DVM의 `startup_ns`, `init_ns`, `load_ns`, `output_ns`는 별도 지표다. `wall_ns`는 예열과 측정 전체를 포함한 프로세스 경과 시간이다. `compile_median_ns`는 검증·덤프 옵션 없이 실제 컴파일러 프로세스가 실행된 중앙값이다.

`ratios[기준][레이블].geomean`은 공통 작업별 중앙값의 비율을 기하평균한 값이다. 작을수록 빠르다. `cases`와 `improvements`에는 작업별 시간비와 개선된 순회 수가 있다. `blocks`와 `improved_blocks`는 순회별 종합 시간비와 개선 횟수다. Native C의 배열 조합이 빠지면 공통 네 작업만 들어간다. 서로 다른 작업 집합의 종합값을 직접 비교하지 않는다.
