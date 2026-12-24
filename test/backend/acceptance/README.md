# 차기 개발 검수와 교차 문법 회귀 검사

[차기 개발 계획서](../../../docs/2026-12-15_Dumlet_컴파일러_차기_개발계획_completed.md) · [기존 백엔드 검사](../README.md)

기존 test/*.dum 159개와 보관된 기준선은 변경하지 않는다. 모든 새 .dum 입력에 한국어 테스트 목적 주석이 있다. 아래 두 검사군은 결과와 실행 명령을 분리한다.

| 검사군 | 수 | 검증 목표 |
| --- | ---: | --- |
| cross | 24 | 이미 지원한다고 문서화한 기능을 함께 사용했을 때의 출력·진단·종료 코드. 새 조합이 기존 컴파일러에서 실패하면 회귀 또는 기존 결함 후보로 기록한다. |
| roadmap | 20 | G1~G4의 제네릭 완료 기준과 G5의 후속 지역 const·명시적 타입 인자. 상호 참조, 순환 상속 거부, 함수 제약과 명시적 오버로드 선택도 검사한다. |
| host | 1 | 실제 호스트의 FFI 콜백과 동일 VM 재실행 검수. 일반 드라이버·VM 검사에 섞지 않는다. |

## 1. 빠른 검사와 전체 검사

Visual Studio로 도구를 빌드한 뒤 저장소 루트에서 실행한다. 아래 예마다 새 출력 폴더를 사용한다. 새 검사에는 기존 바이너리 기준선이나 외부 Python 패키지가 필요 없다.

```powershell
python test/backend/acceptance.py --group all --lint
python test/backend/acceptance.py --bin x64Debug --group cross --out test/tmp/cross-debug --dump
python test/backend/acceptance.py --bin x64Debug --group roadmap --out test/tmp/roadmap-debug
```

기본 네 모드는 0-stack, ssa-stack, 1-stack, 2-linear다. G1은 아래처럼 범위를 좁혀 재현할 수 있다. [PR 검사](../../../.github/workflows/compiler.yml)는 x64 Debug에서 전체 roadmap을 두 모드로 실행한다.

```powershell
python test/backend/acceptance.py --bin x64Debug --group roadmap --case g1_reader_first --case g1_box_first --case g1_recursive_field --mode 0-stack --mode 2-linear --out test/tmp/g1-check --dump
```

통합 단계에서는 x64Debug, x64Release, Win32Debug, Win32Release 각각에서 같은 명령을 새 출력 폴더로 반복하고 --all-modes로 아홉 모드를 검사한다. 기존 전체 행렬은 별도로 실행한다. ARC가 들어간 새 픽스처의 기본 검사는 소멸 순서를 포함한 출력 검사이며, 실제 힙 반납 검사에는 해당 빌드용 --arc-probe test/tmp/arc-probe/x64Debug/probe.exe를 추가한다. 없는 probe는 성공으로 처리하지 않는다.

출력 폴더의 manifest.json에는 도구와 소스의 SHA-256, 선택 모드가 기록된다. summary.json은 모드별 실행 판정을 담고, 각 사례 폴더에 원본 출력과 진단이 남는다. --lint는 목적 주석과 기대 결과 선언의 구조만 검사한다. .dum의 문법 검사나 실행이 아니다.

## 2. 어떤 결과가 완료인가?

| 항목 | 사례와 판정 |
| --- | --- |
| G1: 순서 의존성 | g1_reader_first와 g1_box_first에서 동일한 41을 얻는다. g1_recursive_field는 자기 특수화를 가리키는 필드에서 29를 출력한다. |
| G2: 제네릭 인터페이스 | int-first와 bool-first에서 서로 다른 typed interface로 호출하며 동일한 23 1을 얻는다. |
| G3: 제네릭 부모 | 두 순서 모두 해당 Parent 특수화의 필드와 메서드로 23 1을 얻는다. |
| G4: 타입 제약 | Base, 직접·간접 하위 타입은 13을 출력한다. int와 상속 관계 없는 Other는 파서가 받아들인 뒤 의미 검사에서 거부하고, 해당 사용 줄에 컬럼과 제약·타입을 진단하며 VM 파일을 만들지 않는다. |
| G5: 별도 후속 항목 | 지역 const 초기화·읽기와 명시적 타입 인자로 정상 출력한다. 초기화 후 const 재대입은 해당 줄에서 거부한다. G1 첫 PR을 판정하는 데 G5를 요구하지 않는다. |

정상 입력은 종료 코드 0과 기대 표준 출력이 모두 맞아야 한다. 거부 입력은 주석 EXPECT_REJECT와 EXPECT_ERROR_HERE로 기대 진단과 줄을 지정한다. 구문 거부는 --parse-only와 일반 컴파일에서 같은 계약을 만족해야 한다. 의미 거부는 --parse-only가 통과해야 한다. 단순 비정상 종료, 잘못된 위치, 무관한 진단, VM 산출물 잔존은 불합격이다. 오류 코드 표준이 생기면 진단 부분 문자열을 안정적인 코드로 대체한다. 목적을 약하게 만들어 현재 오류를 통과시키지 않는다.

교차 검사에는 enum+switch+continue, 내장/재정의 단락 평가, 다중 인터페이스+조상 호출, 제네릭 추론+오버로드, 다차원 배열+별칭+부작용, 중복 import+클로저, local 소멸, ARC+분기/조기 반환, SSA의 합류·값 교환, 호출 전후 필드 별칭, 수신 객체가 포함된 혼합 인자 스필이 들어 있다. 반복 VM 검사는 -c 유무를 한 쌍으로 비교한다.

## 3. 실제 호스트와 성능 확인

host/ffi_repeat.dum을 -c로 컴파일한다. 실제 호스트에서 FFI 테이블을 초기화하고 슬롯 34의 dumlet_image_create 변환기가 실제 네이티브 호출을 하도록 연결한 뒤 바이트코드를 적재한다. 기본 DLL은 34번 슬롯에 등록한 호스트 함수를 호출한다. 콜백을 등록하지 않고 dvm.exe -t만 실행하면 이 검사를 통과할 수 없다.

새 VM에서 한 번 적재하고 같은 인스턴스를 두 번 실행한다. 네이티브 콜백에 문자열 host-ffi-probe가 실행당 한 번 전달돼야 한다. 호스트가 선택한 두 ID를 스크립트 출력에서 확인한다. 첫 ID 쌍과 다른 ID 쌍으로 새 VM에서 반복한다. 각 시험의 출력은 I40;T41R<첫 ID>;T42R<둘째 ID>;다. 두 시험이 같은 ID 쌍을 재사용하면 합격하지 않는다.

호스트가 직접 기록한 JSON은 아래 형태다. 두 번째 trial은 다른 instance와 다른 ID 두 개를 담는다.

```json
{
  "host": "실제 호스트 이름과 빌드 식별자",
  "vm_sha256": "실제로 적재한 파일의 SHA-256",
  "trials": [
    {
      "instance": "fresh-vm-1",
      "loads": 1,
      "runs": 2,
      "callbacks": [
        {"run": 1, "name": "dumlet_image_create", "argument": "host-ffi-probe", "returned": 731},
        {"run": 2, "name": "dumlet_image_create", "argument": "host-ffi-probe", "returned": 947}
      ],
      "stdout": "I40;T41R731;T42R947;"
    }
  ]
}
```

```powershell
python test/backend/acceptance/verify_host.py --report test/tmp/host-actual.json --vm test/tmp/ffi-repeat.vm
```

검사기는 수집한 기록의 형식·해시·호출·출력을 비교한다. 기록의 출처와 실제 호스트 실행은 별도로 확인한다. 실제 호스트 기록 없이는 이 항목은 **미검증**이다.

성능 재측정에는 cross/loop_checksum_zero_even_odd.dum의 0회·짝수·홀수 반복 체크섬을 사용한다. O0과 O2 모두 정답을 유지해야 하며, 실행 시간에 대한 합격을 의미하지 않는다. 동일한 x64 Release 도구 조건에서 컴파일·VM 초기화·동일 VM 반복 시간과 실행 명령·스필·ARC 계측을 별도 기록한다. 비교 절차는 [백엔드 벤치마크](../README.md)를 참고한다.

## 4. 호스트와 성능 검사 실행

[호스트](host/host.c)는 솔루션에서 빌드한 dvm.lib와 dvm_ffi.lib에 링크한다. 각 구성에 맞는 VS 개발자 프롬프트에서 호스트와 계측기를 다시 빌드한다. 아래 명령은 저장소 루트에서 x64 Release를 검사한다.

```powershell
test\backend\acceptance\host\build.cmd x64Release
test\backend\arc\build_probe.cmd x64Release
python test/backend/embedding.py --bin x64Release --out test/tmp/host-run
python test/backend/bench_embed.py --out test/tmp/host-bench --samples 30 --warmup 3
```

[embedding.py](../embedding.py)는 스크립트 출력과 네이티브 이벤트를 따로 저장한다. 각 모드에서 콜백의 인자와 반환값을 보고서에 기록하고 verify_host.py를 호출한다. 호스트는 각 인스턴스를 파괴하기 전에 콜백을 해제한다. FFI 테이블이 전역이므로 인스턴스는 순차 실행한다.

[bench_embed.py](../bench_embed.py)는 기존 정수 루프, ARC 자기 대입과 0회·짝수·홀수 체크섬을 사용한다. 두 모드의 순서를 번갈아 바꾸며 드라이버 컴파일, VM 생성부터 적재까지, 첫 호출과 동일 VM의 두 번째 호출을 따로 잰다. 계측은 시간 측정과 분리하며 매번 검증한 바이트코드 해시와 두 호출의 출력을 확인한다.
