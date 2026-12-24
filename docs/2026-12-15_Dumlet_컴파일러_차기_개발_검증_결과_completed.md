# Dumlet 차기 개발 검증 결과

2026-12-15에 [개발 계획](2026-12-15_Dumlet_컴파일러_차기_개발계획_completed.md)을 적용했다. 수정 전 소스는 `6d9f702`이며 Windows에서 VS 2022 v143과 Python 3.12를 사용했다. 기본 설정은 O0/stack으로 유지했다.

## 컴파일러

수정 전 x64 Debug에서 기존 roadmap 15개를 O0/stack과 O2/linear로 돌려 **8/30**을 확인했다. G1만 수정한 직후에는 세 사례가 두 모드에서 **6/6**을 통과했다. G2~G5까지 적용한 뒤에는 같은 15개가 **30/30**을 통과했다. 추가한 다섯 사례를 포함해 기존 산출물이 없는 소스 사본에서 x64 Debug를 빌드하고 [PR 검사](../.github/workflows/compiler.yml)와 같은 테스트를 실행해 검수 도구 단위 검사 3건과 roadmap **40/40**을 확인했다.

| 구분 | 수정 전 | 수정 후 |
| --- | --- | --- |
| G1 | Box를 먼저 생성하면 성공하고 Reader를 먼저 생성하면 Box 변환에 실패했다. Node의 자기 참조도 실패했다. | 두 순서 모두 41, 자기 참조 29, 상호 참조 37을 출력했다. |
| G2 | 두 순서 모두 인터페이스의 T 정의를 찾지 못했다. | int와 bool의 생성 순서를 바꿔도 인터페이스 호출 결과는 `23 1`이다. |
| G3 | 두 순서 모두 부모의 T 정의를 찾지 못했다. | 상속된 필드와 메서드에서 `23 1`을 얻었다. 순환 상속은 거부했다. |
| G4 | int와 Other도 컴파일돼 VM 파일이 생겼다. | Base와 직접·간접 하위 클래스는 13을 출력했다. int와 Other는 11행 10열에서 실제 타입과 제약을 진단하고 VM을 만들지 않았다. |
| G5 | 지역 const 선언에서 초기화가 거부됐고 명시적 호출도 컴파일되지 않았다. | 초기화·분기는 12, 명시적 호출·추론 호출은 `31 31`을 출력했다. 재대입은 6행 4열에서 거부했다. |

[타입 치환](../dumlet/TypeReplacer.cpp) 후 클래스 멤버가 참조하는 미등록 타입은 해당 클래스 등록 뒤 작업 목록에서 해석한다. [계층과 제약](../dumlet/Generics.cpp)은 타입 패턴을 복제해 각 특수화의 인자를 대입한다. [호출 후보 선택](../dumlet/OperatorResolver.cpp)에는 명시한 타입 인자를 반영한다. 선언에서 생성한 대입에만 초기화 표시를 남긴다.

## 네 구성의 회귀 검사

x64와 Win32 각각 Debug와 Release를 빌드했다. 구성별로 기본 모드와 O0·SSA 왕복·O1·O2의 stack 및 linear를 실행했다. [새 검수](../test/backend/acceptance/README.md) 44개는 총 **1,584/1,584**를 통과했다. 이 중 ARC 계측 72회에서 총 252건의 할당을 전부 반납했다. 잘못된 반납과 남은 블록은 0건이었다.

[전체 비교](../test/backend/suite.py)는 36개 조합에서 각각 기존 **151/159**, ABI 및 생성 입력 **20/20**이었다. 기준과 예기치 않게 달라진 결과는 0건이었다. 각 구성에서 조상 호출 90건, 진단 15건, 프런트엔드 및 스냅숏, 문법, 연산자, 디버거, ARC, 루프 전개, O2 소유권 36건과 SSA 80건을 확인했다.

기존 8건은 원래 판정을 보존했다. [별도 검사](../test/backend/audit_matrix.py)로 다음 내용을 확인했다.

- `error_03`의 잘못된 대입은 22행 11열, `return_01`의 잘못된 반환은 10행 4열에서 거부됐다. 두 입력 모두 종료 코드가 1이고 VM 파일이 없었다.
- `new_01`은 x64에서 `32 72 112`, Win32에서 `28 64 100`을 출력했다. `new_02`는 각각 24와 20을 출력했다. 주소는 4바이트 정렬이며 연속 할당 영역은 겹치지 않았다.
- `lib_engine_01`과 `lib_list_05`는 기대 출력 불일치, `lib_list_01`은 컴파일 실패, `test_fail_test`는 기대값 누락으로 남았다.

## 배포와 네이티브 호출

[배포 검사](../test/backend/cutover.py)에서 도구 20개, Static 매핑 40개와 빈 폴더에 배포한 드라이버 및 VM의 산술 예제를 확인했다. 별도로 [C 호스트](../test/backend/acceptance/host/host.c)를 네 구성에서 빌드하고 O0/stack과 O2/linear의 `-c` 산출물을 실행했다.

각 조합에서 새 VM 두 개에 각각 한 번 적재하고 두 번 호출했다. 슬롯 34는 실행마다 `host-ffi-probe`를 한 번 받았다. 첫 VM의 출력은 `I40;T41R731;T42R732;`, 다음 VM은 `I40;T41R733;T42R734;`였다. 인스턴스마다 초기화는 한 번이었다. 이 스크립트는 ARC를 끄고 실행했고 ARC의 힙 회수는 위의 계측 사례에서 확인했다.

## x64 Release 측정

[측정 도구](../test/backend/bench_embed.py)로 세 입력을 모드별로 3회 예열한 뒤 30회씩 측정했다. 드라이버 프로세스의 컴파일 시간과 호스트 안에서 측정한 VM 생성·적재, 첫 실행, 같은 VM의 두 번째 실행을 구분했다. 시간은 **중앙값 / p95**이며 단위는 ms다. 모드 순서를 교대하고 매회 바이트코드 해시와 두 번의 출력을 검증했다. 계수는 별도 실행에서 얻었다.

| 입력 | 모드 | 컴파일 | 생성·적재 | 첫 실행 | 재실행 | 실행 명령 | 스필 | ARC 증가/감소 | 할당/반납 |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 정수 루프 | 0-stack | 29.643 / 56.952 | 0.819 / 0.904 | 7.750 / 9.278 | 7.710 / 9.627 | 1,704,020 | 43 | 0/0 | 1/1 |
| 정수 루프 | 2-linear | 27.772 / 40.810 | 0.679 / 0.868 | 2.869 / 3.321 | 2.840 / 3.177 | 770,093 | 0 | 0/0 | 1/1 |
| 0·짝수·홀수 | 0-stack | 25.504 / 43.737 | 0.805 / 0.892 | 8.198 / 9.183 | 8.190 / 8.746 | 1,800,191 | 33 | 0/0 | 0/0 |
| 0·짝수·홀수 | 2-linear | 25.921 / 42.269 | 0.716 / 0.822 | 3.288 / 3.711 | 3.307 / 3.913 | 860,124 | 0 | 0/0 | 0/0 |
| ARC 자기 대입 | 0-stack | 27.830 / 87.206 | 1.142 / 1.329 | 0.175 / 0.207 | 0.163 / 0.203 | 27,747 | 68 | 768/640 | 128/128 |
| ARC 자기 대입 | 2-linear | 28.156 / 45.808 | 0.943 / 1.409 | 0.102 / 0.283 | 0.089 / 0.095 | 15,828 | 0 | 256/128 | 128/128 |

이 표는 이 PC와 세 입력의 결과다. 최적화 기본값 변경의 근거로 일반화하지 않는다.

## 재현 정보

[실행 순서](../test/backend/README.md)를 따라 구성별로 ARC 계측기와 호스트를 빌드한다. 이 검증에서는 `test/tmp/ancestor-before`의 구성별 `dvm/0-stack` 기준과 `test/tmp/ancestor-snapshots`를 사용했다. 보관된 비교 결과가 없는 환경에서는 수정 전 소스로 먼저 기준을 만든다. 원본 비교와 추가 검사를 모두 보존한다.

~~~powershell
python test/backend/suite.py --bin x64Debug x64Release Win32Debug Win32Release --baseline test/tmp/ancestor-before --reference dvm/0-stack --snapshots test/tmp/ancestor-snapshots --out test/tmp/full-run --jobs 5
python test/backend/audit_matrix.py --full test/tmp/full-run --toolset v143 --report test/tmp/verified.json
foreach ($cfg in 'x64Debug','x64Release','Win32Debug','Win32Release') {
    python test/backend/acceptance.py --bin $cfg --group all --all-modes --arc-probe "test/tmp/arc-probe/$cfg/probe.exe" --out "test/tmp/check-$cfg"
}
python test/backend/embedding.py --bin x64Debug x64Release Win32Debug Win32Release --out test/tmp/host-run
python test/backend/bench_embed.py --out test/tmp/bench-run --samples 30 --warmup 3
~~~

[SHA-256 기록](dumlet-next-development-hashes.json)은 구성별 도구, 기준 manifest와 결과, 입력 및 라이브러리, 새 검수 소스, 호스트와 측정 입력의 식별값을 담는다. 입력과 라이브러리는 경로별 해시 사전을 키 순서로 정렬한 JSON, 기준 결과는 파일명 순으로 이어 붙인 result.json의 해시다.
