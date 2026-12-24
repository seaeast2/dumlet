# 중첩 문법 회귀 검사

Dumlet 프로그램 **512개**를 실행할 때마다 같은 이름과 내용으로 생성한다. 정상 프로그램 448개는 Python에서 계산한 정답과 비교한다. 나머지 64개는 잘못된 문장이 있는 줄과 진단 사유를 확인한다. 컴파일 설정·백엔드·입력·실행 횟수는 프로그램 수에 한 번만 반영한다. 이름이 중복되거나 소스에서 공백과 숫자를 지운 뒤 같은 프로그램이 남으면 검사 전에 실패한다.

| 분류 | 프로그램 | 조합과 확인 사항 |
|---|---:|---|
| [control](control.py) | 160 | 바깥 반복 4종 × 안쪽 순회 2종 × 분기 5종 × 수식 4종. 단락 평가로 0 나머지 연산을 건너뛰고 `switch`와 반복문의 `break`·`continue`, 조기 반환을 구별한다. |
| [storage](storage.py) | 96 | 배열 48개는 순회 4종 × 주소 계산 3종 × 갱신 4종으로 만든다. 재귀 48개는 호출 방식 4종 × 지역 계산 3종 × 결과 결합 4종으로 만들고 작은 입력부터 쌓아 올린 참조값과 비교한다. |
| [objects](objects.py) | 96 | 상태가 있는 기능 12종 × 순회 8종. 조상 호출·이중 인터페이스·제네릭·클로저·지역 객체·UTF-8·열거형·리플렉션·오버로드·객체 배열·연결 구조를 조합해 방문 순서와 상태 변화를 검사한다. |
| [tasks](tasks.py) | 96 | 작업 12종 × 호출 방식 8종. 중첩 `await`, 여러 대기자, 재귀, 취소, 재대기, 단락 평가, 인자 평가를 검사한다. 출력값에 부수 효과의 가중 합을 넣어 실행 누락과 중복을 검출한다. |
| [reject](reject.py) | 64 | 중첩된 범위 8종 × 구문 오류 4종과 Task 타입 오류 4종. 정상 문장으로 복구한 소스의 컴파일 성공, 원래 소스의 종료 코드 1, 오류 위치와 메시지, VM 파일 미생성을 모두 확인한다. |

## 실행

저장소 루트에서 실행한다. 공통 도구는 Python 3.9 이상과 기존 Dumlet 빌드 환경이다. `make test-nested`는 LLVM 없이 실행할 수 있다. 전체 CPU 검사는 [LLVM 21 개발 패키지](../../jit/BUILD.md), C 컴파일러, Wasm을 지원하는 Clang과 링커, `wasm-validate`, Node.js가 필요하다.

```bash
make -j4 test-nested
make -j4 test-nested-all
```

| 실행 경로 | 검사 수 | 판정 방식 |
|---|---:|---|
| DVM | 1,024 | 512개 각각 O0·stack과 O2·linear에서 IR 검증 후 출력 또는 진단을 확인한다. |
| JIT | 704 | 정상 448개는 eager로 실행한다. 제어 흐름·배열·재귀 256개는 auto로도 실행한다. |
| Native C | 448 | O2로 생성한 C와 독립 호스트를 따로 컴파일한다. 동기 프로그램은 출력·32비트 반환값·종료 시 생존 블록을 확인한다. |
| Wasm | 96 | 비동기 프로그램을 검증하고 Node.js의 독립 인스턴스 두 개에서 실행한다. |
| 합계 | 2,272 | `make test-nested-all`에서 한 프로그램의 한 실행 경로와 설정을 한 건으로 집계한다. |

`make test-linux`, `make test-jit`, `make test-native`에도 각각 DVM, JIT, Native C 검사가 포함된다. JIT의 직접 호출 검사는 인라인을 끄고 승격 임계값을 완료된 호출 한 번으로 정한다. 같은 세션에서 세 번 실행해 `calc.ii`의 기계어 진입이 eager에서는 `1, 1, 1`, auto에서는 `0, 1, 1`인지 확인한다. 배열은 기계어 진입마다 한 번씩 할당·해제해야 한다. 객체 프로그램은 해석과 기계어를 함께 사용할 수 있다. 비동기 프로그램은 JIT를 비활성화한 상태에서 DVM으로 실행해야 한다.

비동기 DVM·Native C·Wasm에는 [동일한 프레임 시계](../async/traces/default.clock)를 사용한다. 출력뿐 아니라 작업 생성, 대기, 재개, 종료 이벤트의 순서와 시각, 작업 ID, 복귀 위치가 같은지 대조한다. 대기 후 실제로 뒤 프레임에서 재개되어야 한다.

## 특정 사례 재현

```bash
python3 test/nested/run.py --list --group storage
python3 test/nested/run.py --backend all --case objects-closure-triangle
python3 test/nested/run.py --backend jit --case storage-array-rows-neighbor-branch
python3 test/nested/run.py --backend wasm --group tasks --jobs 2
python3 test/nested/run.py --case reject-switch-await-int
```

실행 때마다 새 디렉터리를 만들고 첫 줄에 경로를 출력한다. 기본 위치는 `out/nested/`이며 `--out`으로 바꿀 수 있다. `summary.json`에 프로그램 수와 설정별 결과, `cases.jsonl`에 사례별 정답·진단과 실행한 설정이 남는다. 각 하위 폴더의 `input.dum`과 컴파일 산출물, JIT 모드별 JSON, 오류 검사용 `repaired.dum`을 확인할 수 있다. 실패하면 `failure.txt`에 원인을 남기고 나머지 사례도 검사한다. 실패가 하나라도 있으면 검사가 종료 코드 1을 반환한다.

## SPIR-V와 Vulkan

별도 GPU 검사는 제어 흐름 160개의 `calc` 함수를 그대로 사용한다. CPU용 `main` 대신 입력과 출력 버퍼를 받는 `@compute`를 붙인다. Vulkan 1.2 장치, 검증 레이어, Vulkan 헤더, SPIR-V 도구와 기존 셰이더 컴파일 환경에서 실행한다.

```bash
python3 test/async/run.py --bin out --target vulkan --nested --out out/nested/gpu
```

여러 장치가 있으면 `VK_DRIVER_FILES`에 원하는 드라이버의 ICD JSON 경로를 지정한다. 각 커널에 대해 `spirv-val`을 실행하고 0부터 8까지의 입력을 반복해 65개 원소를 채운다. 작업 그룹 크기는 64이므로 마지막 그룹에는 유효한 원소가 하나뿐이다. 65개 결과 전부를 Python 정답과 대조하고 입력 보존과 출력 범위 밖의 쓰기 여부를 확인한다. GPU 한 대당 결과 10,400개이며 위 512개 프로그램 수와 2,272건의 CPU 검사 수에 더하지 않는다.
