# DVM CPU 성능 측정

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
  --all-languages --check-baseline --out "$ref/languages"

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

## 입력과 검증

| 입력 | 작업 | 정답 |
|---|---|---:|
| [integer](integer.dum) | 정수 누적 120,000회 | 15,354,269 |
| [motion](motion.dum) | 중력·반사를 포함한 이동 80,000회 | 6,080,752 |
| [primes](primes.dum) | 8,192 이하 소수의 합 | 3,908,641 |
| [fib](fib.dum) | 재귀로 F(24) 계산 | 46,368 |
| [array](array.dum) | 정수 16개를 100,000회 갱신 | 12,822,969 |

Dumlet과 C++은 같은 계산 함수 본문을 사용한다. C++은 배열 선언과 해제만 바꾸고 호스트와 별도 번역 단위에서 빌드한다. Rust는 `black_box`로 입력과 결과를 소비한다. 이동 계산은 CPython·Node.js에서 배정밀도, 나머지는 단정밀도로 수행한다. Native C는 생성한 C 코드의 `dumlet_tick(0,0)` 호출을 측정한다. 배열에서 `unsupported external vmalloc` 진단이 나오는 경우만 해당 조합을 제외한다. 비정상 종료, 그 밖의 컴파일 실패, 계산 오류가 있으면 측정을 중단한다.

검증·덤프를 켠 컴파일과 평소 컴파일의 바이트코드가 일치해야 한다. 별도 `arc-probe --counts`에서 한 번 실행할 때와 `-t`로 두 번 실행할 때의 동적 계수, 힙 할당·해제 균형을 검사한다. 더 자세한 분석은 최신 계측기로 아래 명령을 실행한다.

```bash
python3 test/backend/perf/profile.py --probe out/arc-probe \
  --out out/dvm-perf/local/profile.json out/dvm-perf/local/candidate
```

## 결과 해석

기본 `--seed 20261224 --passes 5 --samples 9 --warmup 5 --js-warmup 50`에서 순회마다 작업과 구현의 실행 순서를 섞는다. 각 조합을 별도 프로세스에서 예열한 후 아홉 번 측정한다. DVM은 같은 인스턴스를 이용하고 각 `dvm_run` 직후 EAX를 읽는다. 예열을 포함해 반환값을 모두 확인한다. 기준 커밋에서 `--all-languages`를 단독 사용하면 34개 조합을 45회씩 측정한다. 교차 실험에서 비교 언어를 Python만 사용하면 45개 조합을 45회씩 측정한다.

| 산출물 | 내용 |
|---|---|
| `metadata.json` | CPU, OS, 도구 버전, 입력과 도구 해시, 실행 인자와 시드 |
| `commands.jsonl` | 명령별 인자, 종료 상태, 경과 시간, 표준 출력과 오류. 실패 시에도 남는다. |
| `builds.json` | 소스 커밋·변경 파일, 실행 파일과 바이트코드 해시, 크기, 컴파일 시간, 정적·동적 명령 수, 할당 통계 |
| `baseline/`, `candidate/` | 각각의 컴파일러, 계측기, 호스트, 바이트코드, `*-ir/machine.txt`와 `allocated.txt` 등 덤프 |
| `results.json` | 전체 메타데이터, 빌드 정보, 원시 시간과 정답, 작업별 중앙값·MAD·p10·p90·순회별 중앙값, 비교 기준별 시간비 |

`summary[작업][레이블].median_ns`는 프로세스 시작과 출력 시간을 제외한 실행 시간이다. DVM의 `startup_ns`, `init_ns`, `load_ns`, `output_ns`는 별도 지표다. `wall_ns`는 예열과 측정 전체를 포함한 프로세스 경과 시간이다. `compile_median_ns`는 검증·덤프 옵션 없이 실제 컴파일러 프로세스가 실행된 중앙값이다.

`ratios[기준][레이블].geomean`은 공통 작업별 중앙값의 비율을 기하평균한 값이다. 작을수록 빠르다. `cases`와 `improvements`에는 작업별 시간비와 개선된 순회 수가 있다. `blocks`와 `improved_blocks`는 순회별 종합 시간비와 개선 횟수다. Native C의 배열 조합이 빠지면 공통 네 작업만 들어간다. 서로 다른 작업 집합의 종합값을 직접 비교하지 않는다.
