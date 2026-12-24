# 기존 엔진 프로젝트 이전

[시작하기](2026-12-16_Dumlet_표준_라이브러리_1.0_사용_안내_completed.md) · [배포 스크립트](../../copy_to_engine.bat) · [배포 검사](../../test/backend/cutover.py)

## 설치

Debug·Release의 x64와 Win32 빌드가 준비된 저장소 루트에서 빈 목적지 경로를 지정한다. 기존 파일에 덮어쓰지 않으려면 새 폴더에 먼저 배포한다.

```powershell
.\copy_to_engine.bat test\tmp\engine-stage
```

인자를 생략하면 기존 기본 경로인 형제 프로젝트 `engine-wrapper-cpp\dvm`에 복사한다. 배포 전에 표준 모듈 이름이 대소문자만 다른 경우까지 검사한다. 아래 명령은 배포 폴더에서 자체 작성한 `game.dum`을 실행하는 예다.

```powershell
.\dumlet\dl.exe -I script/stdlib game.dum -o game
.\dumlet\dvm.exe game.vm
```

| 경로 | 대상 |
| --- | --- |
| `script/stdlib` | 새 표준 모듈 전체. 하위 폴더를 펼쳐 한 곳에 복사한다. |
| `script/lib` | 기존 `List`, `list_arc`, 엔진 `ffi` 및 공용 `boxing`, `refcnt` |
| `stdlib/core` (저장소) | 공용 두 모듈의 원본. 두 배포 경로 모두 여기서 복사한다. |

기존 테스트가 `test/lib`만 지정할 수 있도록 공용 모듈의 호환 복사본을 남겼다. 원본을 변경할 때는 두 파일을 각각 `test/lib`에도 복사한다. [표준 검사](../../test/stdlib/run.py)가 SHA-256 일치를 확인한다.

## 이전 순서

1. **가져올 이름을 결정한다.** 컴파일러는 `-I` 순서에서 처음 찾은 파일을 사용하고 같은 모듈 이름은 한 번만 읽는다. 기존 ARC 프로젝트는 `import list_arc;`와 `-I script/lib`를 유지할 수 있다. 새 리스트로 전환할 때는 해당 선언을 `import List;`로 바꾸고 `script/stdlib`을 `script/lib`보다 먼저 지정한다. 같은 프로그램에 두 `List` 정의를 섞지 않는다. `Algorithms`와 `Stack`은 표준 `List`에 의존한다.
2. **저장소 접근을 교체한다.** [Object.dum](../../test/Engine/engine/Object.dum)처럼 `i < list.GetSize()` 범위에서 `list.GetOr(i, null)`로 참조를 조회한다. 기존 [list_arc](../../test/lib/list_arc.dum)에도 이 메서드를 추가했다. 정수 목록은 `GetOr(i, -1)` 등 적절한 대체값을 준다. 내부 배열에 직접 쓰던 코드는 `Set`을 사용한다.
3. **객체 삭제 책임을 확인한다.** [이전 수동 리스트](../../test/lib/List.dum)는 소멸할 때 각 원소를 삭제했다. 새 목록을 쓰면 호출자가 객체의 수명을 관리한다. 중복 참조가 있으면 마지막 사용 후 한 번만 삭제한다. ARC는 `import refcnt;`와 양쪽의 `-r`을 유지하고 부모와 자식 등 순환 참조를 끊는다.
4. **엔진 벡터를 선택한다.** 기존 [Vector3](../../test/Engine/engine/Vector3.dum)는 생성·소멸 메시지와 `Sum`, 성분별 `Mul`·`Div`가 있다. 이를 유지하려면 엔진 폴더를 표준 경로보다 먼저 지정한다. 표준 모듈의 `Add`는 합을, `Scale`은 스칼라 곱을 구한다. 성분별 곱셈과 나눗셈은 따로 구현해야 한다. `ffi`를 사용하는 프로젝트에는 `script/lib`도 남긴다.

예를 들어 엔진의 벡터와 새 리스트를 조합하려면 `-I sample -I sample/engine -I sample/toolcomponents -I script/stdlib -I script/lib` 순서로 지정한다. [배포 검사](../../test/backend/cutover.py)는 이렇게 구성한 `Application`과 기존 `list_arc` 구성을 모두 초기화한다. 네이티브 장면 생성 및 렌더링은 별도 엔진 호스트가 필요하다.

## 같은 VM에서 두 번 실행

`-t`로 같은 프로그램을 두 번 호출한다. [전역 상태 유지 예제](../../test/stdlib/integration/repeat_once.dum)는 드라이버에도 `-c`를 지정해 첫 호출에서만 전역 리스트를 만든다. 첫 호출은 `01` 세 번, 다음 호출은 `0123` 세 번 출력한다. [재초기화 예제](../../test/stdlib/integration/repeat_reset.dum)는 `-c`를 생략하고 매번 빈 리스트에서 시작해 `S0V7S0V7`을 출력한다. 수동 관리에서는 마지막 사용 시점에 맞춰 전역 객체를 해제한다.
