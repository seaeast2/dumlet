# Dumlet 문법 명세

[ANTLR 4 문법](dumlet.g4) · [언어 사용법](LANGUAGE.md) · [표준 라이브러리](STDLIB.md) · [실행 예제](EXAMPLES.md) · [검증 방법](test/grammar/README.md)

[Dumlet 프런트엔드](dumlet/frontend/)가 읽는 `.dum` 소스의 문법이다. 이 문서의 EBNF와 여기서 생성한 [dumlet.g4](dumlet.g4)는 모두 `compilationUnit`에서 시작한다. 규칙별 표에서 C++ 렉서와 재귀 하향 파서의 담당 함수, 검증 사례를 찾을 수 있다.

- [프로그램과 타입 선언](#프로그램과-타입-선언) · [멤버와 변수](#멤버와-변수) · [타입과 매개변수](#타입과-매개변수)
- [블록과 문장](#블록과-문장) · [식과 우선순위](#식과-우선순위) · [기본식과 호출](#기본식-호출-생성과-해제)
- [어휘 규칙](#어휘-규칙) · [문맥 키워드](#문맥-키워드) · [예약어](#예약어) · [식별자와 공백](#식별자-기타-기호와-공백)

## 표기와 적용 범위

EBNF와 각 절에 명시한 조건을 함께 적용한다. 예를 들어 `await`의 해석은 현재 함수가 비동기인지에 따라 달라지고, 괄호 뒤의 토큰에 따라 캐스트와 그룹 식이 구별된다. 구문 분석을 통과해도 이름 해석, 타입 검사, 메모리 관리 방식 또는 백엔드에 따라 일반 컴파일에서 거부될 수 있다.

- 작은따옴표는 토큰의 실제 표기를 감싼다. 공백으로 나열하면 순서대로 읽고 `|`는 선택을 뜻한다. 묶음에는 괄호를 쓴다.
- `?`는 0회 또는 1회, `*`는 0회 이상, `+`는 1회 이상 반복이다. `EOF`는 입력 끝에 추가되는 `End` 토큰이다.
- 공식 소스 확장자는 `.dum`이다. `import hello;`는 검색 경로에서 `hello.dum`을 읽는다. [문법 검사](test/grammar/README.md)는 이 문서의 EBNF에서 구문 규칙과 어휘 규칙을 추출해 각 규칙의 검사 누락을 보고한다.
- `.dum` 파일은 [기존 테스트](test/)에서 찾을 수 있다. `test_`로 시작하는 이름은 [파서 테스트](test/frontend/parser_test.py)와 [렉서 테스트](test/frontend/lexer_test.py)의 메서드다.
- `--dump-tokens`는 토큰을 JSON으로 출력한다. `--parse-only`는 문법과 import를 검사한다. 확장 for문과 호출이 없는 명시적 타입 인수는 구문 분석을 통과해도 일반 컴파일에서 미지원 진단이 발생한다.

## ANTLR 4로 읽기

[dumlet.g4](dumlet.g4)에서 이 문서와 같은 규칙 이름을 검색하면 된다. 예를 들어 연산자 우선순위는 `expression`부터, 함수 호출과 멤버 접근은 `primary`와 `selector`부터 읽는다. [생성 및 검사 방법](test/grammar/README.md#antlr-4-문법-동기화)에 따라 두 표기를 함께 갱신한다.

| EBNF와 C++ 렉서 | ANTLR 4 표기 |
| --- | --- |
| `Identifier`에는 `async`, `await`, `Task`, `compute`, `computeFrames`도 포함된다. | 구문 규칙에서 `identifier`가 이 다섯 리터럴과 `Identifier`를 함께 받는다. 폐기된 `instanceof`는 별도 토큰으로 분리해 이름으로도 쓸 수 없게 한다. |
| 숫자의 개별 자릿수와 이스케이프처럼 다른 어휘 규칙 안에서만 쓰는 규칙이 있다. | `fragment`로 표시해 독립 토큰을 만들지 않는다. |
| 파일 앞의 BOM을 제거하고 공백과 주석을 건너뛴다. 입력 끝에는 `End`를 추가한다. | 시작 규칙의 `BOM?`과 내장 `EOF`, 공백·주석 규칙의 `-> skip`으로 표현한다. |

ANTLR 문법에는 특정 언어로 작성한 판별 코드를 넣지 않는다. 예를 들어 `await t;`는 지역 변수 선언과 대기식이 모두 가능한 형태다. 어느 쪽으로 읽을지는 [현재 함수의 문맥](#문맥-키워드)에 달려 있다. 캐스트 판별, 숫자 범위, 중복 `default`, 내장 메서드 `GetType()`의 재선언과 모듈 탐색도 실제 컴파일러의 `--parse-only`로 확인한다.

## 프로그램과 타입 선언

[Parser.cpp](dumlet/frontend/Parser.cpp)는 빈 파일도 허용한다. 모든 `import`는 첫 전역 선언이나 빈 문장보다 앞에 와야 한다. 모듈 이름은 식별자 하나다. [FrontendSession.cpp](dumlet/frontend/FrontendSession.cpp)는 `-I` 경로를 지정한 순서로 검색하며 같은 모듈 이름은 한 번만 읽는다. 파일을 읽기 전에 이름을 등록하므로 순환 참조도 같은 파일을 재귀적으로 읽지 않는다. 구문 검사에서도 실제 파일이 필요하며 가져오기 깊이는 128단계까지다.

[ParseDecl.cpp](dumlet/frontend/ParseDecl.cpp)의 `ParseGlobal`은 `class`, `interface`, `enum`을 먼저 구분하고 나머지 선언은 `ParseMember`에 맡긴다. 전역 선언 앞에는 `const`, `local`을 붙일 수 없다. 컴퓨트 속성은 선언 하나에 한 번만 쓰며 `async`와 타입 매개변수보다 앞에 놓는다. `compute`와 `computeFrames`는 `@` 뒤에서만 특별한 식별자다.

| 구분 | 파서가 읽는 범위 | 일반 컴파일에서 확인하는 조건 |
| --- | --- | --- |
| 컴퓨트 속성 | 전역 함수, 연산자, 제네릭 선언 앞에서 읽는다. 전역 변수 앞에서도 소비하지만 변수에는 저장하지 않는다. | [IR 생성기](dumlet/backend/lowering/AstLowerer.cpp)는 커널 하나에 본문과 `(int[], int[], int, int)` 매개변수를 요구한다. [일반 커널](test/async/vulkan/increment.dum)은 `@compute void`, [프레임 커널](test/async/vulkan/frames.dum)은 `@computeFrames async Task`로 선언하며 `--backend=spirv`를 쓴다. |
| 상속과 구현 | 클래스는 `extends` 뒤에 타입 하나, 이어서 `implements` 뒤에 타입 목록을 쓸 수 있다. 인터페이스는 `extends` 뒤에 목록을 쓴다. | `ParseClass`는 기반 클래스와 인터페이스에 기본 타입이나 배열이 오면 미지원 진단을 낸다. 함수 타입은 내부적으로 생성한 클래스 이름으로 등록된다. |
| 열거형 | 빈 본문도 허용한다. 마지막 상수 뒤에 쉼표를 붙일 수 없다. 명시한 초기화 식은 AST에 그대로 남는다. | 첫 항목의 값을 생략하면 0이고 이후 항목의 값을 생략하면 직전 값에 1을 더한다. 명시한 식은 [ValueEvaluator::EvaluateInt](dumlet/ValueEvaluator.cpp)로 계산할 수 있어야 한다. 앞 상수의 이름 참조나 0으로 나누기는 실패한다. 2147483647 다음에 값을 생략하면 범위 오류가 나며 새 값을 명시하면 그 값부터 다시 센다. |

열거형 초기화 식의 시프트 횟수는 0부터 31까지다. 선언 후 같은 열거형 값끼리는 `&`, `|`, `^`, 대응하는 복합 대입과 단항 `~`를 쓸 수 있다. 서로 다른 열거형이나 정수를 섞거나 시프트를 적용하려면 먼저 [정수로 변환](test/grammar/flags/permissions.dum)한다.

함수의 매개변수와 반환 타입, 클로저, 제네릭 타입 인수에서 배열의 원소 타입과 차원 수가 타입을 구별한다. 예를 들어 `int[]`, `float[]`, `int[][]`는 서로 다른 타입이다. 초기화 시 결정된 길이는 함수 시그니처에 포함되지 않는다. [배열 오버로드와 함수 타입 검사](test/grammar/expressions.py)를 참고한다.

타입 매개변수를 선언할 때는 `<T extends Base, U>`처럼 이름을 하나 이상 쓴다. 각 이름에는 `extends`와 상한 타입 하나를 붙일 수 있다. 비동기 함수는 아래의 `asyncTypeParameters` 규칙에 따라 상한 없는 이름만 받는다.

`--parse-only`와 `--dump-ast`에서는 `Parser::Unsupported`가 진단을 보류한다. 예를 들어 `class Child extends int {}`는 AST를 만들지만 일반 컴파일에서는 파서가 기반 클래스에 대한 미지원 진단을 낸다. 이 구분은 아래 생성자 이름과 전역 제네릭 생성자에도 적용된다.

```ebnf
compilationUnit ::= importDeclaration* globalStatement* EOF
importDeclaration ::= 'import' qualifiedName ';'
globalStatement
    ::= computeAttribute? (globalVariableDeclaration | globalMethodDeclaration | globalGenericMethodOrConstructorDecl)
      | typeDeclaration
      | ';'
computeAttribute ::= '@' ('compute' | 'computeFrames')
globalVariableDeclaration ::= type variableDeclarators ';'
globalMethodDeclaration ::= 'async'? type methodDeclaration | type operatorMethodDeclaration
globalGenericMethodOrConstructorDecl ::= genericMethodOrConstructorDecl
typeDeclaration ::= classOrInterfaceDeclaration
classOrInterfaceDeclaration ::= classDeclaration | interfaceDeclaration
modifiers ::= modifier*
classDeclaration ::= normalClassDeclaration | enumDeclaration
normalClassDeclaration ::= 'class' Identifier typeParameters? ('extends' type)? ('implements' typeList)? classBody
typeParameters ::= '<' typeParameter (',' typeParameter)* '>'
asyncTypeParameters ::= '<' Identifier (',' Identifier)* '>'
typeParameter ::= Identifier ('extends' typeBound)?
typeBound ::= type
enumDeclaration ::= ENUM Identifier enumBody
enumBody ::= '{' enumConstants? '}'
enumConstants ::= enumConstant (',' enumConstant)*
enumConstant ::= Identifier ('=' expression)?
interfaceDeclaration ::= normalInterfaceDeclaration
normalInterfaceDeclaration ::= 'interface' Identifier typeParameters? ('extends' typeList)? interfaceBody
typeList ::= type (',' type)*
classBody ::= '{' classBodyDeclaration* '}'
interfaceBody ::= '{' interfaceBodyDeclaration* '}'
```

| 구문 규칙 | 담당 함수 | 검증 사례 |
| --- | --- | --- |
| `compilationUnit` | `ParseCompilationUnit` | `test_imports`, `test_rejections` |
| `importDeclaration` | `ParseCompilationUnit`, `FrontendSession::Import` | `import_04.dum`, `test_imports` |
| `globalStatement` | `ParseGlobal`, `ParseCompilationUnit` | `class_03.dum`, `global_var_01.dum` |
| `computeAttribute` | `ParseMember` | `compute_kernel`, `compute_frames`, `attribute_on_variable` |
| `globalVariableDeclaration` | `ParseMember`, `ParseVariables` | `global_var_01.dum` |
| `globalMethodDeclaration` | `ParseMember`, `ParseParameters` | `function_03.dum`, `test_operators` |
| `globalGenericMethodOrConstructorDecl` | `ParseMember`, `ParseTypeParameters` | `generics_04.dum` |
| `typeDeclaration`, `classOrInterfaceDeclaration`, `classDeclaration` | `ParseGlobal` | `class_03.dum`, `interface_03.dum`, `enum_04.dum` |
| `modifiers` | `ParseModifiers` | `test_declarations` |
| `normalClassDeclaration` | `ParseClass` | `interface_03.dum` |
| `typeParameters`, `typeParameter`, `typeBound` | `ParseTypeParameters` | `test_declarations`, `generics_07.dum` |
| `asyncTypeParameters` | `IsAsyncModifier`, `ScanTypeArguments`, `ParseTypeParameters` | `async_generic`, `reject_async_bound` |
| `enumDeclaration`, `enumBody`, `enumConstants`, `enumConstant` | `ParseEnum` | `enum_04.dum`, `enum_05.dum`, `test_initializers` |
| `interfaceDeclaration`, `normalInterfaceDeclaration` | `ParseClass` | `interface_03.dum`, `generics_07.dum` |
| `typeList` | `ParseClass`, `ParseTypeValue` | `interface_03.dum`, `closure_05.dum` |
| `classBody`, `interfaceBody` | `ParseClass` | `class_03.dum`, `interface_03.dum` |

## 멤버와 변수

클래스와 인터페이스의 본문에는 빈 문장과 멤버 선언이 올 수 있다. 멤버 선언 앞에서 `ParseModifiers(false)`는 `const`만 읽는다. 반복해서 써도 속성 하나로 기록한다. `const` 뒤에는 실제 멤버 선언이 필요하다.

- 클래스에서 **생성자**는 타입 매개변수가 있으면 이를 읽은 직후, 없으면 멤버 이름 자리에서 식별자와 `(`가 연달아 올 때 인식한다. **소멸자**는 `~`로 시작하며 타입 매개변수와 인자를 받지 않는다. 둘 다 본문이 필요하다. 일반 컴파일에서는 이름이 소유 클래스와 일치해야 한다. 전역에서는 `<T> Build(T x) {}`처럼 제네릭 생성자 형태만 구문 검사를 통과하며 일반 컴파일에서 미지원 진단이 발생한다.
- 타입과 이름 뒤에 `(`가 오면 **함수**다. 선언 앞에 타입 매개변수가 있거나 이름이 연산자이면 매개변수 목록이 필요하다. 일반 전역 함수와 클래스 메서드는 본문 대신 `;`로 끝내면 외부 함수로 표시된다.
- **전역 변수와 필드**는 같은 타입의 이름을 쉼표로 나열하고 이름마다 초기화 식을 지정할 수 있다. 배열 초기화 목록에는 빈 목록 `{}`, 중첩 목록 `{{1}, {2}}`, 마지막 쉼표 `{1, 2,}`를 허용한다.
- **인터페이스**에서는 메서드 시그니처 뒤에 `;`가 필요하다. 필드, 생성자, 소멸자, 연산자와 메서드 본문은 허용하지 않는다. 클래스와 인터페이스 모두 매개변수가 없는 `GetType()` 메서드는 내장 기능과 충돌하므로 파서가 거부한다. 전역 함수나 인자를 받는 동명 메서드는 선언할 수 있다.
- **비동기 선언**을 판별하는 `IsAsyncModifier`는 `async` 뒤에 선택적인 타입 인수 목록, 반환 타입, 이름 식별자, `(`가 이어지는지 미리 살핀다. 따라서 `async f()`에서 `async`는 반환 타입 이름이다. 생성자와 연산자에는 이 수식어를 붙일 수 없다. `async <T> Task<T> f(T x)`는 인식하지만 `async <T extends A>`는 미리 읽는 타입 인수 목록에 `extends`를 허용하지 않아 실패한다. 비동기 함수 원형과 인터페이스의 비동기 메서드는 구문 검사를 통과해도 [PrepareAsync](dumlet/ASTContext.cpp)가 본문을 요구한다. 반환 타입에는 `Task` 또는 `Task<T>`를 쓴다.

중괄호 초기화 목록은 선언한 타입과 함께 검사한다. [ParseVariables](dumlet/frontend/ParseDecl.cpp)는 `int x = {};`의 구문 트리를 만들 수 있다. 일반 컴파일은 `array initializer requires an array type` 진단으로 거부한다. 스칼라 초기값은 `int x = 0;`처럼 식으로 지정한다.

- **배열 크기**는 초기화 목록마다 계산한다. `int[] a={1}, b={2,3,4};`의 두 배열은 각각 1개와 3개의 원소를 저장한다. 차원별 길이는 해당 깊이의 목록 중 가장 긴 길이를 따른다. 빈 목록의 최소 할당 길이는 1이다.
- **차원과 원소 타입**은 [배열 해석](dumlet/LocalResolver.cpp)과 [타입 검사](dumlet/TypeChecker.cpp)에서 확인한다. 예를 들어 `int[][] rows={{}, {1,2}, {}};`는 허용한다. `int[][] rows={{1}, 2};`는 중첩 깊이가 맞지 않고 `int[] a={"x"};`는 원소 타입이 맞지 않아 거부한다. 명시적인 `new T[] {...}`에도 같은 조건이 적용된다.
- **클래스 필드의 배열 초기화 목록**은 부모 생성자 호출 뒤, 현재 생성자 본문을 실행하기 전에 필드 선언 순으로 평가한다. 기본 생성자를 포함해 생성자마다 적용한다.
- **전역 배열 초기화 목록**을 실행하려면 본문이 있는 `main`이 필요하다. 단독 모듈의 `--parse-only`와 `--dump-ast`에는 필요하지 않다. [회귀 사례](test/grammar/declarations.py)는 이 단계별 결과와 진단을 대조한다.

연산자 함수는 `int operator&(int mask) { return bits & mask; }`처럼 선언한다. 전역 함수와 클래스 메서드 모두 제네릭 선언을 허용한다. 파서는 `operatorOp` 목록에 있는 기호와 매개변수 목록을 읽는다. `[]`는 두 토큰이며 `%`, `%=`, `!`는 오버로드할 수 없다.

[ValidateOperators](dumlet/OperatorResolver.cpp)는 본문, 피연산자 수, 중복 시그니처 등을 검사한다. 전역 함수는 모든 피연산자를 매개변수로 받고 적어도 하나에 클래스 또는 제네릭 타입이 필요하다. 메서드에서는 `this`도 피연산자 수에 포함한다. `+`와 `-`는 단항 또는 이항이고 `~`는 단항이다. `[]`는 인덱스 하나를 받는 메서드로만 선언한다. 그 밖의 연산자는 이항이다.

아래 `void` 전용 규칙은 기존 문법의 이름을 유지한 것이다. `void`도 `type`에 포함되며 파서는 같은 경로에서 처리한다.

```ebnf
classBodyDeclaration ::= ';' | modifiers memberDecl
memberDecl
    ::= genericMethodOrConstructorDecl
      | memberDeclaration
      | 'void' Identifier voidMethodDeclaratorRest
      | Identifier constructorDeclaratorRest
      | '~' Identifier destructorDeclaratorRest
memberDeclaration ::= 'async'? type methodDeclaration | type (operatorMethodDeclaration | fieldDeclaration)
genericMethodOrConstructorDecl
    ::= typeParameters genericMethodOrConstructorRest
      | 'async' asyncTypeParameters type methodDeclaration
genericMethodOrConstructorRest
    ::= type (methodDeclaration | operatorMethodDeclaration)
      | Identifier constructorDeclaratorRest
methodDeclaration ::= Identifier methodDeclaratorRest
operatorMethodDeclaration ::= 'operator' operatorOp methodDeclaratorRest
operatorOp ::= '+' | '-' | '*' | '/' | '&&' | '||' | '==' | '!=' | '+=' | '-=' | '*=' | '/=' | '[' ']'
             | '&' | '|' | '^' | '~' | '<<' | '>>' | '&=' | '|=' | '^=' | '<<=' | '>>='
closureDeclaration ::= closureParameters methodBody
                     | 'async' formalParameters '->' 'Task' typeArguments? methodBody
fieldDeclaration ::= variableDeclarators ';'
interfaceBodyDeclaration ::= modifiers interfaceMemberDecl | ';'
interfaceMemberDecl
    ::= 'async'? interfaceMethodOrFieldDecl
      | interfaceGenericMethodDecl
      | 'void' Identifier voidInterfaceMethodDeclaratorRest
interfaceMethodOrFieldDecl ::= type Identifier interfaceMethodOrFieldRest
interfaceMethodOrFieldRest ::= interfaceMethodDeclaratorRest
methodDeclaratorRest ::= formalParameters (methodBody | ';')
voidMethodDeclaratorRest ::= methodDeclaratorRest
interfaceMethodDeclaratorRest ::= formalParameters ';'
interfaceGenericMethodDecl ::= (typeParameters | 'async' asyncTypeParameters) type Identifier interfaceMethodDeclaratorRest
voidInterfaceMethodDeclaratorRest ::= interfaceMethodDeclaratorRest
constructorDeclaratorRest ::= formalParameters constructorBody
destructorDeclaratorRest ::= '(' ')' destructorBody
variableDeclarators ::= variableDeclarator (',' variableDeclarator)*
variableDeclarator ::= variableDeclaratorId ('=' variableInitializer)?
variableDeclaratorId ::= Identifier
variableInitializer ::= arrayInitializer | expression
arrayInitializer ::= '{' (variableInitializer (',' variableInitializer)* (',')?)? '}'
modifier ::= 'const'
enumConstantName ::= Identifier
```

| 구문 규칙 | 담당 함수 | 검증 사례 |
| --- | --- | --- |
| `classBodyDeclaration` | `ParseClass`, `ParseMember` | `class_03.dum`, `test_declarations` |
| `memberDecl`, `memberDeclaration` | `ParseMember` | `class_01.dum`, `delete_01.dum` |
| `genericMethodOrConstructorDecl`, `genericMethodOrConstructorRest` | `ParseMember`, `ParseTypeParameters` | `generics_04.dum`, `generics_05.dum` |
| `methodDeclaration` | `ParseMember`, `ParseParameters` | `function_03.dum` |
| `operatorMethodDeclaration`, `operatorOp` | `ParseMember`, `ParseOperatorName` | `test_operators`, `declare_operator_*` |
| `closureDeclaration` | `IsClosure`, `ParseClosure` | `closure_arity`, `async_typed_closure` |
| `fieldDeclaration` | `ParseMember`, `ParseVariables` | `class_01.dum` |
| `interfaceBodyDeclaration` | `ParseClass`, `ParseMember` | `interface_03.dum`, `test_declarations` |
| `interfaceMemberDecl`, `interfaceMethodOrFieldDecl`, `interfaceMethodOrFieldRest` | `ParseMember` | `test_declarations` |
| `methodDeclaratorRest`, `voidMethodDeclaratorRest` | `ParseMember`, `ParseParameters`, `ParseBlock` | `class_03.dum`, `function_03.dum` |
| `interfaceMethodDeclaratorRest` | `ParseMember`, `ParseParameters` | `test_declarations` |
| `interfaceGenericMethodDecl` | `ParseMember`, `ParseTypeParameters` | `test_declarations`, `async_generic_interface` |
| `voidInterfaceMethodDeclaratorRest` | `ParseMember`, `ParseParameters` | `interface_03.dum` |
| `constructorDeclaratorRest` | `ParseMember`, `ParseParameters`, `ParseBlock` | `class_03.dum` |
| `destructorDeclaratorRest` | `ParseMember`, `ParseBlock` | `delete_01.dum` |
| `variableDeclarators`, `variableDeclarator`, `variableDeclaratorId` | `ParseVariables`, `ParseParameters` | `for_while_01.dum`, `function_03.dum` |
| `variableInitializer` | `ParseVariables`, `ParseExpression`, `ParseArrayInitializer` | `arr_06.dum`, `test_initializers` |
| `arrayInitializer` | `ParseArrayInitializer` | `arr_06.dum`, `test_initializers` |
| `modifier` | `ParseModifiers` | `test_declarations` |
| `enumConstantName` | `ParseSwitch`, `ParseExpression` | `test_control_flow` |

## 타입과 매개변수

[ParseType.cpp](dumlet/frontend/ParseType.cpp)의 `ParseNamedType`은 기본 타입 또는 식별자 하나를 읽는다. 식별자 뒤에 타입 인수 목록을 붙이면 인수가 하나 이상 필요하며 각각 배열이나 함수 타입일 수 있다. 중첩 제네릭의 닫는 기호는 `Box<Box<int> >`처럼 나눈다. 붙여 쓴 `>>`는 오른쪽 시프트 토큰 하나다. 배열 타입은 `int[][] a`처럼 타입 이름과 타입 인수 뒤에 빈 `[]`를 반복해서 쓴다. 길이는 `new int[4]` 같은 생성식에서 지정한다.

| 형태 | 예시 | 파서 동작 |
| --- | --- | --- |
| 함수 타입 | `(int, float) -> bool` | 괄호 안에 타입만 쓴다. `->` 오른쪽은 다시 완전한 타입으로 읽는다. `() -> int[]`의 배열은 반환 타입에 속하며 `(() -> int)[]`처럼 타입만 괄호로 묶는 문법은 없다. |
| 함수·클로저의 매개변수 | `(const int x, local object y)` | 타입마다 이름이 필요하다. `const`와 `local`은 타입 앞에 임의 순서로 반복할 수 있다. 기본값, 가변 인자, 마지막 쉼표는 허용하지 않는다. |
| 클로저 | `(int x) -> int { return x + 1; }` | `IsClosure`가 이름이 있는 매개변수 목록, 화살표, 반환 타입과 여는 중괄호까지 확인한다. 매개변수가 없으면 `()`를 쓴다. |
| 비동기 클로저 | `async (int x) -> Task<int> { return x; }` | `ParseClosure`는 반환 타입 이름이 `Task`인지 구문 분석 중에 검사한다. `Task`는 식별자다. 타입 인수가 있으면 [제네릭 처리](dumlet/Generics.cpp)에서 개수와 결과 타입을 검사한다. `Task<void>`나 중첩 `Task`는 허용하지 않는다. |

`ClosureBase`는 같은 시그니처의 함수 타입과 클로저에 공통 기반 클래스를 만든다. 각 클로저 본문은 별도의 클래스에 들어가며 본문에 들어갈 때마다 `await`를 읽는 문맥도 새로 정한다. 구문 분석에서 `void`는 타입이므로 변수 자리에도 올 수 있지만 일반 컴파일은 `void` 변수와 매개변수를 거부한다. 문자 리터럴과 문자열 리터럴은 모두 `StringLiteralNode`로 기록된다.

```ebnf
type ::= (classOrInterfaceType | primitiveType) ('[' ']')* | functionType
classOrInterfaceType ::= Identifier typeArguments?
functionType ::= '(' typeList? ')' '->' type
primitiveType ::= 'bool' | 'int' | 'float' | 'void' | 'string' | 'object' | 'type'
variableModifier ::= 'const' | 'local'
typeArguments ::= '<' typeArgument (',' typeArgument)* '>'
typeArgument ::= type
formalParameters ::= '(' formalParameterDecls? ')'
closureParameters ::= formalParameters '->' type
formalParameterDecls ::= variableModifiers type formalParameterDeclsRest
formalParameterDeclsRest ::= variableDeclaratorId (',' formalParameterDecls)?
methodBody ::= block
constructorBody ::= block
destructorBody ::= block
qualifiedName ::= Identifier
literal ::= IntegerLiteral | FloatingPointLiteral | CharacterLiteral | StringLiteral | BooleanLiteral | NullLiteral
```

| 구문 규칙 | 담당 함수 | 검증 사례 |
| --- | --- | --- |
| `type` | `ParseType`, `ParseTypeValue` | `arr_06.dum`, `closure_05.dum` |
| `classOrInterfaceType` | `ParseNamedType` | `generics_12.dum` |
| `functionType` | `ParseTypeValue`, `ClosureBase` | `closure_05.dum` |
| `primitiveType` | `ParseNamedType` | `object_01.dum`, `casting_01.dum`, `test_reflection` |
| `variableModifier` | `ParseModifiers` | `local_01.dum`, `test_declarations` |
| `typeArguments`, `typeArgument` | `ParseNamedType`, `ParseTypeArguments` | `generics_12.dum`, `test_rejections` |
| `formalParameters` | `ParseParameters` | `function_03.dum` |
| `closureParameters` | `ParseClosure`, `ParseParameters` | `closure_05.dum` |
| `formalParameterDecls`, `formalParameterDeclsRest` | `ParseParameters` | `function_03.dum`, `test_declarations` |
| `methodBody` | `ParseBlock` | `class_03.dum` |
| `constructorBody` | `ParseBlock` | `class_03.dum` |
| `destructorBody` | `ParseBlock` | `delete_01.dum` |
| `qualifiedName` | `ParseCompilationUnit` | `import_04.dum`, `test_imports` |
| `literal` | `ParseLiteral` | `test_literals` |

## 블록과 문장

[ParseStmt.cpp](dumlet/frontend/ParseStmt.cpp)는 블록과 `switch`의 각 그룹 안에서 지역 선언과 문장을 구분한다. [Parser.cpp](dumlet/frontend/Parser.cpp)의 `IsLocalDeclaration`은 `const`와 `local`을 건너뛰고 타입, 식별자, 이어지는 `;`·`,`·`=`을 확인한다. `for` 초기화 위치에서는 `:`도 허용한다. 따라서 블록 안의 `a < b > c;`는 `a<b>` 타입의 변수 `c` 선언으로 읽는다. 비교식으로 읽으려면 `(a < b) > c;`처럼 묶는다. 실제 타입과 연산이 유효한지는 이후에 검사한다.

- `if`, `else`, `for`, `while`, `do`의 본문과 `label:` 뒤에는 문장 하나가 온다. 지역 선언을 넣으려면 중괄호로 블록을 만든다. `else`는 아직 `else`가 없는 가장 가까운 `if`와 결합한다.
- 일반 `for`의 세 절은 각각 생략할 수 있고 세미콜론 두 개는 남긴다. 초기화에는 선언 한 개 또는 식 목록을 쓰고 조건에는 식 하나, 갱신에는 식 목록을 쓴다. `for (int i = 0, j = 9; i < j; i++, j--)`처럼 한 선언에서 여러 변수를 만들 수 있다. `continue`를 만나면 갱신 절을 거쳐 조건을 다시 검사한다.
- 대입과 복합 대입은 독립된 문장이다. `if (x = 1)`, `x = y = 1;`, `for (i = 0; i < n; i += 1)`은 거부된다. 선언의 초기값에는 별도 규칙인 `variableInitializer`를 쓴다. 쉼표로 여러 식을 나열하는 문법은 인수 목록과 `for`의 초기화·갱신 절에 있다.
- `switch`는 빈 본문도 허용한다. 연속된 레이블을 한 그룹으로 묶고 `default`는 전체에서 한 번만 허용한다. `constantExpression`은 규칙 이름이며 `case`에 함수 호출을 포함한 식도 쓸 수 있다. [DVM 변환](dumlet/backend/lowering/AstLowerer.cpp)은 선택식을 한 번 평가한 뒤 소스 순서로 일치하는 `case`를 찾는다. 일치하지 않으면 `default`로 가고, 이마저 없으면 종료한다. 그룹 끝에서 `break` 등으로 흐름을 바꾸지 않으면 다음 그룹의 본문으로 이어진다.
- `for (Item item : entries)`처럼 쓰는 확장 `for`와 `break outer;`·`continue outer;`처럼 레이블을 지정한 점프는 구문 분석까지만 지원한다. 일반 컴파일에서는 각각 `enhanced for`, `labeled break or continue` 진단이 발생한다.

```ebnf
block ::= '{' blockStatement* '}'
blockStatement ::= localVariableDeclarationStatement | statement
localVariableDeclarationStatement ::= localVariableDeclaration ';'
localVariableDeclaration ::= variableModifiers type variableDeclarators
variableModifiers ::= variableModifier*
statement
    ::= block
      | 'if' parExpression statement ('else' statement)?
      | 'for' '(' forControl ')' statement
      | 'while' parExpression statement
      | 'do' statement 'while' parExpression ';'
      | 'switch' parExpression '{' switchBlockStatementGroups '}'
      | 'return' expression? ';'
      | 'break' Identifier? ';'
      | 'continue' Identifier? ';'
      | 'delete' destroyer ';'
      | ';'
      | assignmentStatement ';'
      | statementExpression ';'
      | Identifier ':' statement
switchBlockStatementGroups ::= switchBlockStatementGroup*
switchBlockStatementGroup ::= switchLabel+ blockStatement*
switchLabel ::= 'case' enumConstantName ':' | 'case' constantExpression ':' | 'default' ':'
forControl ::= enhancedForControl | forInit? ';' expression? ';' forUpdate?
forInit ::= localVariableDeclaration | expressionList
enhancedForControl ::= variableModifiers type Identifier ':' expression
forUpdate ::= expressionList
assignmentStatement ::= conditionalExpression assignmentOperator expression
parExpression ::= '(' expression ')'
expressionList ::= expression (',' expression)*
statementExpression ::= expression
constantExpression ::= expression
```

| 구문 규칙 | 담당 함수 | 검증 사례 |
| --- | --- | --- |
| `block` | `ParseBlock` | `class_03.dum` |
| `blockStatement` | `ParseBlockItem`, `IsLocalDeclaration` | `local_01.dum` |
| `localVariableDeclarationStatement`, `localVariableDeclaration` | `ParseLocalVariables`, `ParseVariables` | `for_while_01.dum` |
| `variableModifiers` | `ParseModifiers` | `local_01.dum`, `test_declarations` |
| `statement` | `ParseStatement`, `ParseBody`, `ParseDelete` | `test_control_flow`, `dowhile_01.dum`, `delete_01.dum` |
| `switchBlockStatementGroups`, `switchBlockStatementGroup`, `switchLabel` | `ParseSwitch` | `switch_02.dum`, `test_control_flow` |
| `forControl`, `forInit` | `ParseFor` | `for_while_02.dum`, `test_control_flow` |
| `enhancedForControl` | `ParseFor` | `test_control_flow`, `test_unsupported` |
| `forUpdate` | `ParseFor`, `ParseExpressionList` | `for_while_02.dum` |
| `assignmentStatement` | `ParseExpressionOrAssignment`, `ParseExpressionImpl` | `test_compound_assignment`, `test_rejections` |
| `parExpression` | `ParseParenthesized`, `ParsePrimary` | `if_01.dum`, `precedence.dum` |
| `expressionList` | `ParseExpressionList` | `function_03.dum`, `test_control_flow` |
| `statementExpression` | `ParseExpressionOrAssignment` | `function_03.dum` |
| `constantExpression` | `ParseSwitch`, `ParseExpression` | `switch_expression.dum`, `switch_02.dum` |

## 식과 우선순위

[ParseExpr.cpp](dumlet/frontend/ParseExpr.cpp)의 `ParseExpressionImpl`은 식의 시작에서 매개변수 목록, `->`, 반환 타입, 여는 중괄호까지 보이면 클로저를 읽는다. 맨 앞에 `async`가 올 수도 있다. 나머지 식은 조건식부터 읽는다. 대입문을 읽는 위치에서만 조건식 뒤의 대입 연산자와 오른쪽 식을 추가로 읽는다. 왼쪽 대상에 값을 쓸 수 있는지는 이후에 검사한다.

- 아래 규칙에서 `conditionalOrExpression`부터 `multiplicativeExpression`까지 아래로 갈수록 결합이 강하다. 같은 우선순위의 이항 연산은 왼쪽부터 묶는다. `is`는 관계 연산보다 약하고 동등 비교보다 강하며 한 `isExpression`에서 한 번만 쓴다. `x is T == true`는 `(x is T) == true`다.
- 조건식의 참 분기는 `expression`이고 거짓 분기는 `conditionalExpression`이다. `a ? b : c ? d : e`는 `a ? b : (c ? d : e)`로 묶인다. 거짓 분기에 클로저를 직접 넣으려면 `ok ? f : (()->int { return 0; })`처럼 괄호로 감싼다.
- 단항 연산과 캐스트는 오른쪽의 단항식을 피연산자로 받는다. 호출·멤버·인덱스 선택이 먼저 결합하고 그 뒤에 후위 `++` 또는 `--`를 한 번 붙일 수 있다. 전위 증감과 `x++--`는 거부된다. 십진수 `-2147483648`은 예외로 부호와 정수를 합쳐 하나의 정수 리터럴로 만든다. `-(2147483648)`의 괄호 안 양수는 허용 범위를 벗어난다.

```ebnf
expression ::= closureDeclaration | conditionalExpression
assignmentOperator ::= '=' | '+=' | '-=' | '*=' | '/=' | '&=' | '|=' | '^=' | '%=' | '<<=' | '>>='
conditionalExpression ::= conditionalOrExpression ('?' expression ':' conditionalExpression)?
conditionalOrExpression ::= conditionalAndExpression (logicOrOp conditionalAndExpression)*
logicOrOp ::= '||'
conditionalAndExpression ::= inclusiveOrExpression (logicAndOp inclusiveOrExpression)*
logicAndOp ::= '&&'
inclusiveOrExpression ::= exclusiveOrExpression (bitOrOp exclusiveOrExpression)*
bitOrOp ::= '|'
exclusiveOrExpression ::= andExpression (bitXorOp andExpression)*
bitXorOp ::= '^'
andExpression ::= equalityExpression (bitAndOp equalityExpression)*
bitAndOp ::= '&'
equalityExpression ::= isExpression (equalityOp isExpression)*
equalityOp ::= '==' | '!='
isExpression ::= relationalExpression ('is' type)?
relationalExpression ::= shiftExpression (relationalOp shiftExpression)*
relationalOp ::= '<=' | '>=' | '<' | '>'
shiftExpression ::= additiveExpression (shiftOp additiveExpression)*
shiftOp ::= '<<' | '>>'
additiveExpression ::= multiplicativeExpression (additiveOp multiplicativeExpression)*
additiveOp ::= '+' | '-'
multiplicativeExpression ::= unaryExpression (multiplicativeOp unaryExpression)*
multiplicativeOp ::= '*' | '/' | '%'
unaryExpression ::= ('+' | '-') unaryExpression | unaryExpressionNotPlusMinus
unaryExpressionNotPlusMinus ::= ('~' | '!') unaryExpression | awaitExpression | castExpression | postfixExpression
awaitExpression ::= 'await' unaryExpression
castExpression ::= '(' Identifier ')' unaryExpressionNotPlusMinus
                 | '(' (primitiveType | Identifier typeArguments) ('[' ']')* ')' unaryExpression
                 | '(' Identifier ('[' ']')+ ')' unaryExpression
                 | '(' functionType ')' unaryExpression
postfixExpression ::= primary selector* ('++' | '--')?
```

| 구문 규칙 | 담당 함수 | 검증 사례 |
| --- | --- | --- |
| `expression` | `ParseExpression`, `ParseExpressionImpl`, `IsClosure`, `ParseConditional` | `closure_05.dum`, `test_expressions` |
| `assignmentOperator` | `ParseExpressionImpl`, `AssignmentOp` | `test_compound_assignment` |
| `conditionalExpression` | `ParseConditional` | `test_expressions` |
| `conditionalOrExpression`, `logicOrOp` | `ParseLogicalOr` | `binop_01.dum`, `test_expressions` |
| `conditionalAndExpression`, `logicAndOp` | `ParseLogicalAnd` | `binop_01.dum`, `test_expressions` |
| `inclusiveOrExpression`, `bitOrOp` | `ParseBitOr` | `test_expressions` |
| `exclusiveOrExpression`, `bitXorOp` | `ParseBitXor` | `test_expressions` |
| `andExpression`, `bitAndOp` | `ParseBitAnd` | `test_expressions` |
| `equalityExpression`, `equalityOp` | `ParseEquality` | `test_expressions` |
| `isExpression` | `ParseIs` | `test_reflection`, `test_expression_tree` |
| `relationalExpression`, `relationalOp` | `ParseRelational` | `if_01.dum`, `test_expressions` |
| `shiftExpression`, `shiftOp` | `ParseShift` | `test_expressions` |
| `additiveExpression`, `additiveOp` | `ParseAdditive` | `test_expressions` |
| `multiplicativeExpression`, `multiplicativeOp` | `ParseMultiplicative` | `test_expressions` |
| `unaryExpression` | `ParseUnary` | `test_expressions` |
| `unaryExpressionNotPlusMinus` | `ParseUnary` | `test_expressions`, `precedence.dum` |
| `awaitExpression` | `ParseUnary`, `FunctionContext` | `async_body.dum`, `sync_closure_await` |
| `castExpression` | `ParseCast`, `IsCast` | `casting_01.dum`, `cast_forms` |
| `postfixExpression` | `ParsePostfix`, `ParseSelectors` | `updates.dum`, `chained_selectors` |

### 괄호와 캐스트 판별

`IsCast`는 괄호 안 전체가 타입 문법에 맞고 다음 토큰이 단항식의 시작이면 캐스트로 읽는다. 타입 이름의 실제 선언은 이 단계에서 확인하지 않는다. `(T)(U)x`는 연속 캐스트이고 `(f)(x)`도 `f` 타입으로의 캐스트다. 함수 변수 호출은 `f(x)`로 쓴다.

괄호 안에 식별자 하나만 있고 다음 토큰이 `+` 또는 `-`이면 `(x) - y`처럼 이항 연산으로 읽는다. 음수를 사용자 타입으로 캐스트하는 구문은 `(T)(-y)`다. `(int)-y`, `(Box<int>)-y`, `(T[])-y`는 모두 캐스트 구문이다. 실제로 허용하는 변환은 타입 검사에 따른다.

### 비동기 본문에서의 식

`await`는 현재 함수나 클로저가 `async`일 때 단항식 시작 위치에서 연산자가 된다. 이때 `await task;`는 지역 선언으로 판별하지 않는다. `await f(x) + 1`은 `(await f(x)) + 1`이고 `(T)await f(x)`는 대기 결과를 캐스트한다. 구문 분석 뒤에는 피연산자가 `Task` 또는 `Task<T>`인지 검사한다. 값이 필요한 곳에는 결과가 있는 작업을 쓴다.

동기 본문에서 `await(x)`는 함수 호출이며 `await x;`는 블록 안에서 타입 이름 `await`와 변수 이름 `x`인 선언으로 읽힐 수 있다. 동기 본문의 `await f(...)`처럼 `await`, 식별자, 여는 괄호가 이어지면 `ASYNC_CONTEXT` 구문 오류가 난다. `obj.await()`의 멤버 이름은 두 문맥 모두에서 허용된다. 중첩 클로저는 자체 `async` 여부를 따르고 클로저를 벗어나면 바깥 문맥을 복원한다.

### 실행 중 타입 확인

`x is T`는 참조를 한 번 평가하고 실제 타입, 조상 클래스와 구현한 인터페이스를 확인한다. `null`이면 거짓이다. 양쪽에는 참조 타입이 필요하다. `x is object`와 `x is int[]`는 가능하지만 `x is int`는 타입 검사에서 거부된다. 이전 표기 `instanceof`는 `is`로 바꾼다. `is`, `type`, `typeof`는 예약어다. `isReady`, `typeName`, `typeofValue`와 대문자 `Type`은 식별자다.

`typeof(T)`는 타입을 받아 객체 생성 없이 `type` 값을 돌려준다. `typeof(int)`와 `typeof(string)`도 가능하다. [이름 해석 단계](dumlet/LocalResolver.cpp)에서 `void`, 열거형, 함수·클로저 타입, `type` 자체는 거부한다. `x.GetType()`은 실제 객체의 타입을 돌려주고, 빈 참조이면 실행 오류다. `type actual = x.GetType();`처럼 선언하고 `actual.Name`으로 이름을 읽는다. `type` 값은 `==`와 `!=`로 비교한다. `Name`에 대입하거나 인자 없는 인스턴스 메서드 `GetType()`을 정의할 수 없다. [사용 예제](test/reflection/ok/player.dum)에서 두 검사 결과를 비교할 수 있다.

## 기본식, 호출, 생성과 해제

일반 함수와 메서드는 식별자 바로 뒤 또는 명시적 타입 인수 뒤에 호출 괄호를 붙인다. `f().items[i].read()`처럼 호출 결과에 멤버 접근이나 인덱스를 이어 붙일 수 있다. `f()()`와 `values[i]()`는 거부된다. `this[i]`는 구문 분석까지만 지원한다.

- `ParseExplicitTypeArgs`는 식별자 뒤의 `<...>`가 완전한 타입 인수 목록인지 확인한다. 그 뒤에 식별자, 리터럴, `typeof`, `operator`, `this`, `new`, `!`, `~`가 오면 두 꺾쇠를 비교 연산자로 남긴다. 식 위치에서 `a < b > c`는 비교식이고 `a < b > (c)`는 `a<b>(c)` 호출이다. `f<T>;`와 같은 호출 없는 타입 인수는 구문 분석까지만 허용한다.
- 선언한 연산자 함수는 `a.operator&(mask)`, `operator&(a, mask)`, `a.operator[](i)`처럼 이름으로도 호출할 수 있다. 연산자 기호 바로 뒤에 인수 목록을 쓴다.
- `new` 뒤에는 이름이 있는 타입 또는 기본 타입을 쓰고 생성자 인수나 배열 차원을 지정한다. 배열을 만들 때는 모든 차원의 길이를 명시하거나, 길이를 모두 비우고 초기화 목록을 제공한다. `new int[2][3]`의 두 대괄호는 모두 차원이다. `(new int[2])[0]`은 구문상 인덱싱으로 읽히지만 현재 이름 해석 단계에서 거부된다. 배열을 변수에 담은 뒤 `a[0]`처럼 접근한다.
- `delete`의 대상은 식별자로 시작하고 멤버·인덱스 선택자를 붙일 수 있다. `delete owner.items[i];`는 허용된다. `delete this.item;`, `delete new T();`, `delete make();`와 `delete (item);`는 구문 오류다.

`A.f(args)`에서 `A`가 보이는 변수나 필드이면 기존 객체 호출 규칙을 따른다. 값이 없고 `A`가 현재 인스턴스 메서드의 조상 클래스라면 [조상 메서드 명시 호출](docs/2026-12-13_Dumlet_조상_클래스_메서드_명시_호출_개발계획_completed.md)로 해석한다. 지정한 클래스부터 부모 방향으로 재정의와 오버로드를 확인하고, 선택한 구현을 현재 객체에 직접 호출한다. 클로저에서는 바깥 메서드의 객체를 캡처한다. `A.f().g()`의 `g()`는 반환 객체의 일반 메서드 호출이다. `super`는 일반 식별자로 읽는다.

```ebnf
typeOfExpression ::= 'typeof' '(' type ')'
primary ::= typeOfExpression | parExpression | 'this' | literal | 'new' creator | 'operator' operatorOp arguments
          | Identifier identifierSuffix?
identifierSuffix ::= arguments | typeArguments arguments?
creator ::= createdName (arrayCreatorRest | classCreatorRest)
createdName ::= classOrInterfaceType | primitiveType
arrayCreatorRest ::= '[' (']' ('[' ']')* arrayInitializer | expression ']' ('[' expression ']')*)
classCreatorRest ::= arguments
destroyer ::= Identifier selector*
selector ::= '.' Identifier identifierSuffix? | '.' 'operator' operatorOp arguments | '[' expression ']'
arguments ::= '(' expressionList? ')'
```

| 구문 규칙 | 담당 함수 | 검증 사례 |
| --- | --- | --- |
| `typeOfExpression` | `ParsePrimary` | `test_reflection` |
| `primary` | `ParsePrimary`, `ParseExplicitTypeArgs`, `ParseOperatorName` | `function_03.dum`, `test_expressions`, `test_operators` |
| `identifierSuffix` | `ParseExplicitTypeArgs`, `ParseInvocation`, `ParseSelectors` | `function_03.dum`, `explicit_type_arguments` |
| `creator` | `ParseCreator` | `arr_10.dum` |
| `createdName` | `ParseCreatedName` | `generics_12.dum` |
| `arrayCreatorRest` | `ParseCreator`, `ParseArrayInitializer` | `arr_06.dum`, `arr_10.dum` |
| `classCreatorRest` | `ParseCreator`, `ParseArguments` | `function_03.dum` |
| `destroyer` | `ParseDelete`, `ParseDestroyer` | `delete_01.dum`, `arr_10.dum` |
| `selector` | `ParseSelectors`, `ParseOperatorName` | `arr_10.dum`, `function_03.dum`, `test_operators` |
| `arguments` | `ParseArguments`, `ParseExpressionList` | `function_03.dum` |

## 어휘 규칙

[Lexer.cpp](dumlet/frontend/Lexer.cpp)는 현재 위치에서 가장 긴 토큰을 읽는다. [Token.h](dumlet/frontend/Token.h)에 정의된 종류가 토큰으로 출력되고, 숫자의 자릿수처럼 토큰 내부를 정의하는 보조 규칙은 따로 출력되지 않는다. 구문에 직접 쓰인 `delete`와 `->`에는 각각 `DELETE_KW`와 `ARROW`라는 이름을 붙였다.

- `[...]`는 문자 집합, `~[...]`는 그 집합에 없는 문자 하나, `.`은 임의의 문자 하나다. `!`는 뒤의 패턴이 없는지 입력을 소비하지 않고 확인한다.
- 입력은 UTF-8이며 파일 맨 앞의 BOM은 건너뛴다. [SourceManager.cpp](dumlet/frontend/SourceManager.cpp)는 원본 바이트 구간을 시작 포함, 끝 제외로 저장한다. 줄 번호는 1부터, 열 번호는 0부터 시작한다. LF에서 줄을 바꾸고 열은 탭을 포함해 코드 포인트 단위로 센다.
- `test_source_positions`와 `test_recovery`가 빈 파일, BOM, 여러 바이트로 인코딩되는 문자, 줄바꿈, 잘못된 UTF-8 및 오류 위치를 검사한다.

### 문맥 키워드

렉서는 `async`, `await`, `Task`, `compute`, `computeFrames`를 모두 `Identifier`로 내보낸다. 구문 규칙에서 이 철자를 따옴표로 표기하면 파서가 해당 위치에서 철자를 검사한다. `delay`, `nextFrame`, `cancel`은 호출 형태로 쓴다. `@` 다음에 올 수 있는 컴퓨트 특성은 `compute`와 `computeFrames` 두 가지다.

`async`는 반환 타입과 함수 이름, 여는 괄호가 이어지는 선언이나 클로저를 수식한다. 제네릭 함수에서는 `async <T> Task<T> f(T x)`처럼 타입 매개변수 앞에 쓴다. `await`는 해당 비동기 본문에서 호출·멤버·인덱스 다음으로 강하게 결합한다. 동기 함수의 기존 식별자와 `obj.await()`는 유지된다. 중첩 클로저의 문맥은 새로 시작한다.

비동기 진입점은 `async Task main()`이다. `Task` 본문은 값을 반환하지 않고 `Task<T>` 본문은 T를 반환한다. `await delay(0)`과 `await nextFrame()`은 다음 프레임까지 기다린다. 생성·취소·결과 수명과 컴퓨트 진입점의 제약은 [비동기 구현 문서](docs/2026-12-24_Dumlet_async_await_개발계획_completed.md)에 정리한다.

### 예약어

식별자 전체가 예약어와 일치할 때만 예약어가 된다. 예를 들어 `operator`는 예약어이고 `operator2`는 식별자다. 구문 규칙에서 쓰지 않는 `public`과 `static`도 예약어다. `test_words`가 이 구분을 검증한다.

```ebnf
ASSERT ::= 'assert'
BOOL ::= 'bool'
BREAK ::= 'break'
BYTE ::= 'byte'
CASE ::= 'case'
CATCH ::= 'catch'
CHAR ::= 'char'
CLASS ::= 'class'
CONST ::= 'const'
CONTINUE ::= 'continue'
DEFAULT ::= 'default'
DO ::= 'do'
DOUBLE ::= 'double'
ELSE ::= 'else'
ENUM ::= 'enum'
EXTENDS ::= 'extends'
FLOAT ::= 'float'
FOR ::= 'for'
IF ::= 'if'
GOTO ::= 'goto'
IMPLEMENTS ::= 'implements'
IMPORT ::= 'import'
IS ::= 'is'
TYPEOF ::= 'typeof'
INT ::= 'int'
INTERFACE ::= 'interface'
LONG ::= 'long'
LOCAL ::= 'local'
NEW ::= 'new'
OBJECT ::= 'object'
OPERATOR ::= 'operator'
PACKAGE ::= 'package'
PRIVATE ::= 'private'
PROTECTED ::= 'protected'
PUBLIC ::= 'public'
RETURN ::= 'return'
SHORT ::= 'short'
STATIC ::= 'static'
STRING ::= 'string'
SWITCH ::= 'switch'
THIS ::= 'this'
TYPE ::= 'type'
VOID ::= 'void'
VOLATILE ::= 'volatile'
WHILE ::= 'while'
DELETE_KW ::= 'delete'
```

### 정수

숫자 사이에는 밑줄을 여러 개 쓸 수 있다. `test_numbers`는 토큰이 어디서 끝나는지도 검사한다. 예를 들어 `09`는 두 정수로 나뉘고 `1_`는 정수와 식별자로 나뉜다.

[ParseLiteral](dumlet/frontend/ParseExpr.cpp)은 밑줄과 `l`, `L` 접미사를 제거하고 32비트 정수로 변환한다. 양의 십진수는 2147483647까지 허용하며 `-2147483648`은 [단항식](#식과-우선순위)에서 별도로 처리한다. 2·8·16진수는 부호 없는 32비트 패턴 전체를 쓸 수 있다. `0xFFFFFFFFL`의 값은 -1이다.

```ebnf
IntegerLiteral ::= DecimalIntegerLiteral | HexIntegerLiteral | OctalIntegerLiteral | BinaryIntegerLiteral
DecimalIntegerLiteral ::= DecimalNumeral IntegerTypeSuffix?
HexIntegerLiteral ::= HexNumeral IntegerTypeSuffix?
OctalIntegerLiteral ::= OctalNumeral IntegerTypeSuffix?
BinaryIntegerLiteral ::= BinaryNumeral IntegerTypeSuffix?
IntegerTypeSuffix ::= [lL]
DecimalNumeral ::= '0' | NonZeroDigit (Digits? | Underscores Digits)
Digits ::= Digit (DigitsAndUnderscores? Digit)?
Digit ::= '0' | NonZeroDigit
NonZeroDigit ::= [1-9]
DigitsAndUnderscores ::= DigitOrUnderscore+
DigitOrUnderscore ::= Digit | '_'
Underscores ::= '_'+
HexNumeral ::= '0' [xX] HexDigits
HexDigits ::= HexDigit (HexDigitsAndUnderscores? HexDigit)?
HexDigit ::= [0-9a-fA-F]
HexDigitsAndUnderscores ::= HexDigitOrUnderscore+
HexDigitOrUnderscore ::= HexDigit | '_'
OctalNumeral ::= '0' Underscores? OctalDigits
OctalDigits ::= OctalDigit (OctalDigitsAndUnderscores? OctalDigit)?
OctalDigit ::= [0-7]
OctalDigitsAndUnderscores ::= OctalDigitOrUnderscore+
OctalDigitOrUnderscore ::= OctalDigit | '_'
BinaryNumeral ::= '0' [bB] BinaryDigits
BinaryDigits ::= BinaryDigit (BinaryDigitsAndUnderscores? BinaryDigit)?
BinaryDigit ::= [01]
BinaryDigitsAndUnderscores ::= BinaryDigitOrUnderscore+
BinaryDigitOrUnderscore ::= BinaryDigit | '_'
```

### 부동소수점 수

`0x1.fp3`처럼 16진수로 쓴 부동소수점 리터럴에는 이진 지수가 필요하다. `test_numbers`는 지수와 접미사, 소수점 앞뒤의 숫자 생략을 검사한다. 파서는 `f`, `F`, `d`, `D` 접미사를 제거하고 모두 단정밀도 `float`로 읽는다. 예를 들어 `16777217d`는 16777216으로 반올림되며 `1e39D`는 범위를 벗어나 거부된다.

```ebnf
FloatingPointLiteral ::= DecimalFloatingPointLiteral | HexadecimalFloatingPointLiteral
DecimalFloatingPointLiteral
    ::= Digits '.' Digits? ExponentPart? FloatTypeSuffix?
      | '.' Digits ExponentPart? FloatTypeSuffix?
      | Digits ExponentPart FloatTypeSuffix?
      | Digits FloatTypeSuffix
ExponentPart ::= ExponentIndicator SignedInteger
ExponentIndicator ::= [eE]
SignedInteger ::= Sign? Digits
Sign ::= [+\-]
FloatTypeSuffix ::= [fFdD]
HexadecimalFloatingPointLiteral ::= HexSignificand BinaryExponent FloatTypeSuffix?
HexSignificand ::= HexNumeral '.'? | '0' [xX] HexDigits? '.' HexDigits
BinaryExponent ::= BinaryExponentIndicator SignedInteger
BinaryExponentIndicator ::= [pP]
```

### string 값과 연산

`string`은 불변 UTF-8 값이다. 이스케이프를 해석한 결과에 잘못된 UTF-8이나 NUL이 있으면 컴파일 오류다. 빈 문자열은 `""`로 쓴다. `null` 대입과 비교, `delete`는 허용하지 않는다.

`+`는 한쪽이 문자열일 때 다른 쪽의 `string`, `int`, `float`, `bool` 값을 이어 붙인다. `+=`는 문자열 저장 위치를 한 번 평가하여 연결한 값으로 갱신한다. `==`와 `!=`는 UTF-8 내용으로 비교한다. `ToString(value)`는 명시적 변환이다. 숫자를 문자열에 직접 대입할 수 없다.

`s.Length`와 `s.ByteLength`는 각각 유니코드 스칼라 개수와 바이트 수다. 읽기 전용인 `s[i]`의 결과는 0부터 시작하는 해당 위치의 코드 포인트(`int`)다. `Substring`과 `IndexOf`도 문자 위치를 사용한다. 구문은 기존 멤버 접근, 호출, 첨자와 같다. [문자열 사용법](docs/stdlib/2026-12-16_문자열_사용법_completed.md)에서 연산 규칙과 표준 모듈을 확인할 수 있다.

### 논리값, 문자, 문자열과 null

문자 하나는 UTF-8 코드 포인트 하나 또는 이스케이프 하나다. 문자와 문자열에는 실제 줄바꿈도 들어갈 수 있다. `test_quotes_and_comments`와 `test_recovery`는 정상 입력과 잘못된 이스케이프, 닫히지 않은 인용부호를 검사한다.

문자 리터럴도 AST에서는 문자열 노드가 된다. 8진수 이스케이프 하나는 바이트 하나를 만든다. 예를 들어 `"\303\251"`은 UTF-8의 `é`다. `'\377'`이나 `"\0"`은 구문을 읽을 수 있지만 잘못된 UTF-8 또는 내부 NUL로 인해 DVM 코드 생성 과정에서 거부된다. `\a`, `\v`, `\x`, `\u`로 시작하는 이스케이프는 렉서에서 거부된다.

```ebnf
BooleanLiteral ::= 'true' | 'false'
CharacterLiteral ::= '\'' SingleCharacter '\'' | '\'' EscapeSequence '\''
SingleCharacter ::= ~['\\]
StringLiteral ::= '"' StringCharacters? '"'
StringCharacters ::= StringCharacter+
StringCharacter ::= ~["\\] | EscapeSequence
EscapeSequence ::= '\\' [btnfr"'\\] | OctalEscape
OctalEscape ::= '\\' OctalDigit | '\\' OctalDigit OctalDigit | '\\' ZeroToThree OctalDigit OctalDigit
ZeroToThree ::= [0-3]
NullLiteral ::= 'null'
```

### 구분 기호와 연산자

`test_longest_symbols`가 기호의 최장 일치를 검증한다. 예를 들어 `>>>=`는 한 토큰이지만 `assignmentOperator`에 속하지 않아 대입문에서 사용할 수 없다. `>>>`는 `>>`와 `>`로 나뉜다. `...`는 한 토큰이지만 가변 인자 선언 규칙은 없다.

```ebnf
LPAREN ::= '('
RPAREN ::= ')'
LBRACE ::= '{'
RBRACE ::= '}'
LBRACK ::= '['
RBRACK ::= ']'
SEMI ::= ';'
COMMA ::= ','
DOT ::= '.'
ASSIGN ::= '='
GT ::= '>'
LT ::= '<'
BANG ::= '!'
TILDE ::= '~'
QUESTION ::= '?'
COLON ::= ':'
EQUAL ::= '=='
LE ::= '<='
GE ::= '>='
NOTEQUAL ::= '!='
AND ::= '&&'
OR ::= '||'
INC ::= '++'
DEC ::= '--'
ADD ::= '+'
SUB ::= '-'
MUL ::= '*'
DIV ::= '/'
BITAND ::= '&'
BITOR ::= '|'
CARET ::= '^'
MOD ::= '%'
LSHIFT ::= '<<'
RSHIFT ::= '>>'
ADD_ASSIGN ::= '+='
SUB_ASSIGN ::= '-='
MUL_ASSIGN ::= '*='
DIV_ASSIGN ::= '/='
AND_ASSIGN ::= '&='
OR_ASSIGN ::= '|='
XOR_ASSIGN ::= '^='
MOD_ASSIGN ::= '%='
LSHIFT_ASSIGN ::= '<<='
RSHIFT_ASSIGN ::= '>>='
URSHIFT_ASSIGN ::= '>>>='
ARROW ::= '->'
```

### 식별자, 기타 기호와 공백

`JavaLetter`라는 규칙 이름은 이전 문법과의 호환을 위해 유지한다. 실제 식별자의 첫 글자는 영문자, `$`, `_` 중 하나이며 그 다음에는 숫자도 쓸 수 있다. 한글은 주석과 문자열·문자 리터럴에 쓸 수 있다. 식별자 전체가 `instanceof`이면 렉서가 `is`로 바꾸라는 오류를 낸다. `instanceof2`는 일반 식별자다.

`BOM`은 입력 시작에서 한 번만 건너뛴다. `WS`, `COMMENT`, `LINE_COMMENT`는 토큰 목록에서 생략한다. 블록 주석은 첫 `*/`에서 끝나며, 주석 안에서도 UTF-8 유효성을 검사한다. `EOF`는 입력을 모두 읽은 뒤 한 번 추가하는 길이 0의 `End` 토큰이다. `test_words`, `test_longest_symbols`, `test_quotes_and_comments`가 관련 규칙을 검사한다.

```ebnf
Identifier ::= JavaLetter JavaLetterOrDigit*
JavaLetter ::= [a-zA-Z$_]
JavaLetterOrDigit ::= [a-zA-Z0-9$_]
AT ::= '@'
ELLIPSIS ::= '...'
WS ::= [ \t\r\n\u000C]+
COMMENT ::= '/*' (! '*/' .)* '*/'
LINE_COMMENT ::= '//' ~[\r\n]*
BOM ::= '\uFEFF'
EOF ::= ! .
```
