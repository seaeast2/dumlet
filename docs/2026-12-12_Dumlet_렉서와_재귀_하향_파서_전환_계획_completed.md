# dumlet 렉서와 재귀 하향 파서 전환 계획

**목표**는 [전환 당시의 dumlet.g4](https://github.com/seaeast2/dumlet/blob/d704aa6cea6f42f5ed52cfc51512b6b7b6087deb/dumlet.g4) 문법을 C++17로 직접 구현하고, `dumlet.exe`의 빌드와 실행에서 ANTLR4 의존성을 없애는 것이다. 새 파서는 재귀 하향 방식으로 토큰을 읽으며 기존 AST를 직접 만든다. 제네릭 인스턴스화, 의미 분석, QBE 코드 생성, VM과 디버거는 기존 처리 경로를 유지한다.

[컴파일러](../dumlet/main.cpp)는 기본 입력과 import 모두 [수기 렉서와 재귀 하향 파서](../dumlet/frontend/)를 사용한다. 현재 문법은 [EBNF](../GRAMMAR.md)와 [ANTLR4 문법](../dumlet.g4)에서 확인한다.

아래 1~8절은 전환 전 코드와 설계 기준을 기록한 것이다. 문법 규칙 수와 행 번호는 전환 당시의 커밋 `d704aa6`을 기준으로 한다. 삭제된 생성 코드의 행 번호는 이전 빌드를 가리킨다. 구현 후 확인한 내용은 [검증 결과](#검증-결과)에 정리했다.

## 1. 전환 기준

1. **허용할 구문은 문법 파일로 결정한다.** 주석을 제외한 `dumlet.g4`의 규칙이 기준이다. 문법 파일은 전환 중 대조용으로 고정한다. 새 빌드에서는 읽거나 변환하지 않는다.
2. **동작은 실행 중인 컴파일러와 비교한다.** 두 구현이 모두 지원하는 프로그램은 AST 구조, 소스 위치, 실행 결과가 같아야 한다. 문법과 기존 구현이 충돌하면 차이와 기대 결과를 먼저 테스트로 기록한다.
3. **구문 인식과 실행 지원을 따로 검증한다.** 문법상 유효하지만 의미 분석이나 코드 생성이 준비되지 않은 기능은 필요한 정보를 끝까지 파싱한다. 컴파일할 때는 해당 위치에서 미지원 진단을 내고 코드 생성을 중단한다. 연산자 오버로딩의 탐색 규칙이나 런타임 타입 검사를 이번 작업에서 임의로 정하지 않는다.
4. **교체 범위는 스크립트 컴파일러에 한정한다.** `qbe`의 중간 코드 파서, `dvm/dvm_lexer.c`와 `dvm/dvm_parser.c`의 VM 코드 처리, `.dum` 확장자 및 외부 함수 호출 규약은 유지한다.

### StupidInterpreter에서 참고할 구조

[StupidInterpreter의 기준 커밋](https://github.com/seaeast2/StupidInterpreter/commit/b0684fcf8ab6fac6d8ce8f3b7e5b6273e92a3f81)에서 다음 구조를 참고한다.

| 참조 코드 | dumlet에 적용할 방법 |
| --- | --- |
| [SInterp.java 56–79행](https://github.com/seaeast2/StupidInterpreter/blob/b0684fcf8ab6fac6d8ce8f3b7e5b6273e92a3f81/sinterp/src/main/java/org/sealang/sinterp/SInterp.java#L56-L79) | 스캔, 파싱, 후속 분석을 나누고 오류가 발생한 단계에서 다음 단계 진입을 막는다. dumlet에서는 AST를 `ASTContext`에 넘긴다. |
| [Scanner.java 10–55행](https://github.com/seaeast2/StupidInterpreter/blob/b0684fcf8ab6fac6d8ce8f3b7e5b6273e92a3f81/sinterp/src/main/java/org/sealang/sinterp/Scanner.java#L10-L55), [Token.java](https://github.com/seaeast2/StupidInterpreter/blob/b0684fcf8ab6fac6d8ce8f3b7e5b6273e92a3f81/sinterp/src/main/java/org/sealang/sinterp/Token.java) | 토큰 시작점과 현재 위치를 별도로 두고, 식별자를 끝까지 읽은 뒤 키워드를 찾는다. 토큰 목록은 EOF 하나로 끝낸다. 파일과 열 정보도 보존한다. |
| [Parser.java 70–109행](https://github.com/seaeast2/StupidInterpreter/blob/b0684fcf8ab6fac6d8ce8f3b7e5b6273e92a3f81/sinterp/src/main/java/org/sealang/sinterp/Parser.java#L70-L109), [455–528행](https://github.com/seaeast2/StupidInterpreter/blob/b0684fcf8ab6fac6d8ce8f3b7e5b6273e92a3f81/sinterp/src/main/java/org/sealang/sinterp/Parser.java#L455-L528) | `Peek`, `Previous`, `Check`, `Match`, `Advance`, `Consume`으로 토큰 이동을 통일한다. 선언·멤버·문장 단위로 오류를 복구한다. |
| [Parser.java 286–453행](https://github.com/seaeast2/StupidInterpreter/blob/b0684fcf8ab6fac6d8ce8f3b7e5b6273e92a3f81/sinterp/src/main/java/org/sealang/sinterp/Parser.java#L286-L453) | 우선순위마다 함수를 두고, 반복문으로 왼쪽 결합 트리와 멤버 접근을 만든다. dumlet의 대입은 문장 단계에서만 처리하고, 논리곱과 논리합은 각각 `&&`와 `\|\|`를 소비한다. |

두 언어의 차이가 구현을 결정한다. StupidInterpreter의 `var`와 `fun`에 해당하는 자리에 dumlet은 타입과 식별자가 올 수 있다. 따라서 선언과 식을 구분할 때 타입 전체를 미리 읽을 수 있어야 한다. 또한 [참조 구현의 for 변환](https://github.com/seaeast2/StupidInterpreter/blob/b0684fcf8ab6fac6d8ce8f3b7e5b6273e92a3f81/sinterp/src/main/java/org/sealang/sinterp/Parser.java#L147-L194)을 적용하면 dumlet의 `continue`와 갱신식 처리가 달라질 수 있으므로 `ForNode`를 유지한다.

## 2. 전환 전 구조와 교체 지점

```text
이전  소스 → ANTLRInputStream → dumletLexer → CommonTokenStream
            → dumletParser → ParseTree → DumletParseTreeVisitor → ASTContext

현재  소스 → SourceManager → Lexer → TokenCursor → Parser → ASTContext
                                                           ↓
       GenericsInstantiator → CreateGlobalVarInitFunc → Sema → QBEIRGen
```

| 현재 파일 | 바꿀 내용 |
| --- | --- |
| [main.cpp](../dumlet/main.cpp)와 [입력 처리](../dumlet/main.cpp) | `BuildAST`와 `token_steams`의 수동 수명 관리를 컴파일 단위의 `FrontendSession`으로 옮긴다. 여러 입력 파일을 먼저 처리하고 그 뒤에 제네릭, 전역 초기화, 의미 분석, 선택적 AST 출력, IR 생성 순서를 유지한다. |
| DumletParseTreeVisitor.cpp | import가 별도 파서를 만드는 경로를 없앤다. 진입 파일과 import 파일이 같은 `ParseFile`, 진단 수집기, `ASTContext`를 사용한다. 방문자가 맡고 있는 AST 변환은 6절 기준으로 옮긴다. |
| [ASTNode.h](../dumlet/ASTNode.h), [Generics.h](../dumlet/Generics.h), [DumletExceptions.cpp](../dumlet/DumletExceptions.cpp) | `antlr4::Token*` 대신 값으로 복사할 수 있는 위치 정보를 사용한다. 예외의 `what()`에서 입력 스트림을 역참조하는 코드를 진단 출력기로 옮긴다. |
| [QBEIRGen.cpp](https://github.com/seaeast2/dumlet/blob/d704aa6cea6f42f5ed52cfc51512b6b7b6087deb/dumlet/QBEIRGen.cpp), [DebugObjWriter.cpp](https://github.com/seaeast2/dumlet/blob/d704aa6cea6f42f5ed52cfc51512b6b7b6087deb/dumlet/DebugObjWriter.cpp) | 파일명과 토큰 위치를 새 소스 정보에서 얻는다. `dbgloc`, `.file`, `.loc` 및 `.obj.json`을 통해 디버거까지 같은 위치가 전달되는지 검사한다. |
| [stdafx.h](../dumlet/stdafx.h), [프로젝트](../dumlet/dumlet-vs2019.vcxproj), [필터](../dumlet/dumlet-vs2019.vcxproj.filters), [솔루션](../dumlet.sln) | 공용 헤더에서 ANTLR 타입을 먼저 격리한다. 신·구 비교가 끝나면 생성 코드, 런타임 프로젝트와 링크 설정을 함께 제거한다. |

### 문법과 기존 구현의 차이

가장 먼저 확인할 차이는 **연산자 선언**이다. 문법의 활성 파서 규칙은 121개이고 기존 생성 헤더의 규칙은 119개다. 기존 생성물을 새 문법으로 재생성하면 비교 기준과 방문자 인터페이스가 동시에 달라진다. 현재 생성물을 그대로 보존한 상태에서 비교한다.

| 항목 | 확인한 내용과 새 구현의 처리 |
| --- | --- |
| 연산자 선언 | [문법 163–199행](https://github.com/seaeast2/dumlet/blob/d704aa6cea6f42f5ed52cfc51512b6b7b6087deb/dumlet.g4#L163-L199)의 `operatorMethodDeclaration`과 `operatorOp`가 기존 생성 파서에는 없다. [948행](https://github.com/seaeast2/dumlet/blob/d704aa6cea6f42f5ed52cfc51512b6b7b6087deb/dumlet.g4#L948)의 `OPERATOR`도 기존 토큰 목록에는 없다. 새 렉서는 `operator`를 예약어로 분류한다. 일반·제네릭 전역 함수와 클래스 멤버의 연산자 선언을 파싱하고 연산자 종류와 서명을 보존한다. |
| 삼항식 | 방문자 3048–3049행은 참과 거짓 양쪽에 같은 식을 사용한다. 새 파서는 `:` 뒤에서 `ParseConditional`을 호출한다. `false ? 1 : 2`의 거짓 가지가 2인지 AST와 실행으로 확인한다. |
| 복합 대입 | 방문자 2999–3029행은 `&=`, `\|=`, `^=`, `%=`, `<<=`, `>>=`를 모두 나눗셈 대입으로 변환한다. [EBinOpKind](../dumlet/enums.h)의 해당 연산자에 각각 연결하고 여섯 가지를 개별 검증한다. |
| 향상된 for, instanceof | 향상된 for는 기존 방문자가 거부하고, instanceof는 우변 타입을 잃는다. 새 파서는 각 구성 요소를 인식한다. [InstanceOfNode](../dumlet/Expr.h)는 피연산자와 대상 타입을 담을 수 있도록 확장하거나, 의미 처리 전 명시적으로 미지원 진단을 낸다. |
| 명시적 타입 인자 | primary와 selector에 미처리 항목이 있다. `f<T>(x)`와 `obj.f<T>(x)`의 타입 인자를 보존한다. 해당 경로가 지원되지 않으면 타입 추론 호출로 바꿔 실행하지 않는다. |
| 수치 리터럴 | 기존 방문자는 정수에 16진·10진 변환을 사용한다. 다른 진법, 밑줄, 접미사는 렉서에서 문법대로 인식하고 값 변환과 범위 검사는 별도 테스트로 고정한다. |

## 3. 새 프런트엔드의 구성

[dumlet/frontend/](../dumlet/frontend/)에서 렉서와 파서를 관리한다. 파서는 문법 영역별로 구현 파일을 나눈다.

| 구현 파일 | 책임 |
| --- | --- |
| `SourceManager.h/.cpp` | 파일 ID, 경로, 원문, 줄 시작 위치를 소유하고 오류가 난 줄과 토큰 원문을 조회한다. |
| `Token.h`, `Lexer.h/.cpp` | `TokenKind`, `SourceSpan`, `Token`을 정의하고 파일 하나를 `std::vector<Token>`으로 변환한다. 임시 공존 기간에는 `frontend/Token.h`처럼 경로를 명시해 기존 `Token.h`와 구분한다. |
| `TokenCursor.h` | 토큰을 소비하거나 조회하고 탐색용 위치를 저장·복원한다. EOF에서 범위를 벗어나지 않게 한다. |
| `Parser.h/.cpp`, `ParseDecl.cpp`, `ParseType.cpp`, `ParseStmt.cpp`, `ParseExpr.cpp` | 컴파일 단위에서 시작해 각 문법 규칙을 직접 호출한다. 반환형은 `ExprNode*`, `StmtNode*`, `TypeNode*` 등 기존 AST 타입을 사용한다. |
| `AstBuilder.h` | 구문이 확정될 때까지 노드와 타입을 소유하고 오류가 난 선언의 할당을 회수한다. 클로저 합성은 `ParseType.cpp`와 `ParseDecl.cpp`에서, ARC 처리는 `ParseStmt.cpp`에서 한다. |
| `Diagnostic.h/.cpp`, `FrontendSession.h/.cpp` | 진단의 위치·원인·단계를 기록하고 진입 파일, import 경로, 파일별 파싱 상태와 컴파일 전체의 오류 여부를 관리한다. |

**수명과 위치.** `SourceSpan`은 파일 ID와 UTF-8 원문의 바이트 구간 `[begin, end)`을 갖는다. 행은 1부터, 열은 0부터 세며 열은 해당 행의 유니코드 코드 포인트 수로 계산한다. 바이트 오프셋과 표시 열을 구분한다. BOM, CRLF, 탭, 한글 주석·문자열 뒤에 오는 토큰, 파일 끝의 빈 구간을 검사한다. ANTLR의 끝 인덱스는 포함형이므로 어댑터에서 원문 위치로 변환할 때 이를 반영한다.

`FrontendSession`은 마지막 진단·IR 출력이 끝날 때까지 소스와 위치 조회 정보를 유지한다. 파일별 토큰 벡터는 파싱 후 해제할 수 있게 한다. AST와 예외에는 벡터 원소의 주소를 남기지 않는다. `Clone()`은 원본 위치를 복사하고 합성 노드는 원인이 된 선언·연산자 위치를 상속한다. 대응 위치가 없으면 명시적으로 표시하고 가짜 중단점을 만들지 않는다.

**import.** [현재 검색 방식](../dumlet/ASTContext.cpp)처럼 `import name;`은 `-I` 순서대로 `name.dum`를 찾는다. 진입 파일도 확장자를 뺀 이름으로 먼저 등록한다. 파일마다 별도 커서를 만들고 부모 커서는 보존한다. 읽기 전, 처리 중, 완료, 실패 상태를 구분한다. 처리 중인 파일에 다시 도달하면 재귀 진입을 멈추고, 이미 완료한 파일은 재등록하지 않는다. 누락이나 읽기 실패는 요청한 이름, import 위치와 경로를 보고한다. 중복·순환·서로 다른 디렉터리의 동명 파일은 기존 선택 순서를 고정한 뒤 검증한다.

## 4. 렉서 구현

[키워드](https://github.com/seaeast2/dumlet/blob/d704aa6cea6f42f5ed52cfc51512b6b7b6087deb/dumlet.g4#L915-L968), [숫자](https://github.com/seaeast2/dumlet/blob/d704aa6cea6f42f5ed52cfc51512b6b7b6087deb/dumlet.g4#L972-L1179), [문자와 문자열](https://github.com/seaeast2/dumlet/blob/d704aa6cea6f42f5ed52cfc51512b6b7b6087deb/dumlet.g4#L1183-L1241), [기호·식별자·주석](https://github.com/seaeast2/dumlet/blob/d704aa6cea6f42f5ed52cfc51512b6b7b6087deb/dumlet.g4#L1245-L1344)을 기준으로 토큰 표를 작성한다. 활성 렉서 규칙은 이름 있는 규칙 101개와 보조 규칙인 `fragment` 45개다. 파서가 리터럴로 사용한 `->`와 `delete`도 별도 토큰이 필요하다. ANTLR의 토큰 번호는 저장하거나 비교하지 않는다.

| 구분 | 스캔 규칙과 경계 사례 |
| --- | --- |
| 식별자 | `[a-zA-Z$_][a-zA-Z0-9$_]*`를 끝까지 읽는다. `true`, `false`, `null`과 키워드를 구분한다. `className`과 `deleteX`는 식별자다. `public`, `static`, `byte`, `char`, `long` 등도 현재 예약어다. 예약어가 모두 타입이나 수식어로 허용되는 것은 아니다. |
| 기호 | 가장 긴 유효 토큰을 먼저 택한다. `->`, `--`, `-=`, `>>>=`, `>>=`, `>>`, `>=`, `>`, `...`, `.`, `.5`를 구분한다. `>>>=`, `@`, `...`는 토큰이지만 현재 대입이나 매개변수 규칙에서 허용되지 않는다. |
| 정수 | 10진, `0x`·`0X` 16진, 선행 0의 8진, `0b`·`0B` 2진과 `l/L` 접미사를 인식한다. 숫자 사이의 연속 밑줄과 8진 첫 0 뒤 밑줄을 검증한다. `1__2`, `0_7`은 허용하고 `1_`, `0x_1`은 유효한 정수 하나로 받아들이지 않는다. |
| 실수 | `1.`, `.5`, `2e-1`, `1f`, `0x1.fp3` 등과 `f/F/d/D`를 처리한다. 16진 실수의 `p/P` 지수는 필수다. 부호는 지수 내부 외에는 단항 연산자다. 숫자 변환 시 전체 원문이 소비되었는지와 저장 범위를 검사한다. |
| 문자와 문자열 | 작은따옴표 안에는 문자 하나 또는 이스케이프 하나가 온다. `\b \t \n \f \r \" \' \\` 및 8진 이스케이프를 허용한다. 3자리 8진 표기의 첫 자리는 0–3이다. `\uXXXX`는 문법에 없다. 문자 집합에서 실제 개행이 제외되지 않은 점도 테스트한다. 따옴표를 포함한 원문을 보존한다. |
| 공백과 주석 | 공백, 탭, CR, LF, 폼 피드, `//` 및 첫 `*/`에서 끝나는 `/* … */`를 건너뛴다. 문자열 속 주석 기호는 보존한다. 미종결 문자열·주석과 잘못된 문자는 시작 위치를 보고하고 커서를 전진시키거나 EOF에서 종료한다. |

**중첩 제네릭의 닫는 기호.** 기본 정책은 문법의 최장 일치다. `List<List<int> >`의 끝은 두 개의 `>`이고 `List<List<int>>`의 끝은 `RSHIFT` 하나다. 후자를 자동 분할하는 기능은 문법 확장으로 분리한다. `a >> b`, `a >>= b;`와 함께 테스트해 시프트 해석이 바뀌지 않게 한다.

## 5. 재귀 하향 파서 구현

### 5.1 선언, 타입과 문장

| 문법 범위 | 담당 함수와 처리 내용 |
| --- | --- |
| [16–55행](https://github.com/seaeast2/dumlet/blob/d704aa6cea6f42f5ed52cfc51512b6b7b6087deb/dumlet.g4#L16-L55), [412–415행](https://github.com/seaeast2/dumlet/blob/d704aa6cea6f42f5ed52cfc51512b6b7b6087deb/dumlet.g4#L412-L415) | `ParseCompilationUnit`은 `import* → globalStatement* → EOF` 순서를 강제한다. import 이름은 식별자 하나다. 전역에서는 변수, 함수, 제네릭 선언, 타입 선언, 빈 문장을 처리한다. 최상위 실행문이나 선언 뒤 import는 거부한다. |
| [76–145행](https://github.com/seaeast2/dumlet/blob/d704aa6cea6f42f5ed52cfc51512b6b7b6087deb/dumlet.g4#L76-L145) | `ParseTypeDeclaration`은 클래스의 단일 `extends`와 `implements` 목록, 인터페이스의 `extends` 목록, enum을 구분한다. 타입 매개변수의 `extends` 경계는 타입 하나다. enum은 빈 본문과 항목별 `= expression`을 허용하며 마지막 쉼표는 거부한다. |
| [147–266행](https://github.com/seaeast2/dumlet/blob/d704aa6cea6f42f5ed52cfc51512b6b7b6087deb/dumlet.g4#L147-L266) | `ParseMember`와 `ParseCallable`은 필드, 메서드, 생성자, 인자 없는 소멸자, 제네릭, 연산자 선언을 구분한다. 메서드는 본문 또는 `;`로 끝난다. 생성자·소멸자는 본문이 필요하다. 인터페이스에서는 빈 문장과 메서드 서명만 허용한다. 전역도 문법의 `genericMethodOrConstructorDecl` 경로를 따르고, 소속 타입의 적합성은 의미 분석에서 검사한다. |
| [181–203행](https://github.com/seaeast2/dumlet/blob/d704aa6cea6f42f5ed52cfc51512b6b7b6087deb/dumlet.g4#L181-L203) | `ParseOperatorMethod`에서 `+ - * / && \|\| == != += -= *= /= []`만 허용한다. `[]`는 두 토큰으로 읽는다. `int operator +(int rhs);`와 `int operator [](int i);`는 구문상 유효하고 `operator %`는 거부한다. |
| [274–325행](https://github.com/seaeast2/dumlet/blob/d704aa6cea6f42f5ed52cfc51512b6b7b6087deb/dumlet.g4#L274-L325) | `ParseVariableDeclarators`는 쉼표로 연결된 이름과 각 초기화를 순서대로 처리한다. `ParseArrayInitializer`는 빈 목록, 중첩 중괄호, 마지막 쉼표를 허용한다. 멤버 수식어는 `const`이며 지역 변수와 매개변수에는 `const`, `local`이 가능하다. 전역 변수 선언에는 수식어 자리가 없다. |
| [333–410행](https://github.com/seaeast2/dumlet/blob/d704aa6cea6f42f5ed52cfc51512b6b7b6087deb/dumlet.g4#L333-L410) | `ParseType`은 `bool int float void string object`, `Identifier<…>` 또는 일반 이름, `(typeList?) -> type`과 반복되는 `[]`를 읽는다. `ParseTypeParameters`와 `ParseTypeArguments`를 분리한다. `ParseFormalParameters`에서는 매개변수 이름까지 요구한다. |
| [498–540행](https://github.com/seaeast2/dumlet/blob/d704aa6cea6f42f5ed52cfc51512b6b7b6087deb/dumlet.g4#L498-L540) | `ParseBlock`은 지역 선언과 문장을 나눈다. `ParseStatement`는 블록, 빈 문장, if/else, 세 종류의 반복문, switch, return, 레이블과 선택적 레이블이 붙은 break/continue, delete, 대입문, 식 문장을 처리한다. else는 가장 가까운 미완성 if에 붙인다. |
| [574–631행](https://github.com/seaeast2/dumlet/blob/d704aa6cea6f42f5ed52cfc51512b6b7b6087deb/dumlet.g4#L574-L631) | `ParseSwitch`는 연속 레이블과 빈 그룹, enum 이름 및 상수식 분기를 처리한다. `ParseFor`는 `for(;;)`와 `for(T x : xs)`를 구분한다. 일반 초기화는 지역 선언 또는 식 목록, 갱신은 식 목록이다. `i = 0`은 별도 대입문이므로 이 목록에 넣지 않는다. |
| [794–908행](https://github.com/seaeast2/dumlet/blob/d704aa6cea6f42f5ed52cfc51512b6b7b6087deb/dumlet.g4#L794-L908) | `ParsePrimary`, `ParseSelector`, `ParseCreator`, `ParseDestroyer`가 접근·호출·할당·삭제를 처리한다. `new T(args)`, `new T[2][3]`, `new T[][]{{1}}`을 구분한다. `new T[2][]`는 거부한다. `delete` 대상은 식별자 뒤에 선택자가 이어지는 형태다. |

### 5.2 식의 우선순위와 결합 방향

[expression부터 castExpression까지](https://github.com/seaeast2/dumlet/blob/d704aa6cea6f42f5ed52cfc51512b6b7b6087deb/dumlet.g4#L633-L783)를 아래 순서로 구현한다. 위로 갈수록 결합력이 약하다. 일반 이항 단계는 다음 단계 함수를 한 번 호출한 뒤 같은 단계의 연산자가 계속 나오면 왼쪽부터 노드를 합친다.

| 순서 | 함수 | 연산자와 결합 규칙 |
| --- | --- | --- |
| 1 | `ParseConditional` | `조건 ? expression : conditionalExpression`. 거짓 가지에서 재귀 호출해 오른쪽으로 결합한다. |
| 2–3 | `ParseLogicalOr` → `ParseLogicalAnd` | `\|\|` → `&&` |
| 4–6 | `ParseBitOr` → `ParseBitXor` → `ParseBitAnd` | `\|` → `^` → `&` |
| 7 | `ParseEquality` | `== !=` |
| 8 | `ParseInstanceOf` | 관계식 뒤에 `instanceof type`이 최대 한 번 온다. |
| 9–10 | `ParseRelational` → `ParseShift` | `< <= > >=` → `<< >>` |
| 11–12 | `ParseAdditive` → `ParseMultiplicative` | `+ -` → `* / %` |
| 13 | `ParseUnary` | 전위 `+ - ~ !` 또는 `(type) unaryExpression`. 오른쪽 피연산자를 재귀로 읽는다. |
| 14 | `ParsePostfix` | `primary selector*` 뒤에 `++` 또는 `--`가 최대 한 번 온다. 전위 증감은 허용하지 않는다. |

`ParseExpression`은 클로저, 조건식, `(type) parExpression` 중 하나를 반환한다. 일반 대입은 [assignmentStatement](https://github.com/seaeast2/dumlet/blob/d704aa6cea6f42f5ed52cfc51512b6b7b6087deb/dumlet.g4#L610-L612)에서만 읽는다. 왼쪽 조건식을 한 번 파싱한 뒤 다음 토큰이 `= += -= *= /= &= |= ^= %= <<= >>=`이면 오른쪽 `expression`을 읽고, 그 외에는 식 문장으로 끝낸다. 좌변의 실제 대입 가능 여부는 기존 의미 검사에 맡긴다. 클로저와 별도 괄호 캐스트 대안은 대입문의 왼쪽 조건식으로 승격하지 않는다.

### 5.3 토큰 하나로 결정되지 않는 구문

`TokenCursor`의 복사본으로 후보를 살펴본다. 탐색에서는 진단, AST 할당, 타입 등록, import, 클로저 번호 증가를 금지한다. 후보가 결정되면 실제 커서로 해당 규칙을 한 번 실행한다. 중첩 타입 검사가 반복되면 파일별로 시작 토큰과 규칙에 대해 탐색 종료 위치만 캐시한다.

| 입력 | 판별 방법 |
| --- | --- |
| `Foo<T>[] a;`, `a < b;` | 블록에서 수식어와 완전한 타입, 변수 이름 및 뒤의 `=`, `,`, `;`까지 확인한다. 선언 후보가 성립하지 않으면 원위치에서 식을 읽는다. `for`에서는 `:`와 닫는 기호를 따로 고려한다. |
| `C(int x) {}`, `C f(int x);`, `C x;` | 클래스 멤버 위치에서 식별자 바로 뒤의 `(`는 생성자 후보, 타입과 이름 뒤의 `(`는 메서드 후보, 변수 선언 구분자는 필드 후보로 처리한다. 매개변수 목록은 실제로 타입과 이름을 모두 요구한다. |
| `(int)->int f`, `(int x)->int { return x; }` | 함수 타입은 타입 목록, 클로저는 이름이 붙은 매개변수 목록과 본문을 가진다. `()->()->void`처럼 빈 목록과 반환 함수 타입이 겹치면 화살표 뒤 반환 타입까지 탐색한 뒤 선언 이름과 `{`를 구분한다. |
| `(T)x`, `(T)(a+b)` | 첫 형태는 단항 캐스트, 두 번째는 `expression`의 별도 대안이다. `(T)(U)x`처럼 중첩된 경우 뒤의 토큰까지 확인해 단항 캐스트가 완성되는지 먼저 검사한다. [primary의 일반 괄호식](https://github.com/seaeast2/dumlet/blob/d704aa6cea6f42f5ed52cfc51512b6b7b6087deb/dumlet.g4#L794-L802)은 주석 처리되어 있으므로 `(a+b)*c`를 자동 허용하지 않는다. |
| `f<T>(x)`, `a < b > c` | `<` 뒤 타입 인자 목록과 닫는 `>`를 모두 확인하고 뒤 토큰이 해당 위치에서 유효한 경우만 채택한다. `return a < b > c;`에서는 관계식을, 블록 시작에서 `a<b> c;`가 완전한 지역 선언이면 선언을 우선한다. 호출 괄호가 없어도 타입 인자가 허용되는 원래 규칙을 유지한다. |
| `obj.f(x).g()[i]`, `f()()` | 식별자 경로 뒤의 타입 인자와 최초 호출 또는 인덱스를 처리한 뒤 `.이름`, `.이름<T>(…)`, `[식]` 형태의 선택자만 반복한다. 독립된 두 번째 호출 괄호는 선택자가 아니므로 `f()()`는 거부한다. |

## 6. 기존 AST와 의미 분석 연결

새 파서는 ANTLR 파스 트리와 `std::any` 기반 방문 단계를 생략한다. 현재 방문자 안에 있는 다음 처리는 AST를 직접 만들 때에도 필요하다.

| 유지할 동작 | 구현 기준 |
| --- | --- |
| 전역 선언 등록 | 변수는 `AddVarDecl`에 등록한다. 일반 함수도 `GenericFunctionDecl`로 만들어 `AddGenericFuncDecl`에 넣는다. 클래스와 인터페이스는 `AddGenericClassDecl`, enum은 `AddEnumType`과 `AddEnumDecl`을 사용한다. 선언 순서를 유지한다. |
| 클래스 본문 | 생성자·소멸자 표식과 필드 순서를 유지한다. 소멸자는 `AddFrontMethod`로 앞에 두고, 본문 없는 외부 함수 선언과 빈 본문을 구분한다. |
| 지역 변수와 배열 초기화 | 선언은 `BlockNode`에 모으되 `TakeInitializer()`로 분리한 초기화는 원래 실행 위치의 `ExprStmtNode`에 둔다. 중첩 초기화는 `ExprListNode`의 `eArrayInitializer`와 `NewOpNode` 구조를 유지한다. |
| 함수 타입과 클로저 | 시그니처별 `ClosureBase` 생성·재사용, `Closure.N` 파생 클래스와 `func` 메서드, `ClosureNode` 연결을 보존한다. 캡처 분석은 기존 `ClosureResolver`에 맡긴다. |
| 식 구성 | 식별자는 `VariableNode`에서 시작한다. `MemberRefNode`, `FuncCallNode`, `ArrayRefNode`를 원래 순서로 연결한다. `AssignNode`와 `OpAssignNode`를 구분하고 이항·대입 노드의 진단 기준 위치는 연산자에 둔다. |
| 리터럴과 ARC | 리터럴의 `SetConst(true)`와 문자·문자열의 `StringLiteralNode` 표현을 보존한다. `-r`에서 `delete`에 적용하는 `refcnt` 검사와 피연산자 복제는 한 번만 수행한다. |

기존 `ASTVisitor`와 `Visitor`는 의미 분석과 코드 생성에서 계속 사용한다. 제거 대상은 ANTLR의 생성 방문자와 `DumletParseTreeVisitor`다. 탐색이 끝난 뒤에도 구문이 확정되기 전에 생성한 노드는 임시 소유자가 관리한다. 구문 오류 시 폐기하고, 성공할 때만 기존 AST의 소유 규칙에 맞춰 넘긴다. 공유 타입과 이미 등록한 선언을 중복 해제하지 않도록 `Clone()`과 소멸 경로를 함께 검사한다.

### 오류 처리와 복구

- 렉서, 구문, 미지원 기능, 의미 오류를 구분한다. 파일명, 행·열, 실제 토큰, 기대한 구문, 원문과 밑줄을 같은 형식으로 출력한다.
- `Consume` 실패 시 현재 선언·멤버·문장 경계에서 복구한다. `;`는 소비하고 부모 블록의 `}`, switch의 `case`와 `default`는 해당 규칙에 남긴다. 재시도 전 커서가 이동했는지 검사한다. EOF, 닫히지 않은 블록, 예기치 않은 최상위 `}`에서도 무한 반복하지 않는다.
- 망가진 선언의 일부를 `ASTContext`에 등록하지 않는다. 오류를 수집한 파일이 하나라도 있으면 제네릭 처리와 IR 생성을 시작하지 않는다. 잘못된 입력이 `assert`나 널 역참조로 끝나지 않도록 한다.
- 현재 [main.cpp의 CleanExit](../dumlet/main.cpp)는 일부 실패에도 0을 돌려준다. [dl.exe](../ddriver/ddriver_cpp/ddriver_cpp.cpp)까지 오류를 전달하고 QBE 호출을 중단하는 변경은 별도 단계로 검증한다. 이 변경 전후 모두 테스트는 종료 코드, 진단, 새로 생성한 산출물을 함께 판정한다.

## 7. 구현 순서와 완료 조건

각 단계에서 컴파일 가능한 상태를 유지한다. 전환 기간에는 기존 컴파일러를 기준 실행 파일로 따로 보관한다. 새 경로는 별도 테스트 실행 파일에서 먼저 검증하고, 기본 경로를 바꾼 뒤에는 사용자가 파서를 선택할 필요가 없게 한다.

| 단계 | 작업 | 다음 단계로 넘어가는 조건 |
| --- | --- | --- |
| 0. 기준 확보 | 현재 x64 Debug 실행 파일과 필요한 DLL, 문법, 테스트 입력·옵션을 보관한다. 기존 `BuildAST` 직후의 구조 덤프와 토큰 덤프를 테스트용으로 추가한다. | 159개 파일별 결과와 알려진 실패 9개를 재현한다. 비교 기준이 원본 빌드 폴더를 덮어쓰지 않는다. |
| 1. 소스 위치 분리 | `SourceManager`, `SourceSpan`, 진단 출력기를 도입한다. 기존 방문자에서 ANTLR 토큰을 위치로 바꾸는 임시 어댑터를 둔다. `GetToken`, `SetToken`, 예외, 제네릭, 복제 및 디버그 코드 사용처를 이관한다. | 기존 파서로 같은 오류 위치와 디버거 중단점을 재현한다. 공용 AST와 의미 분석 헤더가 ANTLR 없이 컴파일된다. |
| 2. 렉서 | 토큰 표와 스캐너, 커서, 렉서 단위 테스트를 만든다. | 공통 어휘는 종류·원문·위치와 EOF 개수가 일치한다. `operator`처럼 의도한 차이에는 고정 기대값이 있다. |
| 3. 첫 실행 | 기본 타입, 함수 선언, 블록, return, 리터럴, 산술식, 함수 호출을 구현한다. `void printf(string s, int n); int main(){ printf("%d", 2+3*4); return 0; }`을 끝까지 실행한다. | 새 파서로만 AST와 SSA를 만들고 기존 QBE·VM에서 `14`를 출력한다. |
| 4. 전체 문법 | 타입 탐색과 일반·제네릭 선언, 클래스·인터페이스·enum, 나머지 식과 문장, 배열, import, 클로저·ARC 순으로 확장한다. 2절의 차이와 5절의 모호성을 각각 테스트한다. | 활성 파서 규칙 121개를 담당 함수와 테스트에 연결한다. 미지원 기능도 파싱 성공 여부와 컴파일 진단을 각각 검증한다. |
| 5. 기본 경로 전환 | `main.cpp`와 import가 새 파서만 거치게 한다. 드라이버·테스트 실행기의 실패 전달을 검증한다. | 8절의 회귀 및 디버깅 검사를 통과한다. 실패한 입력을 구 파서로 재시도하지 않는다. |
| 6. ANTLR 제거 | 생성물, 전용 방문자, 런타임 프로젝트와 의존 설정을 정리한다. 문법 대조표를 유지보수용 EBNF와 테스트로 옮긴다. | 9절의 깨끗한 빌드와 실행 검사를 통과한다. |

**되돌리기.** 5단계에서 새 회귀가 생기면 먼저 실패를 토큰, AST, 의미 분석, IR, VM 순으로 좁힌다. 기본 진입점을 마지막으로 검증한 구현으로 되돌릴 수 있도록 6단계의 파일 제거를 분리한다. 비교용 원본은 최종 배포 파일에 포함하지 않는다.

## 8. 검증 계획

### 전환 전 기준선

이름 변경 직후의 Windows x64 Debug 검증에서 `test/` 바로 아래 스크립트 159개 중 **150개 통과, 9개 실패**였다. 아래 9개는 이름 변경 전 원본에서도 같은 결과가 나왔다. 기준선은 전환 착수 시 다시 채집한다. 기존 실패를 제외 목록으로 숨기지 말고 파일별 결과를 기록한다.

| 파일 | 기준 상태 |
| --- | --- |
| `error_03.dum`, `lib_list_01.dum` | 타입 오류로 SSA가 생성되지 않았다. 기존 실행기는 빈 VM 파일도 컴파일 성공으로 처리했다. |
| `lib_engine_01.dum`, `refcnt_08.dum`, `return_01.dum` | VM 출력이 비어 있다. 각 테스트의 기대값은 `hello`, `01234`, `45`다. |
| `lib_list_05.dum` | 실제 출력 `010101012301230123`, 기대값 `010123`이다. |
| `new_01.dum`, `new_02.dum` | x64의 할당 위치 출력은 각각 `32 72 112`, `24`다. 두 파일에 32비트와 64비트 결과가 다르다는 주석이 있다. |
| `test_fail_test.dum` | 예상 출력 블록 누락을 감지하는 실행기 테스트다. 컴파일러 테스트와 구분한다. |

### 비교 방법

1. [run_test.py](../run_test.py)와 [test_core.py](../test_core.py)의 `@>> … @<<` 드라이버 옵션, `>>@ … <<@` VM 옵션, `>>> … <<<` 예상 출력을 유지한다. 구·신 컴파일러의 입력은 같게 하고 결과 디렉터리는 분리한다. 기존 실행기는 `test/tmp`를 공유하므로 병렬 비교 전에 출력 위치를 인자로 받게 한다.
2. 토큰은 종류, 원문, 파일 ID에 대응하는 이름, 행·열을 비교한다. AST는 제네릭 인스턴스화 전에 노드 종류, 연산자, 자식 순서, 타입 인자, 선언 위치를 비교한다. 메모리 주소와 절대 경로만 정규화한다. 현재 `-v` 출력 시점은 의미 분석 뒤이므로 별도 비교 자료로 사용한다.
3. 정상 입력은 의미 분석 결과와 비어 있지 않은 `.ssa`, `.vm`, VM 출력, `-d`의 디버그 정보를 비교한다. 출력이 없는 유효한 프로그램도 있으므로 빈 표준출력과 빈 파일을 구별한다. 실패 입력은 최초 실패 단계와 진단 위치, 후속 산출물 생성 여부를 검사한다.
4. 기존 150개가 **각각** 계속 통과해야 한다. 기존 9개에 달라진 결과가 있으면 원인과 근거를 남긴다. 2절의 명세 차이를 검증하는 새 테스트는 구 파서의 출력과 별도로 판정한다.

### 대표 테스트

| 범위 | 기존 사례와 추가할 검사 |
| --- | --- |
| 결합 방향 | `a-b-c`는 `(a-b)-c` 구조, `a+b*c`는 곱셈 우선, `a?b:c?d:e`는 거짓 가지가 중첩 삼항식인 AST를 기대한다. 괄호 표기는 트리 구조를 설명한다. |
| 선언·호출 | `generics_04.dum`, `generics_05.dum`, `generics_07.dum`, `function_03.dum`. 비교식과 타입 인자, 인터페이스 제네릭 메서드, 연산자 선언과 잘못된 연산자 기호를 추가한다. |
| 배열·클로저·ARC | `arr_06.dum`, `arr_10.dum`, `closure_05.dum`, `closure_11.dum`, `refcnt_03.dum`. 중첩된 초기화, 배열 원소 삭제, 함수 반환 타입과 캡처 순서를 비교한다. |
| 여러 파일과 옵션 | `import_04.dum`, `global_var_03.dum`, `debug_01.dum`, `debug_02.dum`. `-I` 순서, 순환·누락 import, `dl -c`에서 `-init_once`로의 전달, `dvm -t`, `-r`, `-d`를 점검한다. |
| 거부할 구문 | `a=b=c;`, `f(a=b);`, `++i;`, `f()();`, `(a+b)*c;`, `new T[2][]`, `import a.b;`, `x >>>= 1;`을 넣고 구문 오류 위치를 검사한다. |
| 복구·미지원 | 닫히지 않은 문자열과 블록, 연속 오류 두 개, import 파일 안 오류를 검사한다. `instanceof`, 향상된 for, 연산자 선언처럼 문법에 있는 기능은 구문 오류와 미지원 진단을 구분한다. |

새 구문 전용 테스트는 `test/` 바로 아래에 섞지 않고 별도 하위 디렉터리에 둔다. 구문만 검사할 때는 `main`과 실행 결과를 강제하지 않는다. 아래 명령은 저장소 루트에서 실행하는 기존 도구의 확인 예시다.

```powershell
python run_test.py x64Debug
python run_single_test.py x64Debug debug_01.dum
.\x64Debug\dl.exe -d test\arr_01.dum -o x64Debug\out
.\x64Debug\dvm.exe x64Debug\out.vm
.\x64Debug\ddb.exe x64Debug\out.vm
```

마지막 명령으로 디버거가 열리면 `b arr_01.dum 10`, `r`, `c`, `exit`를 차례로 입력한다. [arr_01.dum 10행](../test/arr_01.dum#L10)에서 중단되고 재개 후 `100`이 출력되어야 한다. VM 단독 실행 결과도 `100`이어야 한다.

## 9. ANTLR 제거 완료 체크리스트

- [x] `dumlet/parser/`의 생성 C++ 코드와 `.tokens`, `.interp`, `DumletParseTreeVisitor`, `DumletErrorListener`, `DumletErrorStrategy` 및 임시 어댑터를 제거한다. `DumletExceptions`는 새 위치 기반 구현을 유지한다.
- [x] `dumlet.sln`에서 `antlr4cpp` 프로젝트, 해당 GUID의 의존성 및 구성 매핑을 지운다. `dumlet-vs2019.vcxproj`와 `.filters`에서 생성 파일, `runtime/src`와 기존 파서 헤더 경로, `antlr4-runtime.lib`를 모든 구성에서 제거한다. RapidJSON 경로는 유지한다.
- [x] 공용 헤더와 소스에 `antlr4::`, `dumletLexer`, `dumletParser`, ANTLR 전용 토큰 접근이 남아 있지 않은지 확인한다. 다른 용도가 없음을 확인한 후 포함된 `runtime/`와 관련 빌드·배포 설정을 정리한다.
- [x] 활성 문법 규칙과 테스트 대응표를 검토한 뒤 `dumlet.g4`의 문법을 독립적인 EBNF 문서로 보존한다. 전환 당시의 문법 파일을 대조용으로 남긴다. README의 빌드 설명도 갱신한다.
- [x] 이전 실행 파일, DLL, PCH, OBJ가 없는 디렉터리에서 Debug·Release와 x64·Win32 조합을 빌드한다. 솔루션의 Static 구성 매핑도 확인한다. 전환 전부터 빌드되지 않는 구성은 기준선에 원인을 별도로 남긴다.
- [x] `dumpbin /dependents dumlet.exe`에서 ANTLR DLL이 없고, 링크 입력에도 ANTLR 정적 라이브러리가 없는지 확인한다. ANTLR 도구·헤더·라이브러리가 없는 환경에서 빌드하고 새 출력 폴더의 도구로 8절을 다시 실행한다.

## 검증 결과

2026년 12월 12일에 Windows와 Visual Studio 2022의 v143 도구 집합에서 검증했다. 솔루션의 기본 도구 집합은 v142로 유지했다. 빌드 명령과 개별 테스트 실행 방법은 [README](../README.md#테스트)에 있다.

### 빌드와 실행

| 검사 | 결과 |
| --- | --- |
| 독립 빌드 | 기존 출력과 중간 파일, 생성 파서, 런타임을 작업 폴더에서 분리한 뒤 x64·Win32의 Debug·Release 네 구성을 빌드했다. 솔루션에서 Win32의 플랫폼명은 `x86`이다. |
| Static 구성 | Debug Static과 Release Static의 x64·x86 네 조합도 빌드했다. 여섯 프로젝트의 매핑 24개는 각각 같은 플랫폼의 일반 Debug·Release 구성을 선택한다. |
| 링크 입력과 실행 의존성 | 네 출력의 `dumpbin /dependents dumlet.exe`와 MSBuild의 `link.command*.tlog`에 ANTLR DLL, 정적 라이브러리, 생성 파서 오브젝트가 없다. |
| 새 테스트 | 네 구성에서 각 42개가 통과했다. [렉서 6개](../test/frontend/lexer_test.py), [파서와 AST 20개](../test/frontend/parser_test.py), [연산과 제어 흐름 9개](../test/frontend/execution_test.py), [드라이버와 디버거 7개](../test/frontend/driver_test.py)다. |
| 실행과 중단점 | 산술식 예제는 `14`, `dl -c`와 `dvm -t`로 실행한 `global_var_03.dum`는 `hello99`를 출력했다. `arr_01.dum`는 10행 대입 기호에서 중단됐고 재개하면 단독 실행과 같은 `100`을 출력했다. |
| 기존 회귀 검사 | x64 Debug에서 159개 중 150개가 통과했다. 전환 전 150개가 모두 통과했고 실패한 9개의 파일명도 같다. 실패 목록을 숨기지 않으므로 전체 실행의 종료 코드는 1이다. |

### 전환 전후 비교

전환 전 실행 파일과 테스트 입력을 별도 디렉터리에 보관했다. 비교용 빌드에만 이전 토큰을 읽는 어댑터를 추가하고 두 빌드 모두 제네릭 인스턴스화 전에 [토큰과 AST를 기록](../test/frontend/snapshots.py)했다. 파일별로 같은 옵션을 적용했고 드라이버의 규칙에 따라 명시한 `-I` 뒤에 입력 파일의 폴더를 추가했다.

- **토큰**은 159개 파일 모두 종류, 원문, 행·열, EOF까지 일치했다. 기존 생성 렉서에 없던 `operator` 예약어와 연산자 선언은 별도 사례로 확인했다.
- **AST**는 위치를 포함해 85개 파일이 일치했다. 67개는 이전에 위치가 없던 노드에 위치만 추가됐다. 나머지 7개는 아래 두 차이가 있었다. 이전부터 위치가 있던 대응 노드의 파일명·행·열은 유지됐다.
  - `arr_05.dum`와 `arr_06.dum`의 다차원 배열은 중간 타입 이름에 남아 있던 `object.[]` 등의 임시 표기를 고쳐 `int[][]`와 `int[][][]` 등 실제 원소 타입과 차원을 기록한다.
  - `closure_09.dum`, `closure_10.dum`, `closure_11.dum`, `closure_12.dum`, `closure_15.dum`는 같은 시그니처의 `ClosureBase`를 한 번만 등록한다. 중복 참조를 제외한 클래스 순서와 각 클로저 본문은 같다.
- **코드 생성**에서는 기존 방문자에서 잘못 연결하던 삼항식과 여섯 복합 대입을 수정했다. `for`의 `continue`는 갱신식을 거친다. DVM 대상의 QBE 명령 선택과 출력에서 정수 나머지, 변수 시프트, 부호 반전을 수정했다. QBE의 입력 문법과 DVM 파서는 유지했다. 두 빌드가 함께 생성한 SSA 156개 중 21개, VM 155개 중 13개에서 분기 레이블이나 명령이 달라져 실제 VM 실행 결과도 비교했다. `debug_01.dum`와 `debug_02.dum`의 SSA, VM, 디버그 JSON은 모두 바이트 단위로 일치했다.
- **오류 전파**에서 `error_03.dum`는 22행 11열, `lib_list_01.dum`는 불러온 `List.dum` 15행 26열의 타입 오류로 중단됐다. 두 경우 모두 SSA와 VM을 만들지 않는다. `return_01.dum`는 `float` 함수가 `void` 호출 결과를 반환한다. 이전 실행기는 QBE의 실패를 놓쳤다. 현재 드라이버는 해당 오류를 전달하고 이번 실행에서 새로 생긴 미완성 VM 파일을 정리한다. 다른 여섯 실패의 실제 결과는 8절과 같다.

향상된 `for`, `instanceof`, 식의 명시적 타입 인자, 레이블이 붙은 점프는 구문 검사와 AST 덤프에서 확인할 수 있다. 실행 의미를 지원하지 않는 경우에는 해당 소스 위치에서 컴파일을 중단한다. 구문 분석과 import에는 깊이 제한을 두어 지나치게 중첩된 입력을 진단한다. 연산자 선언과 호출의 실행 규칙은 후속 [연산자 재정의 계획](2026-12-12_Dumlet_연산자_재정의_개발계획_completed.md)에 정리했다.
