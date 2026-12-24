# Dumlet 문법과 문서 검사

[공식 EBNF](../../GRAMMAR.md) · [ANTLR 4 문법](../../dumlet.g4) · [언어 사용법](../../LANGUAGE.md) · [실행 예제](../../EXAMPLES.md)

저장소 루트에서 Python 3.9 이상을 사용한다. Linux에서 `make test-docs`는 컴파일러와 DVM을 준비한 뒤 아래 두 검사를 순서대로 실행한다.

```bash
make test-docs
# 개별 검사
python3 test/grammar/run.py out/dumletc
python3 test/grammar/docs.py --bin out
```

Windows에서는 [빌드](../../README.md#windows)한 뒤 같은 폴더에 `dumlet.exe`와 `dvm.exe`가 있는지 확인한다.

```powershell
python test/grammar/run.py x64Debug/dumlet.exe
python test/grammar/docs.py --bin x64Debug
python test/grammar/run.py x64Release/dumlet.exe --section declarations expressions
python test/grammar/run.py Win32Debug/dumlet.exe --section lexical
```

## ANTLR 4 문법 동기화

[GRAMMAR.md](../../GRAMMAR.md)의 `ebnf` 블록을 수정하고 [생성기](sync_antlr.py)로 [dumlet.g4](../../dumlet.g4)를 갱신한다. 파일을 직접 고치면 다음 생성 때 덮어쓴다. [표기 차이](../../GRAMMAR.md#antlr-4로-읽기)와 절별 주석은 생성기에서 관리한다.

```bash
python3 test/grammar/sync_antlr.py --write
python3 test/grammar/sync_antlr.py
make test-docs
```

`--write`를 생략하면 파일을 쓰지 않고 차이만 보고한다. `run.py`와 이를 호출하는 `make test-docs`도 같은 검사를 수행한다. 여기까지는 Java가 필요하지 않다.

실제로 ANTLR 파서를 생성해 대조하려면 JDK의 `java`, `javac`를 PATH에 추가하고 ANTLR 4 complete JAR의 경로를 지정한다. Linux에서 JDK 21과 ANTLR 4.13.2로 확인했다.

```bash
python3 test/grammar/verify_antlr.py out/dumletc --jar /path/to/antlr-4.13.2-complete.jar
```

```powershell
python test/grammar/verify_antlr.py x64Debug/dumlet.exe --jar C:\tools\antlr-4.13.2-complete.jar
```

[대조 스크립트](verify_antlr.py)는 임시 폴더에 Java 렉서와 파서를 생성하고 [검사 코드](CheckAntlr.java)와 함께 컴파일한다. `test/`, `stdlib/`, `samples/`의 소스와 선언·표현식·플래그 검사 및 안내서의 인라인 예제를 사용한다. 오류 예제도 포함한다.

- `compilationUnit`에서 입력 끝까지 읽은 결과를 EBNF의 구문 허용 여부와 비교한다. 예를 들어 숫자 범위 초과와 중복 `default`는 양쪽 문법에서 모두 읽을 수 있다. C++ 컴파일러가 내는 추가 진단은 `run.py`로 확인한다.
- C++의 `--dump-tokens`와 토큰 종류, 표기, 행과 열을 대조한다. 문맥 키워드, 파일 첫 BOM과 입력 끝 표기를 맞춘다. C++ 렉서가 토큰을 반환하기 전에 거부하는 `instanceof`는 ANTLR에서도 거부되는지 확인한다.

## 검사 범위

| 검사 | 입력 수 | 규칙 수 | 주요 검증 대상 |
| --- | ---: | ---: | --- |
| [선언·타입](declarations.py) | 170 | 69 | 모듈, 타입, 생성자, 제네릭, 인터페이스, 비동기 선언, 컴퓨트 특성, 배열 초기화, 리터럴 범위, 연산자 재정의 |
| [문장·표현식](expressions.py) | 108 | 57 | 제어 흐름, 우선순위, 캐스트, 대입, 클로저와 `await` 문맥, 배열 시그니처, 호출, 생성과 해제 |
| [어휘](lexical.py) | 41 | 151 | 예약어, 문맥 키워드, 구분 기호, 리터럴, UTF-8, 주석과 진단 위치 |
| [열거형 플래그](flags.py) | 23 | 위 규칙 조합 | 상수 계산, 마스크, 명시적 변환, 전역 초기화, 비트 연산의 타입 오류 |

[실행기](run.py)와 [EBNF 검사기](ebnf.py)는 다음 항목을 확인한다.

1. 문서의 모든 `ebnf` 블록에서 규칙을 읽는다. 중복 정의, 미정의 참조, 시작 규칙 `compilationUnit`에서 도달할 수 없는 구문 규칙을 찾는다. [Token.h](../../dumlet/frontend/Token.h)의 토큰 종류와 [Lexer.cpp](../../dumlet/frontend/Lexer.cpp)의 고정 토큰 이름·표기도 대조한다. 입력 끝의 `End`에는 `EOF`가 대응한다.
2. 구문 규칙의 각 이름은 적어도 한 개의 AST 생성 성공 사례에 연결되어야 한다. 오류 사례에만 적은 이름은 집계하지 않는다. 어휘 사례는 토큰 종류, 표기, 소스 위치와 오류 위치를 확인한다.
3. 어휘 규칙으로 토큰 표기를 검사한다. 구문 규칙의 선택, 그룹과 반복을 전개한 뒤 파서가 받아들인 소스와 보조 모듈의 `--dump-tokens` 전체가 EBNF로 읽히는지 검사한다.
4. [문서 검사기](docs.py)는 안내서 예제를 검사한 뒤 `test/`, `stdlib/`, `samples/`의 `.dum`을 대조한다. 생성물인 `tmp/`는 제외한다. 렉서 전용 조각, 구문 오류, 모듈 누락처럼 `--parse-only`가 거부해야 하는 파일은 `PARSE_FAILURES`와 일치해야 한다. 구문을 통과하고 의미 검사에서 실패하는 입력은 EBNF 대조 대상에 포함한다.

이 검사는 문서가 실제 입력을 빠뜨린 경우를 찾아낸다. EBNF가 허용하는 모든 입력을 컴파일러도 받아들인다는 증명은 아니다. 문맥 키워드, 캐스트 판별, 중복 레이블처럼 추가 조건이 있는 구문은 [명세의 설명](../../GRAMMAR.md#표기와-적용-범위)과 실제 AST, 성공·실패 사례를 함께 확인한다.

[중첩 프로그램](../nested/README.md)이나 셰이더를 생성했다면 출력 디렉터리를 추가로 지정할 수 있다. `--corpus`로 지정한 디렉터리는 모든 하위 `.dum`을 읽고 파서가 수락한 파일과 거부한 파일의 수를 따로 출력한다. `repaired.dum`도 한 파일로 집계한다.

```bash
python3 test/grammar/docs.py --bin out --corpus /path/to/nested-run /path/to/vulkan-run
```

## 문서 예제 작성

루트의 [README](../../README.md), [언어 사용법](../../LANGUAGE.md), [표준 라이브러리](../../STDLIB.md), [실행 예제](../../EXAMPLES.md), [문법 명세](../../GRAMMAR.md), [AI 작업 안내](../../AGENTS.md)를 검사한다. 독립적으로 컴파일할 수 있는 코드는 `dum` 블록에 쓰고 바로 앞줄에 HTML 주석으로 JSON을 넣는다.

````markdown
<!-- dumlet {"output":"42","args":["-I","test/test_import"]} -->
```dum
import hello;
int main() {
    printf("%d", sum(20, 22));
    return 0;
}
```
````

- `output`은 UTF-8 표준 출력 전체다. 줄바꿈과 공백을 포함해 비교한다. 출력이 없으면 빈 문자열을 지정한다.
- 컴파일 오류 예제에는 `output` 대신 `"error":"await requires a Task"`처럼 기대하는 진단의 일부를 지정한다. 종료 코드 1, 해당 진단, VM 파일 미생성을 모두 확인한다.
- 선택 항목 `args`에는 저장소 루트 기준의 `-I` 경로와 ARC 옵션 `-r`을 쓴다. ARC는 DVM에도 적용한다. 시각을 고정하려면 `"vm_args":["--async-clock=test/async/traces/attack_pair.clock"]`을 지정한다.
- 셸 명령, 링크된 별도 파일, DVM 이외의 대상은 이 코드 블록 검사의 실행 범위에 포함되지 않는다. 해당 문서의 대상별 명령으로 확인한다.

## 구문 사례 작성

선언과 문장 검사의 `CASES`에는 이름, 규칙 목록과 입력을 지정한다. 짧은 사례는 `source`, 여러 줄의 예제는 `file`에 상대 경로를 쓴다. `imports`에는 같은 폴더의 보조 모듈을 나열한다. 각 예제는 별도의 임시 폴더에서 검사한다.

- `ast`는 `--dump-ast`의 JSON에서 확인할 노드와 속성이다.
- `output`은 컴파일 후 실제 VM에서 확인할 표준 출력이다. [선언 예제](declarations/), [문장 예제](expressions/), [플래그 예제](flags/)와 짧은 인라인 입력을 함께 실행한다.
- `error`는 잘못된 구문을 `--parse-only`로 읽었을 때 기대하는 진단이다.
- `unsupported`는 구문 분석을 통과하지만 일반 컴파일이 거부해야 하는 구문이나 의미 오류의 진단이다. 이 경우 VM 파일이 남아도 실패한다.

프로세스 시작 실패, 시간 초과, 비정상 종료는 기대한 진단을 대신할 수 없다.
