# dumlet 문법

[프런트엔드](../dumlet/frontend/)가 읽는 소스의 문법이다. 시작 규칙은 `compilationUnit`이다. [전환 전 문법](../dumlet.g4)의 구문 규칙에서 `instanceOfExpression`을 `isExpression`으로 바꾸고 `typeOfExpression`을 추가했다. 아래 표는 규칙마다 담당 함수와 검증 사례를 연결한다. 같은 토큰을 소비하거나 같은 AST 노드를 만드는 규칙은 한 함수에서 함께 처리한다.

- 작은따옴표는 토큰의 실제 표기를 감싼다. 공백으로 나열하면 순서대로 읽고 `|`는 선택을 뜻한다. 묶음에는 괄호를 쓴다.
- `?`는 0회 또는 1회, `*`는 0회 이상, `+`는 1회 이상 반복이다. `EOF`는 입력 끝에 추가되는 `End` 토큰이다.
- 공식 소스 확장자는 `.dum`이다. `import hello;`는 검색 경로에서 `hello.dum`을 읽는다. [문법 검사](../test/grammar/README.md)는 이 문서의 EBNF에서 구문 규칙과 어휘 규칙을 추출해 각 규칙의 검사 누락을 보고한다.
- `.dum` 파일은 [기존 테스트](../test/)에서 찾을 수 있다. `test_`로 시작하는 이름은 [파서 테스트](../test/frontend/parser_test.py)와 [렉서 테스트](../test/frontend/lexer_test.py)의 메서드다.
- `--dump-tokens`는 토큰을 JSON으로 출력한다. `--parse-only`는 문법과 import를 검사한다. 확장 for문과 호출이 없는 명시적 타입 인수는 구문 분석을 통과해도 일반 컴파일에서 미지원 진단이 발생한다.

## 프로그램과 타입 선언

[Parser.cpp](../dumlet/frontend/Parser.cpp)가 파일을 읽고 [FrontendSession.cpp](../dumlet/frontend/FrontendSession.cpp)가 import를 처리한다. 모듈 이름은 식별자 하나다. 모든 import는 첫 전역 선언이나 빈 문장보다 앞에 온다. [ParseDecl.cpp](../dumlet/frontend/ParseDecl.cpp)에서 클래스와 인터페이스는 본문 파서를 공유한다. 열거형은 빈 본문을 허용하며 마지막 상수 뒤에 쉼표를 쓸 수 없다.

```ebnf
compilationUnit ::= importDeclaration* globalStatement* EOF
importDeclaration ::= 'import' qualifiedName ';'
globalStatement
    ::= globalVariableDeclaration
      | globalMethodDeclaration
      | globalGenericMethodOrConstructorDecl
      | typeDeclaration
      | ';'
globalVariableDeclaration ::= type variableDeclarators ';'
globalMethodDeclaration ::= ('@' ('compute' | 'computeFrames'))? 'async'? type methodDeclaration | type operatorMethodDeclaration
globalGenericMethodOrConstructorDecl ::= genericMethodOrConstructorDecl
typeDeclaration ::= classOrInterfaceDeclaration
classOrInterfaceDeclaration ::= classDeclaration | interfaceDeclaration
modifiers ::= modifier*
classDeclaration ::= normalClassDeclaration | enumDeclaration
normalClassDeclaration ::= 'class' Identifier typeParameters? ('extends' type)? ('implements' typeList)? classBody
typeParameters ::= '<' typeParameter (',' typeParameter)* '>'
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
| `globalVariableDeclaration` | `ParseMember`, `ParseVariables` | `global_var_01.dum` |
| `globalMethodDeclaration` | `ParseMember`, `ParseParameters` | `function_03.dum`, `test_operators` |
| `globalGenericMethodOrConstructorDecl` | `ParseMember`, `ParseTypeParameters` | `generics_04.dum` |
| `typeDeclaration`, `classOrInterfaceDeclaration`, `classDeclaration` | `ParseGlobal` | `class_03.dum`, `interface_03.dum`, `enum_04.dum` |
| `modifiers` | `ParseModifiers` | `test_declarations` |
| `normalClassDeclaration` | `ParseClass` | `interface_03.dum` |
| `typeParameters`, `typeParameter`, `typeBound` | `ParseTypeParameters` | `test_declarations`, `generics_07.dum` |
| `enumDeclaration`, `enumBody`, `enumConstants`, `enumConstant` | `ParseEnum` | `enum_04.dum`, `enum_05.dum`, `test_initializers` |
| `interfaceDeclaration`, `normalInterfaceDeclaration` | `ParseClass` | `interface_03.dum`, `generics_07.dum` |
| `typeList` | `ParseClass`, `ParseTypeValue` | `interface_03.dum`, `closure_05.dum` |
| `classBody`, `interfaceBody` | `ParseClass` | `class_03.dum`, `interface_03.dum` |

## 멤버와 변수

멤버를 읽을 때는 소유 타입, 제네릭 매개변수, 이름 뒤의 괄호를 확인해 생성자와 메서드, 필드를 구분한다. 인터페이스의 `interfaceMethodOrFieldRest`는 메서드 선언만 허용한다. 배열 초기화 목록에는 마지막 쉼표를 쓸 수 있다.

연산자 함수는 `int operator&(int mask) { return bits & mask; }`처럼 선언한다. 전역 함수와 클래스 메서드 모두 제네릭 선언을 지원한다. 클래스 메서드는 왼쪽 피연산자(단항은 유일한 피연산자)를 `this`로 받는다. 전역 함수는 피연산자를 모두 매개변수로 받고 하나 이상이 클래스 타입이어야 한다. `+`와 `-`는 단항과 이항, `~`는 단항이다. `[]`는 인덱스 하나를 받는 메서드로만 선언한다. 그 밖의 연산자는 이항이다. 연산자 함수에는 본문이 필요하다.

```ebnf
classBodyDeclaration ::= ';' | modifiers memberDecl
memberDecl
    ::= genericMethodOrConstructorDecl
      | memberDeclaration
      | 'void' Identifier voidMethodDeclaratorRest
      | Identifier constructorDeclaratorRest
      | '~' Identifier destructorDeclaratorRest
memberDeclaration ::= 'async'? type methodDeclaration | type (operatorMethodDeclaration | fieldDeclaration)
genericMethodOrConstructorDecl ::= 'async'? typeParameters genericMethodOrConstructorRest
genericMethodOrConstructorRest
    ::= (type | 'void') (methodDeclaration | operatorMethodDeclaration)
      | Identifier constructorDeclaratorRest
methodDeclaration ::= Identifier methodDeclaratorRest
operatorMethodDeclaration ::= 'operator' operatorOp methodDeclaratorRest
operatorOp ::= '+' | '-' | '*' | '/' | '&&' | '||' | '==' | '!=' | '+=' | '-=' | '*=' | '/=' | '[' ']'
             | '&' | '|' | '^' | '~' | '<<' | '>>' | '&=' | '|=' | '^=' | '<<=' | '>>='
closureDeclaration ::= 'async'? closureParameters methodBody
fieldDeclaration ::= variableDeclarators ';'
interfaceBodyDeclaration ::= modifiers interfaceMemberDecl | ';'
interfaceMemberDecl
    ::= interfaceMethodOrFieldDecl
      | interfaceGenericMethodDecl
      | 'void' Identifier voidInterfaceMethodDeclaratorRest
interfaceMethodOrFieldDecl ::= type Identifier interfaceMethodOrFieldRest
interfaceMethodOrFieldRest ::= interfaceMethodDeclaratorRest
methodDeclaratorRest ::= formalParameters (methodBody | ';')
voidMethodDeclaratorRest ::= formalParameters (methodBody | ';')
interfaceMethodDeclaratorRest ::= formalParameters ';'
interfaceGenericMethodDecl ::= typeParameters (type | 'void') Identifier interfaceMethodDeclaratorRest
voidInterfaceMethodDeclaratorRest ::= formalParameters ';'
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
| `closureDeclaration` | `ParseClosure` | `closure_05.dum` |
| `fieldDeclaration` | `ParseMember`, `ParseVariables` | `class_01.dum` |
| `interfaceBodyDeclaration` | `ParseClass`, `ParseMember` | `interface_03.dum`, `test_declarations` |
| `interfaceMemberDecl`, `interfaceMethodOrFieldDecl`, `interfaceMethodOrFieldRest` | `ParseMember` | `test_declarations` |
| `methodDeclaratorRest`, `voidMethodDeclaratorRest` | `ParseMember`, `ParseParameters`, `ParseBlock` | `class_03.dum`, `function_03.dum` |
| `interfaceMethodDeclaratorRest` | `ParseMember`, `ParseParameters` | `test_declarations` |
| `interfaceGenericMethodDecl` | `ParseMember`, `ParseTypeParameters` | `test_declarations` |
| `voidInterfaceMethodDeclaratorRest` | `ParseMember`, `ParseParameters` | `interface_03.dum` |
| `constructorDeclaratorRest` | `ParseMember`, `ParseParameters`, `ParseBlock` | `class_03.dum` |
| `destructorDeclaratorRest` | `ParseMember`, `ParseBlock` | `delete_01.dum` |
| `variableDeclarators`, `variableDeclarator`, `variableDeclaratorId` | `ParseVariables`, `ParseParameters` | `for_while_01.dum`, `function_03.dum` |
| `variableInitializer` | `ParseVariables`, `ParseExpression`, `ParseArrayInitializer` | `arr_06.dum`, `test_initializers` |
| `arrayInitializer` | `ParseArrayInitializer` | `arr_06.dum`, `test_initializers` |
| `modifier` | `ParseModifiers` | `test_declarations` |
| `enumConstantName` | `ParseSwitch`, `ParseExpression` | `test_control_flow` |

## 타입과 매개변수

[ParseType.cpp](../dumlet/frontend/ParseType.cpp)가 타입을 읽는다. 함수 타입의 괄호 안에는 타입만, 클로저의 괄호 안에는 이름까지 포함한 매개변수를 쓴다. 중첩 제네릭의 닫는 기호는 `Box<Box<int> >`처럼 띄어 쓴다. 붙여 쓴 `>>`는 오른쪽 시프트 토큰 하나다.

```ebnf
type ::= classOrInterfaceType ('[' ']')* | functionType ('[' ']')* | primitiveType ('[' ']')*
classOrInterfaceType ::= Identifier typeArguments?
functionType ::= '(' typeList? ')' '->' type
primitiveType ::= 'bool' | 'int' | 'float' | 'void' | 'string' | 'object' | 'type'
variableModifier ::= 'const' | 'local'
typeArguments ::= '<' typeArgument (',' typeArgument)* '>'
typeArgument ::= type
formalParameters ::= '(' formalParameterDecls? ')'
closureParameters ::= '(' formalParameterDecls? ')' '->' type
formalParameterDecls ::= variableModifiers type formalParameterDeclsRest
formalParameterDeclsRest ::= variableDeclaratorId (',' formalParameterDecls)?
methodBody ::= block
constructorBody ::= block
destructorBody ::= block
qualifiedName ::= Identifier
literal ::= IntegerLiteral | FloatingPointLiteral | CharacterLiteral | StringLiteral | BooleanLiteral | 'null'
```

| 구문 규칙 | 담당 함수 | 검증 사례 |
| --- | --- | --- |
| `type` | `ParseType`, `ParseTypeValue` | `arr_06.dum`, `closure_05.dum` |
| `classOrInterfaceType` | `ParseNamedType` | `generics_12.dum` |
| `functionType` | `ParseTypeValue`, `ClosureBase` | `closure_05.dum` |
| `primitiveType` | `ParseNamedType` | `object_01.dum`, `casting_01.dum`, `test_reflection` |
| `variableModifier` | `ParseModifiers` | `local_01.dum`, `test_declarations` |
| `typeArguments`, `typeArgument` | `ParseTypeArguments` | `generics_12.dum`, `test_rejections` |
| `formalParameters` | `ParseParameters` | `function_03.dum` |
| `closureParameters` | `ParseClosure`, `ParseParameters` | `closure_05.dum` |
| `formalParameterDecls`, `formalParameterDeclsRest` | `ParseParameters` | `function_03.dum`, `test_declarations` |
| `methodBody` | `ParseBlock` | `class_03.dum` |
| `constructorBody` | `ParseBlock` | `class_03.dum` |
| `destructorBody` | `ParseBlock` | `delete_01.dum` |
| `qualifiedName` | `ParseCompilationUnit` | `import_04.dum`, `test_imports` |
| `literal` | `ParseLiteral` | `test_literals` |

## 블록과 문장

[ParseStmt.cpp](../dumlet/frontend/ParseStmt.cpp)에서는 타입과 식별자가 연속으로 나오는지 미리 살펴 지역 선언을 판별한다. `else`는 아직 `else`가 없는 가장 가까운 `if`와 결합한다. 대입은 문장에만 허용된다. 일반 for문의 초기화에는 선언이나 식 목록이 오고, 갱신에는 식 목록이 온다.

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
switchBlockStatementGroups ::= (switchBlockStatementGroup)*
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
| `constantExpression` | `ParseSwitch`, `ParseExpression` | `switch_02.dum` |

## 식과 우선순위

[ParseExpr.cpp](../dumlet/frontend/ParseExpr.cpp)에서 `conditionalOrExpression`부터 `multiplicativeExpression`까지 아래로 갈수록 결합이 강해진다. `ParseBinary`는 같은 우선순위의 이항 연산을 왼쪽부터 결합한다. `is`는 한 번만 허용하며 조건 연산자의 거짓 분기는 오른쪽으로 결합한다.

`(flags & mask) != 0`과 `(a + b) * c`처럼 괄호로 계산 순서를 지정할 수 있다. `(int)x`, `(int)(a + b)`, `(T)(U)x`는 단항 캐스트다. 괄호 안에 식별자 하나가 있고 바로 뒤에 `+` 또는 `-`가 오면 `(x) - y`처럼 이항 연산으로 읽는다. 음수를 사용자 타입으로 캐스트할 때는 `(T)(-y)`로 쓴다. `(int)-y`는 기본 타입이므로 캐스트다. `++`와 `--`는 후위에서 한 번만 쓸 수 있다.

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
unaryExpression ::= 'await' unaryExpression | '+' unaryExpression | '-' unaryExpression | unaryExpressionNotPlusMinus
unaryExpressionNotPlusMinus ::= '~' unaryExpression | '!' unaryExpression | castExpression | primary selector* ('++' | '--')?
castExpression ::= '(' Identifier ')' unaryExpressionNotPlusMinus
                 | '(' (primitiveType | functionType | Identifier typeArguments) ('[' ']')* ')' unaryExpression
                 | '(' Identifier ('[' ']')+ ')' unaryExpression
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
| `unaryExpressionNotPlusMinus` | `ParseUnary`, `ParsePostfix` | `test_expressions`, `for_while_02.dum` |
| `castExpression` | `ParseCast`, `IsCast` | `casting_01.dum`, `test_expressions` |

### 실행 중 타입 확인

`x is T`는 참조를 한 번 평가하고 실제 타입, 조상 클래스와 구현한 인터페이스를 확인한다. `null`이면 거짓이다. 기본 타입은 이 검사의 피연산자로 쓸 수 없다. 이전 표기 `instanceof`는 `is`로 바꾼다. `is`, `type`, `typeof`는 예약어다. `isReady`, `typeName`, `typeofValue`와 대문자 `Type`은 식별자다.

`typeof(T)`는 타입 이름을 받아 객체 생성 없이 `type` 값을 돌려준다. `x.GetType()`은 실제 객체의 타입을 돌려주고, 빈 참조이면 실행 오류다. `type actual = x.GetType();`처럼 선언하고 `actual.Name`으로 이름을 읽는다. `type` 값은 `==`와 `!=`로 비교한다. `Name`에 대입하거나 인자 없는 인스턴스 메서드 `GetType()`을 정의할 수 없다. [사용 예제](../test/reflection/ok/player.dum)에서 두 검사 결과를 비교할 수 있다.

## 기본식, 호출, 생성과 해제

식별자 뒤의 첫 인덱스와 연속된 인덱스는 같은 선택자 처리 코드를 사용한다. 호출 결과에 멤버 접근이나 인덱스를 이어 붙일 수 있다. `f()()`처럼 함수 호출 자체를 연달아 쓸 수는 없다. 배열을 만들 때는 모든 차원의 길이를 명시하거나, 길이를 모두 비우고 초기화 목록을 제공한다.

선언한 연산자 함수는 `a.operator&(mask)`, `operator&(a, mask)`, `a.operator[](i)`처럼 이름으로도 호출할 수 있다. 명시적 호출은 일반 함수와 같은 인수 목록을 사용한다.

`A.f(args)`에서 `A`가 보이는 변수나 필드이면 기존 객체 호출 규칙을 따른다. 값이 없고 `A`가 현재 인스턴스 메서드의 조상 클래스라면 [조상 메서드 명시 호출](2026-12-13_Dumlet_조상_클래스_메서드_명시_호출_개발계획_completed.md)로 해석한다. 지정한 클래스부터 부모 방향으로 재정의와 오버로드를 확인하고, 선택한 구현을 현재 객체에 직접 호출한다. 클로저에서는 바깥 메서드의 객체를 캡처한다. `A.f().g()`의 `g()`는 반환 객체의 일반 메서드 호출이다. `super`는 일반 식별자로 읽는다.

```ebnf
typeOfExpression ::= 'typeof' '(' type ')'
primary ::= typeOfExpression | parExpression | 'this' | literal | 'new' creator | 'operator' operatorOp arguments
          | Identifier ('.' Identifier)* typeArguments? identifierSuffix?
identifierSuffix ::= '[' expression ']' | arguments
creator ::= createdName (arrayCreatorRest | classCreatorRest)
createdName ::= Identifier typeArguments? | primitiveType
arrayCreatorRest ::= '[' (']' ('[' ']')* arrayInitializer | expression ']' ('[' expression ']')*)
classCreatorRest ::= arguments
destroyer ::= Identifier selector*
selector ::= '.' Identifier typeArguments? arguments? | '.' 'operator' operatorOp arguments | '[' expression ']'
arguments ::= '(' expressionList? ')'
```

| 구문 규칙 | 담당 함수 | 검증 사례 |
| --- | --- | --- |
| `typeOfExpression` | `ParsePrimary` | `test_reflection` |
| `primary` | `ParsePrimary`, `ParseExplicitTypeArgs`, `ParseOperatorName` | `function_03.dum`, `test_expressions`, `test_operators` |
| `identifierSuffix` | `ParsePrimary`, `ParseInvocation`, `ParseSelectors` | `function_03.dum`, `arr_10.dum` |
| `creator` | `ParseCreator` | `arr_10.dum` |
| `createdName` | `ParseCreatedName` | `generics_12.dum` |
| `arrayCreatorRest` | `ParseCreator`, `ParseArrayInitializer` | `arr_06.dum`, `arr_10.dum` |
| `classCreatorRest` | `ParseCreator`, `ParseArguments` | `function_03.dum` |
| `destroyer` | `ParseDelete`, `ParseDestroyer` | `delete_01.dum`, `arr_10.dum` |
| `selector` | `ParseSelectors`, `ParseOperatorName` | `arr_10.dum`, `function_03.dum`, `test_operators` |
| `arguments` | `ParseArguments`, `ParseExpressionList` | `function_03.dum` |

## 어휘 규칙

[Lexer.cpp](../dumlet/frontend/Lexer.cpp)는 현재 위치에서 가장 긴 토큰을 읽는다. [Token.h](../dumlet/frontend/Token.h)에 정의된 종류가 토큰으로 출력되고, 숫자의 자릿수처럼 토큰 내부를 정의하는 보조 규칙은 따로 출력되지 않는다. 구문에 직접 쓰인 `delete`와 `->`에는 각각 `DELETE_KW`와 `ARROW`라는 이름을 붙였다.

- `[...]`는 문자 집합, `~[...]`는 그 집합에 없는 문자 하나, `.`은 임의의 문자 하나다. `!`는 뒤의 패턴이 없는지 입력을 소비하지 않고 확인한다.
- 입력은 UTF-8이며 파일 맨 앞의 BOM은 건너뛴다. [SourceManager.cpp](../dumlet/frontend/SourceManager.cpp)는 원본 바이트 구간을 시작 포함, 끝 제외로 저장한다. 줄 번호는 1부터, 열 번호는 0부터 시작한다. LF에서 줄을 바꾸고 열은 탭을 포함해 코드 포인트 단위로 센다.
- `test_source_positions`와 `test_recovery`가 빈 파일, BOM, 여러 바이트로 인코딩되는 문자, 줄바꿈, 잘못된 UTF-8 및 오류 위치를 검사한다.

### 문맥 키워드

`async`는 반환 타입과 함수 이름, 여는 괄호가 이어지는 선언이나 클로저를 수식한다. 제네릭 함수에서는 `async <T> Task<T> f(T x)`처럼 타입 매개변수 앞에 쓴다. `await`는 해당 비동기 본문에서 호출·멤버·인덱스 다음으로 강하게 결합한다. 동기 함수의 기존 식별자와 `obj.await()`는 유지된다. 중첩 클로저의 문맥은 새로 시작한다.

비동기 진입점은 `async Task main()`이다. `Task` 본문은 값을 반환하지 않고 `Task<T>` 본문은 T를 반환한다. `await delay(0)`과 `await nextFrame()`은 다음 프레임까지 기다린다. 생성·취소·결과 수명과 컴퓨트 진입점의 제약은 [비동기 구현 문서](2026-12-24_Dumlet_async_await_개발계획_completed.md)에 정리한다.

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

`0x1.fp3`처럼 16진수로 쓴 부동소수점 리터럴에는 이진 지수가 필요하다. `test_numbers`는 지수와 접미사, 소수점 앞뒤의 숫자 생략을 검사한다.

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

`s.Length`와 `s.ByteLength`는 각각 유니코드 스칼라 개수와 바이트 수다. 읽기 전용인 `s[i]`의 결과는 0부터 시작하는 해당 위치의 코드 포인트(`int`)다. `Substring`과 `IndexOf`도 문자 위치를 사용한다. 구문은 기존 멤버 접근, 호출, 첨자와 같다. [문자열 사용법](stdlib/2026-12-16_문자열_사용법_completed.md)에서 연산 규칙과 표준 모듈을 확인할 수 있다.

### 논리값, 문자, 문자열과 null

문자 하나는 UTF-8 코드 포인트 하나 또는 이스케이프 하나다. 문자와 문자열에는 실제 줄바꿈도 들어갈 수 있다. `test_quotes_and_comments`와 `test_recovery`는 정상 입력과 잘못된 이스케이프, 닫히지 않은 인용부호를 검사한다.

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

`test_longest_symbols`가 기호의 최장 일치를 검증한다. 예를 들어 `>>>=`는 한 토큰이지만 `assignmentOperator`에 속하지 않아 대입문에서 사용할 수 없다.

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

`WS`, `COMMENT`, `LINE_COMMENT`는 토큰 목록에서 생략한다. 블록 주석은 첫 `*/`에서 끝난다. `test_words`, `test_longest_symbols`, `test_quotes_and_comments`가 관련 규칙을 검사한다.

```ebnf
Identifier ::= JavaLetter JavaLetterOrDigit*
JavaLetter ::= [a-zA-Z$_]
JavaLetterOrDigit ::= [a-zA-Z0-9$_]
AT ::= '@'
ELLIPSIS ::= '...'
WS ::= [ \t\r\n\u000C]+
COMMENT ::= '/*' (! '*/' .)* '*/'
LINE_COMMENT ::= '//' ~[\r\n]*
```
