# Dumlet Reflection 1.0 구현과 검증 결과

**검증일** 2026-12-16 · [개발 계획](2026-12-16_Dumlet_Reflection_1.0_개발계획_completed.md) · [문법](2026-12-12_Dumlet_문법_completed.md#식과-우선순위) · [실행 예제](../test/reflection/ok/player.dum)

`Character actor = new Player()`일 때 **`actor is Character`와 `actor is Player`는 모두 참**이다. `actor.GetType()`은 `typeof(Player)`와 같고 `typeof(Character)`와 다르다. 계획의 첫 예제는 `Character Player Player`를 출력한다.

| 목적 | 표현식 | 주의할 점 |
| --- | --- | --- |
| 상속·구현 관계 확인 | `actor is Character` | 왼쪽을 한 번 평가한다. `null`이면 거짓이다. |
| 타입 이름으로 조회 | `typeof(Character)` | 객체를 생성하지 않는다. 변수나 식을 인자로 받을 수 없다. |
| 실제 타입 조회 | `actor.GetType()` | `null`이면 파일·행·열과 함께 오류를 보고하고 프로세스가 코드 73으로 종료한다. |
| 이름과 일치 여부 확인 | `actual.Name`, `actual == typeof(Player)` | `Name`은 읽기 전용 문자열이다. `==`와 `!=`는 같은 프로그램 안에서 타입 ID를 비교한다. |

## 기존 코드 옮기기

구현 전에는 `instanceof` 구문이 파싱된 뒤 미지원 진단을 냈다. `is`는 구문 오류였고 `typeof`와 `GetType`은 일반 이름으로 해석했다. 이제 옛 표기는 `replace 'instanceof' with 'is'`로 교체 방법을 알려 준다.

- 내장 타입 선언 `Type actual = actor.GetType();`은 `type actual = actor.GetType();`으로 옮긴다. 대문자 `Type`은 이제 [사용자 정의 클래스 이름](../test/reflection/ok/names.dum)으로 쓸 수 있다. 선언 없이 예전 표기를 사용하면 컴파일러가 소문자 `type`을 안내한다.
- `is`, `type`, `typeof`를 식별자로 썼다면 이름을 바꾼다. 예를 들어 `ObjectType type`을 `ObjectType objectType`으로 변경한다. `isReady`, `typeName`, `typeofValue`는 그대로 쓴다.
- 매개변수가 없는 인스턴스 메서드 `GetType()`을 정의할 수 없다. 전역 함수 `GetType()`과 `GetType(int)` 같은 메서드는 유지된다.
- `is`는 관계 연산 뒤, 동등 비교 앞에서 계산한다. `x is A == true`는 `(x is A) == true`다. `x is A is B`와 `x is A a`는 허용하지 않는다. 검사 후에도 변수의 선언 타입은 같다.

## 타입과 메모리

- `typeof`는 `int`, `float`, `bool`, `string`, `object`, 클래스, 인터페이스, 배열과 구체화된 제네릭을 지원한다. `is`와 `GetType()`은 객체 참조에 한정한다. 자동 박싱은 없으며 `string`과 `String`은 구분한다. `void`, 열거형, 클로저 타입, `type` 자체와 열린 제네릭은 조회 대상에서 제외한다.
- [IR 생성기](../dumlet/backend/lowering/AstLowerer.cpp)는 특수화된 타입 이름을 기준으로 한 번씩 등록한다. `List<int>`와 `List<float>`는 서로 다른 ID를 쓴다. 배열은 길이를 제외하고 원소 타입과 차수로 구분한다. 연속 배치한 다차원 배열의 [행을 직접 조회할 때](../test/reflection/ok/rows.dum)는 인덱스를 평가한 뒤 이미 아는 행 타입을 사용한다.
- `type`은 4바이트 값이다. 복사와 비교에 게스트 객체 할당이나 참조 수 변경이 없다. `Name`은 [String 1.0](2026-12-16_Dumlet_String_1.0_검증_결과_completed.md)의 문자열 저장소에 복사하므로 원래 객체를 해제한 뒤에도 사용할 수 있다.
- 클래스와 배열의 할당 시점에 기존 객체 헤더의 `-8` 위치에 ID를 쓴다. 부모 생성자 안에서도 실제 자식 타입을 읽는다. 인터페이스 참조는 `live_block`이 검증한 원래 객체를 기준으로 조회한다. 참조 수와 가상 함수 테이블 위치는 유지했다.
- 리플렉션을 사용하는 프로그램은 헤더가 필요한 객체를 보호하기 위해 ARC의 객체 스택 할당 최적화를 보수적으로 끈다. 이 때문에 일부 객체의 힙 할당이 늘 수 있다. 수동 관리에서는 `new`로 만든 임시 객체를 `is` 또는 `GetType()`으로 직접 검사하면 검사 직후 정리한다. 변수로 보관한 객체는 기존처럼 직접 해제한다.

### VM 형식과 호환성

기존 `.type`은 함수 표기에 쓰인다. [출력부](../dumlet/backend/dvm/Dvm.cpp)는 타입 표가 필요할 때 `.text` 앞에 다음 형식을 쓴다. ARC에서는 `!arc_v2` 바로 뒤에 둔다. 아래는 [인터페이스 예제](../test/reflection/ok/interfaces.dum)의 표다.

```text
.reflection 1 5 72
1 o 0 0 object
2 c 1 0 Base
3 i 1 0 Left
4 i 1 0 Right
5 c 2 2 3 4 Both
```

첫 줄은 버전, 행 수, 본문의 바이트 수다. 각 행에는 ID, 종류(`o` object, `p` 기본 타입, `c` 클래스, `i` 인터페이스, `a` 배열), 부모 ID, 인터페이스 개수와 ID 목록, UTF-8 이름이 온다. 부모와 인터페이스는 먼저 등록한다. [로더](../dvm/dvm_reflection.inc)는 길이, 순번, 종류, 이름과 참조 범위를 검사하며 앞선 행만 참조하도록 해 순환을 차단한다.

ID는 VM별로 1부터 시작하고 0은 미등록 값이다. 로더는 최대 65,535행을 허용한다. 프로그램 밖에 ID를 저장하거나 다른 VM의 ID와 비교하면 안 된다. 기존 타입 표 없는 `.vm`은 그대로 실행된다. 새 타입 표를 포함한 파일은 새 DVM과 함께 배포한다. `.obj.json`은 필요 없다.

## 검증 결과

### `type` 키워드 전환

- 소문자 `type`으로 변경한 [리플렉션 검사](../test/reflection/run.py) 2,520건이 36개 환경에서 모두 통과했다. 일반 식별자 `Type`을 클래스 이름으로 선언하고 같은 프로그램에서 `type` 값을 필드와 배열에 저장하는 사례도 포함한다.
- x64와 Win32의 Debug·Release에서 각각 렉서 6건, 파서 21건과 문법 검사 189건이 통과했다. 어휘 규칙은 `TYPE`을 포함해 149개다. [파서 검사](../test/frontend/parser_test.py)에서 예약어를 이름으로 쓴 선언과 예전 `Type` 표기의 진단도 확인했다.
- [엔진 예제](../test/Engine/engine/Object.dum)의 매개변수를 `objectType`으로 바꾼 뒤 `lib_engine_01.dum`을 36개 환경에서 다시 실행했다. 컴파일은 성공했고, 기대한 `hello`가 출력되지 않는 기존 차이는 그대로였다.
- x64 Debug의 O0/stack에서 기존 159개 입력을 다시 실행했다. 151개가 통과했고, 이전 실행과 비교해 단계·종료 코드·표준 출력·오류가 달라진 입력은 없었다.

### Reflection 1.0 최초 검증 (`abe7c1f`)

x64와 Win32의 Debug·Release 각각에서 기본 모드와 O0·SSA 왕복·O1·O2의 stack·linear 조합을 실행했다. 빌드 4개와 모드 9개를 조합한 총 36개 환경이다.

| 검사 | 한 환경에서 통과 | 전체 통과 |
| --- | ---: | ---: |
| [리플렉션](../test/reflection/run.py) | 70/70 | 2,520/2,520 |
| [문자열](../test/string/run.py) | 78/78 | 2,808/2,808 |
| [표준 라이브러리](../test/stdlib/run.py) | 50/50 | 1,800/1,800 |
| [교차 문법](../test/backend/acceptance.py) | 44/44 | 1,584/1,584 |
| [추가 ABI 등](../test/backend/suite.py) | 20/20 | 720/720 |
| [기존 회귀](../test/backend/audit_matrix.py) | 151/159 | 5,436/5,724 |

**기존 실패 8건은 [String 1.0 기준](2026-12-16_Dumlet_String_1.0_검증_결과_completed.md)과 입력 및 실패 원인이 같았다.** 컴파일 거부 3건(`error_03`, `return_01`, `lib_list_01`), 출력 차이 4건(`lib_engine_01`, `lib_list_05`, `new_01`, `new_02`), 기대값 부재 1건(`test_fail_test`)이다. 컴파일 거부와 출력 차이는 각 모드에서 이전 실행의 종료 코드와 표준 출력·오류가 모두 일치했다. [원인별 설명](stdlib/2026-12-15_표준_라이브러리_1.0_검증_결과_completed.md#이전-기준과의-비교)도 참조한다.

리플렉션 입력 35개를 수동 관리와 ARC로 각각 실행했다.

- 정상 입력 14개를 실행한 1,008건은 기대 출력과 일치했다. [힙 계측기](../test/backend/arc/heaps.py)로 다시 실행해 객체와 문자열 각각의 할당·해제 수가 같고 잔여량과 잘못된 반납이 0임을 확인했다. [반복 실행](../test/reflection/ok/repeat_once.dum)은 `-c -t`에서 `Marker1Marker2`를 출력했다.
- 컴파일 거부 20개를 실행한 1,440건은 진단의 파일명·행·열 범위와 메시지, 종료 코드 1, VM 파일 미생성을 확인했다. 의미 오류 입력은 파싱 성공도 확인했다.
- [빈 참조](../test/reflection/runtime/null.dum) 72건은 표준 출력 없이 코드 73으로 종료했다. 수동 관리에서는 `null.dum:5:19: DVM reflection error: GetType on null`을 출력했다. ARC 입력은 첫 줄에 `import refcnt;`가 추가되어 6행으로 보고했다.

[통합 검사](../test/reflection/integration.py)는 x64 Release에서 다음 결과를 확인했다.

| 조건 | 확인한 결과 |
| --- | --- |
| 구형 파일과 디버그 정보 | [String 1.0에서 생성한 string_01.vm](../test/reflection/legacy.vm.txt)은 `mymy`를 출력했다. `-d` 사용 여부와 관계없이 `.vm`만 복사한 인터페이스 예제는 `LRBoth`를 출력했다. |
| 손상된 타입 표 16개 | 버전·길이·숫자·종류·이름 오류, 잘못된 ID, 순환 및 범위 밖 참조 등을 각각 별도 프로세스에서 검사했다. 모두 게스트 출력 없이 해당 오류와 코드 73을 반환했다. |
| [두 VM과 블록 재사용](../test/reflection/host.c) | 같은 ID 2를 다르게 정의한 두 프로그램을 번갈아 실행하면 `Alpha Beta Alpha Beta`를 출력한다. 같은 주소를 재할당했을 때 ID가 0으로 초기화되고, ID 3을 기록한 뒤 2로 검사하면 거짓이다. |

네 빌드의 문법 검사 189건과 프런트엔드 검사 43건, 기존 구문 스냅샷 비교가 각각 통과했다. 기존 문자열 호스트 검사와 배포 검사도 통과했다. [PR 워크플로](../.github/workflows/compiler.yml)는 기존 Windows 작업에 대표 입력 6개만 추가했다. 수동 관리와 ARC, O0/stack과 O2/linear를 조합한 24건을 로컬에서 확인했다.

## 재현 방법

[빌드 안내](../README.md#빌드와-실행)에 따라 네 구성을 준비한다. 검증에는 Visual Studio 2022의 v143 도구 집합을 사용했다. 각 명령의 출력은 새 경로로 지정한다. 저장소 루트에서 x64 Native Tools 명령 프롬프트로 다음을 실행한다.

```bat
call test\backend\arc\build_probe.cmd x64Debug
call test\backend\arc\build_probe.cmd x64Release
python test\reflection\integration.py --out test\tmp\r1\host
python test\string\host\run.py --out test\tmp\r1\string-host
python test\backend\cutover.py --root . --report test\tmp\r1\tools.json
```

x86 Native Tools 명령 프롬프트에서 Win32 계측기를 만든다.

```bat
call test\backend\arc\build_probe.cmd Win32Debug
call test\backend\arc\build_probe.cmd Win32Release
```

PowerShell에서 빠른 검사와 전체 검사를 실행한다. 개별 입력을 다시 확인할 때는 `test/reflection/run.py`에 `--case interfaces`처럼 확장자 없는 이름을 지정한다.

```powershell
python test/backend/acceptance_tests.py
python test/reflection/run.py --bin x64Debug --probe test/tmp/arc-probe/x64Debug/probe.exe --out test/tmp/r1/quick
$builds = 'x64Debug','x64Release','Win32Debug','Win32Release'
foreach ($b in $builds) {
    $probe = "test/tmp/arc-probe/$b/probe.exe"
    python test/reflection/run.py --bin $b --out "test/tmp/r1/reflection/$b" --all-modes --jobs 2 --probe $probe
    python test/string/run.py --bin $b --out "test/tmp/r1/strings/$b" --all-modes --jobs 2 --seed 704 --probe $probe
    python test/stdlib/run.py --bin $b --out "test/tmp/r1/stdlib/$b" --all-modes --jobs 2 --seed 704 --probe $probe
    python test/backend/acceptance.py --bin $b --out "test/tmp/r1/acceptance/$b" --all-modes --group all --arc-probe $probe
}
```

최초 검증의 기존 회귀 비교에는 [String 1.0 검증](2026-12-16_Dumlet_String_1.0_검증_결과_completed.md#재현-방법)에서 보관한 구성별 `dvm/0-stack` 결과와 [기존 구문 스냅샷](stdlib/2026-12-15_표준_라이브러리_1.0_검증_결과_completed.md#재현-방법)을 썼다. 다른 경로에 보관했다면 `--baseline`과 `--snapshots`를 맞춰 준다. 키워드 전환 후에는 `Object.dum`의 해시가 달라졌다. 위 최초 검증의 전체 회귀 비교를 그대로 재현하려면 `abe7c1f`의 소스와 엔진 예제를 함께 사용한다.

```powershell
python test/backend/suite.py --bin $builds --baseline test/tmp/str1/final --reference dvm/0-stack --snapshots test/tmp/std1/syntax --out test/tmp/r1/full --jobs 3
python test/backend/audit_matrix.py --full test/tmp/r1/full --toolset v143 --report test/tmp/r1/audit.json
```

`manifest.json`에서 도구와 입력의 해시를 확인한다. `summary.json`에는 모드별 검사 결과가, 개별 입력 폴더에는 `result.json`과 검사 종류에 따라 `heap.json` 또는 `runtime.json`이 남는다.
