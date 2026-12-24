# Dumlet 문법 검사

저장소 루트에서 실행한다. 기본 컴파일러는 `x64Debug/dumlet.exe`이며 실행 예제에는 같은 폴더의 `dvm.exe`가 필요하다.

```powershell
python test/grammar/run.py
python test/grammar/run.py x64Release/dumlet.exe --section declarations expressions
python test/grammar/run.py Win32Debug/dumlet.exe --section lexical
```

| 검사 | 입력 수 | 규칙 수 | 주요 검증 대상 |
| --- | ---: | ---: | --- |
| [선언·타입](declarations.py) | 66 | 67 | 여러 모듈, 제네릭, 클래스와 인터페이스, 열거형, 배열, 클로저, 매개변수, 연산자 재정의 |
| [문장·표현식](expressions.py) | 62 | 55 | 분기와 반복, 연산자 우선순위, 복합 대입, 호출, 생성과 해제 |
| [어휘](lexical.py) | 38 | 149 | 예약어, 구분 기호, 리터럴, UTF-8, 주석과 진단 위치 |
| [열거형 플래그](flags.py) | 23 | 위 규칙 조합 | 상수 계산, 마스크, 명시적 변환, 전역 초기화, 잘못된 비트 연산 |

[실행기](run.py)는 [문법 문서](../../docs/2026-12-12_Dumlet_문법_completed.md)의 EBNF 규칙 이름과 성공한 입력이 다루는 규칙을 대조한다. 구문 규칙은 정상적으로 AST를 만든 사례만 집계한다. 오류 사례 하나만으로 규칙을 검증한 것으로 처리하지 않는다. 이 수치는 문법 규칙별 사례 유무를 나타낸다. 모든 구문 조합의 실행 가능 여부를 뜻하지 않는다.

선언과 문장 검사의 `CASES`에는 이름, 규칙 목록과 입력을 지정한다. 짧은 사례는 `source`, 여러 줄의 예제는 `file`에 상대 경로를 쓴다. `imports`에는 같은 폴더의 보조 모듈을 나열한다. 각 예제는 별도의 임시 폴더에서 검사한다.

- `ast`는 `--dump-ast`의 JSON에서 확인할 노드와 속성이다.
- `output`은 컴파일 후 실제 VM에서 확인할 표준 출력이다. [선언 예제](declarations/), [문장 예제](expressions/), [플래그 예제](flags/)와 짧은 인라인 입력을 함께 실행한다.
- `error`는 잘못된 구문을 `--parse-only`로 읽었을 때 기대하는 진단이다.
- `unsupported`는 구문 분석을 통과하지만 일반 컴파일이 거부해야 하는 구문이나 의미 오류의 진단이다. 이 경우 VM 파일이 남아도 실패한다.

어휘 검사는 각 토큰의 종류와 표기, 행과 열을 입력 문자열과 대조한다. 오류 입력은 실패 위치와 이유를 함께 확인한다. 모든 검사에서 프로세스 시작 실패, 시간 초과, 비정상 종료는 기대한 진단을 대신할 수 없다.
