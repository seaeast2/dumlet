# Dumlet ARC 테스트

검사 대상은 `import refcnt;`와 컴파일·실행 양쪽의 `-r`을 사용하는 프로그램이다. 컴파일러와 VM의 동작을 조사한 결과는 [ARC 조사 보고서](../../../docs/dumlet-arc-investigation.md)에 정리했다. 이 모음은 정상 동작과 현재 결함을 함께 재현하므로 별도 실행한다. 모든 명령은 저장소 루트에서 실행하며 `--out`은 실행마다 새 디렉터리를 지정한다.

## 1. 현재 대입 문법 확인

```powershell
python test/backend/arc/conditions.py --bin x64Debug x64Release Win32Debug Win32Release --out test/tmp/conditions-current
```

[conditions.py](conditions.py)는 ARC를 켜고 끈 상태에서 18개 입력을 각각 검사한다. 대입문을 본문에 쓴 예제와 `for` 선언을 사용한 예제는 실제로 실행한다. 현재 지원하지 않는 대입식은 `--parse-only`와 일반 컴파일에서 오류의 종류, 행과 열, VM 파일 미생성을 확인한다. 테스트 데이터의 `@`는 예상 오류 위치를 표시하며 소스 파일에는 들어가지 않는다.

## 2. 수명과 해제 검사

```powershell
python test/backend/arc/run.py --bin x64Debug --out test/tmp/arc-output
```

| 샘플 | 수 | 확인할 동작 |
| --- | ---: | --- |
| [기본 대입](basics/) | 12 | 자기 대입, 마지막 참조, 별칭, 교체, 스코프, 일괄·반복 해제 |
| [제어 흐름](flow/) | 14 | 조건, 단락 평가, 반복문, `continue`, `break`, `return` |
| [소유 관계](owners/) | 14 | 배열 원소, 필드, 상속, 전역 변수, 순환을 끊은 뒤의 해제 |
| [함수 호출](calls/) | 15 | 인자와 임시 객체, 재귀, 반환, 클로저, 연산자 |

`--groups flow owners` 등으로 그룹을 제한할 수 있다. [run.py](run.py)는 `dumlet.exe`를 직접 실행하며 `--verify-ir`를 사용한다. 각 파일의 `>>> ... <<<`는 올바른 출력의 기대값이다. 참조 수, 소멸 순서 또는 호출 횟수 중 하나라도 다르면 실패한다. 컴파일 제한 시간은 15초다. 오류나 시간 초과가 있어도 나머지 샘플을 계속 검사한다. 결함을 감추는 예외 목록은 없으며 하나라도 실패하면 종료 코드는 1이다.

현재 Debug 빌드로 [this를 캡처하는 클로저](calls/call_closure_receiver.dum)를 컴파일하면 `ClosureResolver.cpp`의 단언 오류로 Visual C++ 대화상자가 나타날 수 있다. 실행 도구는 제한 시간이 지나면 해당 컴파일을 종료하고 실패로 기록한다.

## 3. 실제 VM 힙 반납 확인

먼저 `dumlet.sln`을 빌드한다. 해당 플랫폼의 Visual Studio 개발자 명령 프롬프트에서 [build_probe.cmd](build_probe.cmd)를 실행한다.

```bat
rem x64 developer prompt
test\backend\arc\build_probe.cmd x64Debug
test\backend\arc\build_probe.cmd x64Release
rem x86 developer prompt
test\backend\arc\build_probe.cmd Win32Debug
test\backend\arc\build_probe.cmd Win32Release
```

```powershell
python test/backend/arc/run.py --bin x64Debug x64Release Win32Debug Win32Release --modes default 2-linear --probe --out test/tmp/arc-matrix
```

`--probe`를 추가하면 일반 DVM에서 실행한 바이트코드를 [테스트용 DVM](probe.c)에서 한 번 더 실행한다. 원본 DVM의 할당·반납 함수에 계수기를 연결하고, 주소의 재사용과 이미 반납한 주소의 중복 반납을 구분한다. 유효하지 않은 반납을 감지하면 그 요청을 중단한다. VM의 전체 메모리 공간을 프로세스 종료 시 반환하는 일은 개별 블록의 반납으로 세지 않는다. 힙 계수는 VM 블록을 대상으로 하며 호스트 프로그램의 메모리 사용량 전체를 측정하지 않는다.

- `matrix.json`과 각 빌드·모드의 `summary.json`에 사례별 결과를 남긴다.
- 각 사례의 `result.json`, `compile.*`, `execute.*`, `ir/lowered.txt`에서 명령과 실행 결과, 삽입한 참조 연산을 확인한다.
- `heap.json`은 총 할당 `alloc`, 총 반납 `free`, 마지막 미반납 `live`, 동시 사용 최대치 `peak`, 유효하지 않은 요청 `invalid`를 기록한다. 컴파일이 실패하면 이 파일은 생성되지 않는다.

## 4. 대입식 실험 재현

x64 Debug 빌드 후 x64 Visual Studio 개발자 PowerShell에서 실행한다. [build_candidate.ps1](build_candidate.ps1)은 `test/tmp`에 복사한 파일만 변경하고 기존 오브젝트에 다시 링크한다. RapidJSON 경로가 필요한 환경에서는 `-RapidJsonIncludeDir`로 지정한다.

```powershell
.\test\backend\arc\build_candidate.ps1
.\test\backend\arc\build_candidate.ps1 -RetainFirst
python test/backend/arc/conditions.py --bin x64Debug --candidate test/tmp/arc-poc/candidate.exe --out test/tmp/conditions-parser
python test/backend/arc/conditions.py --bin x64Debug --candidate test/tmp/arc-retain/candidate.exe --out test/tmp/conditions-retain
python test/backend/arc/run.py --bin x64Debug --candidate test/tmp/arc-poc/candidate.exe --probe --out test/tmp/lifetime-parser
python test/backend/arc/run.py --bin x64Debug --candidate test/tmp/arc-retain/candidate.exe --probe --out test/tmp/lifetime-retain
```

첫 번째 변형은 파서의 대입식 허용 가능성을 확인한다. 두 번째 변형은 대입 시 오른쪽 값을 먼저 확보한 뒤 이전 참조를 반납한다. `conditions.py --candidate`는 실행 가능한 17건의 출력과 객체를 조건으로 직접 쓰는 한 건의 타입 오류를 확인한다. 두 실험은 문법 허용 범위를 넓혀 가능성을 확인하는 용도다. 배포용 문법과 전체 수명 규칙은 별도로 결정해야 한다.
