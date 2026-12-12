# dumlet 문법

[프런트엔드](../dumlet/frontend/)가 읽는 소스의 문법이다. 시작 규칙은 `compilationUnit`이다. [전환 전 문법](../dumlet.g4)의 활성 구문 규칙 121개를 같은 이름으로 유지했다. 아래 표는 규칙마다 담당 함수와 검증 사례를 연결한다. 같은 토큰을 소비하거나 같은 AST 노드를 만드는 규칙은 한 함수에서 함께 처리한다.

- 작은따옴표는 토큰의 실제 표기를 감싼다. 공백으로 나열하면 순서대로 읽고 `|`는 선택을 뜻한다. 묶음에는 괄호를 쓴다.
- `?`는 0회 또는 1회, `*`는 0회 이상, `+`는 1회 이상 반복이다. `EOF`는 입력 끝에 추가되는 `End` 토큰이다.
- `.cs` 파일은 [기존 테스트](../test/)에서 찾을 수 있다. `test_`로 시작하는 이름은 [파서 테스트](../test/frontend/parser_test.py)와 [렉서 테스트](../test/frontend/lexer_test.py)의 메서드다.
- `--dump-tokens`는 토큰을 JSON으로 출력한다. `--parse-only`는 문법과 import를 검사한다. 연산자 선언, 확장 for문, `instanceof`, 식에서의 명시적 타입 인수는 구문 분석을 통과해도 일반 컴파일에서 미지원 진단이 발생한다.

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
globalMethodDeclaration ::= type (methodDeclaration | operatorMethodDeclaration)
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
| `importDeclaration` | `ParseCompilationUnit`, `FrontendSession::Import` | `import_04.cs`, `test_imports` |
| `globalStatement` | `ParseGlobal`, `ParseCompilationUnit` | `class_03.cs`, `global_var_01.cs` |
| `globalVariableDeclaration` | `ParseMember`, `ParseVariables` | `global_var_01.cs` |
| `globalMethodDeclaration` | `ParseMember`, `ParseParameters` | `function_03.cs`, `test_operators` |
| `globalGenericMethodOrConstructorDecl` | `ParseMember`, `ParseTypeParameters` | `generics_04.cs` |
| `typeDeclaration`, `classOrInterfaceDeclaration`, `classDeclaration` | `ParseGlobal` | `class_03.cs`, `interface_03.cs`, `enum_04.cs` |
| `modifiers` | `ParseModifiers` | `test_declarations` |
| `normalClassDeclaration` | `ParseClass` | `interface_03.cs` |
| `typeParameters`, `typeParameter`, `typeBound` | `ParseTypeParameters` | `test_declarations`, `generics_07.cs` |
| `enumDeclaration`, `enumBody`, `enumConstants`, `enumConstant` | `ParseEnum` | `enum_04.cs`, `enum_05.cs`, `test_initializers` |
| `interfaceDeclaration`, `normalInterfaceDeclaration` | `ParseClass` | `interface_03.cs`, `generics_07.cs` |
| `typeList` | `ParseClass`, `ParseTypeValue` | `interface_03.cs`, `closure_05.cs` |
| `classBody`, `interfaceBody` | `ParseClass` | `class_03.cs`, `interface_03.cs` |

## 멤버와 변수

멤버를 읽을 때는 소유 타입, 제네릭 매개변수, 이름 뒤의 괄호를 확인해 생성자와 메서드, 필드를 구분한다. 인터페이스의 `interfaceMethodOrFieldRest`는 메서드 선언만 허용한다. 배열 초기화 목록에는 마지막 쉼표를 쓸 수 있다.

```ebnf
classBodyDeclaration ::= ';' | modifiers memberDecl
memberDecl
    ::= genericMethodOrConstructorDecl
      | memberDeclaration
      | 'void' Identifier voidMethodDeclaratorRest
      | Identifier constructorDeclaratorRest
      | '~' Identifier destructorDeclaratorRest
memberDeclaration ::= type (methodDeclaration | operatorMethodDeclaration | fieldDeclaration)
genericMethodOrConstructorDecl ::= typeParameters genericMethodOrConstructorRest
genericMethodOrConstructorRest
    ::= (type | 'void') (methodDeclaration | operatorMethodDeclaration)
      | Identifier constructorDeclaratorRest
methodDeclaration ::= Identifier methodDeclaratorRest
operatorMethodDeclaration ::= 'operator' operatorOp methodDeclaratorRest
operatorOp ::= '+' | '-' | '*' | '/' | '&&' | '||' | '==' | '!=' | '+=' | '-=' | '*=' | '/=' | '[' ']'
closureDeclaration ::= closureParameters methodBody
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
| `classBodyDeclaration` | `ParseClass`, `ParseMember` | `class_03.cs`, `test_declarations` |
| `memberDecl`, `memberDeclaration` | `ParseMember` | `class_01.cs`, `delete_01.cs` |
| `genericMethodOrConstructorDecl`, `genericMethodOrConstructorRest` | `ParseMember`, `ParseTypeParameters` | `generics_04.cs`, `generics_05.cs` |
| `methodDeclaration` | `ParseMember`, `ParseParameters` | `function_03.cs` |
| `operatorMethodDeclaration`, `operatorOp` | `ParseMember`, `ParseOperatorName` | `test_operators`, `test_unsupported` |
| `closureDeclaration` | `ParseClosure` | `closure_05.cs` |
| `fieldDeclaration` | `ParseMember`, `ParseVariables` | `class_01.cs` |
| `interfaceBodyDeclaration` | `ParseClass`, `ParseMember` | `interface_03.cs`, `test_declarations` |
| `interfaceMemberDecl`, `interfaceMethodOrFieldDecl`, `interfaceMethodOrFieldRest` | `ParseMember` | `test_declarations` |
| `methodDeclaratorRest`, `voidMethodDeclaratorRest` | `ParseMember`, `ParseParameters`, `ParseBlock` | `class_03.cs`, `function_03.cs` |
| `interfaceMethodDeclaratorRest` | `ParseMember`, `ParseParameters` | `test_declarations` |
| `interfaceGenericMethodDecl` | `ParseMember`, `ParseTypeParameters` | `test_declarations` |
| `voidInterfaceMethodDeclaratorRest` | `ParseMember`, `ParseParameters` | `interface_03.cs` |
| `constructorDeclaratorRest` | `ParseMember`, `ParseParameters`, `ParseBlock` | `class_03.cs` |
| `destructorDeclaratorRest` | `ParseMember`, `ParseBlock` | `delete_01.cs` |
| `variableDeclarators`, `variableDeclarator`, `variableDeclaratorId` | `ParseVariables`, `ParseParameters` | `for_while_01.cs`, `function_03.cs` |
| `variableInitializer` | `ParseVariables`, `ParseExpression`, `ParseArrayInitializer` | `arr_06.cs`, `test_initializers` |
| `arrayInitializer` | `ParseArrayInitializer` | `arr_06.cs`, `test_initializers` |
| `modifier` | `ParseModifiers` | `test_declarations` |
| `enumConstantName` | `ParseSwitch`, `ParseExpression` | `test_control_flow` |

## 타입과 매개변수

[ParseType.cpp](../dumlet/frontend/ParseType.cpp)가 타입을 읽는다. 함수 타입의 괄호 안에는 타입만, 클로저의 괄호 안에는 이름까지 포함한 매개변수를 쓴다. 중첩 제네릭의 닫는 기호는 `Box<Box<int> >`처럼 띄어 쓴다. 붙여 쓴 `>>`는 오른쪽 시프트 토큰 하나다.

```ebnf
type ::= classOrInterfaceType ('[' ']')* | functionType ('[' ']')* | primitiveType ('[' ']')*
classOrInterfaceType ::= Identifier typeArguments?
functionType ::= '(' typeList? ')' '->' type
primitiveType ::= 'bool' | 'int' | 'float' | 'void' | 'string' | 'object'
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
| `type` | `ParseType`, `ParseTypeValue` | `arr_06.cs`, `closure_05.cs` |
| `classOrInterfaceType` | `ParseNamedType` | `generics_12.cs` |
| `functionType` | `ParseTypeValue`, `ClosureBase` | `closure_05.cs` |
| `primitiveType` | `ParseNamedType` | `object_01.cs`, `casting_01.cs` |
| `variableModifier` | `ParseModifiers` | `local_01.cs`, `test_declarations` |
| `typeArguments`, `typeArgument` | `ParseTypeArguments` | `generics_12.cs`, `test_rejections` |
| `formalParameters` | `ParseParameters` | `function_03.cs` |
| `closureParameters` | `ParseClosure`, `ParseParameters` | `closure_05.cs` |
| `formalParameterDecls`, `formalParameterDeclsRest` | `ParseParameters` | `function_03.cs`, `test_declarations` |
| `methodBody` | `ParseBlock` | `class_03.cs` |
| `constructorBody` | `ParseBlock` | `class_03.cs` |
| `destructorBody` | `ParseBlock` | `delete_01.cs` |
| `qualifiedName` | `ParseCompilationUnit` | `import_04.cs`, `test_imports` |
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
| `block` | `ParseBlock` | `class_03.cs` |
| `blockStatement` | `ParseBlockItem`, `IsLocalDeclaration` | `local_01.cs` |
| `localVariableDeclarationStatement`, `localVariableDeclaration` | `ParseLocalVariables`, `ParseVariables` | `for_while_01.cs` |
| `variableModifiers` | `ParseModifiers` | `local_01.cs`, `test_declarations` |
| `statement` | `ParseStatement`, `ParseBody`, `ParseDelete` | `test_control_flow`, `dowhile_01.cs`, `delete_01.cs` |
| `switchBlockStatementGroups`, `switchBlockStatementGroup`, `switchLabel` | `ParseSwitch` | `switch_02.cs`, `test_control_flow` |
| `forControl`, `forInit` | `ParseFor` | `for_while_02.cs`, `test_control_flow` |
| `enhancedForControl` | `ParseFor` | `test_control_flow`, `test_unsupported` |
| `forUpdate` | `ParseFor`, `ParseExpressionList` | `for_while_02.cs` |
| `assignmentStatement` | `ParseExpressionOrAssignment`, `ParseExpressionImpl` | `test_compound_assignment`, `test_rejections` |
| `parExpression` | `ParseParenthesized` | `if_01.cs`, `for_while_04.cs` |
| `expressionList` | `ParseExpressionList` | `function_03.cs`, `test_control_flow` |
| `statementExpression` | `ParseExpressionOrAssignment` | `function_03.cs` |
| `constantExpression` | `ParseSwitch`, `ParseExpression` | `switch_02.cs` |

## 식과 우선순위

[ParseExpr.cpp](../dumlet/frontend/ParseExpr.cpp)에서 `conditionalOrExpression`부터 `multiplicativeExpression`까지 아래로 갈수록 결합이 강해진다. `ParseBinary`는 같은 우선순위의 이항 연산을 왼쪽부터 결합한다. `instanceof`는 한 번만 허용하며 조건 연산자의 거짓 분기는 오른쪽으로 결합한다.

`(int)x`는 단항 캐스트다. `(int)(a + b)`는 `expression`에 직접 정의된 캐스트다. 괄호만으로 식을 묶는 `(a + b)`는 허용되지 않는다. `++`와 `--`는 후위에서 한 번만 쓸 수 있다.

```ebnf
expression ::= closureDeclaration | conditionalExpression | '(' type ')' parExpression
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
equalityExpression ::= instanceOfExpression (equalityOp instanceOfExpression)*
equalityOp ::= '==' | '!='
instanceOfExpression ::= relationalExpression ('instanceof' type)?
relationalExpression ::= shiftExpression (relationalOp shiftExpression)*
relationalOp ::= '<=' | '>=' | '<' | '>'
shiftExpression ::= additiveExpression (shiftOp additiveExpression)*
shiftOp ::= '<<' | '>>'
additiveExpression ::= multiplicativeExpression (additiveOp multiplicativeExpression)*
additiveOp ::= '+' | '-'
multiplicativeExpression ::= unaryExpression (multiplicativeOp unaryExpression)*
multiplicativeOp ::= '*' | '/' | '%'
unaryExpression ::= '+' unaryExpression | '-' unaryExpression | unaryExpressionNotPlusMinus
unaryExpressionNotPlusMinus ::= '~' unaryExpression | '!' unaryExpression | castExpression | primary selector* ('++' | '--')?
castExpression ::= '(' type ')' unaryExpression
```

| 구문 규칙 | 담당 함수 | 검증 사례 |
| --- | --- | --- |
| `expression` | `ParseExpression`, `ParseExpressionImpl`, `IsClosure`, `ParseCast` | `closure_05.cs`, `test_expressions` |
| `assignmentOperator` | `ParseExpressionImpl`, `AssignmentOp` | `test_compound_assignment` |
| `conditionalExpression` | `ParseConditional` | `test_expressions` |
| `conditionalOrExpression`, `logicOrOp` | `ParseLogicalOr` | `binop_01.cs`, `test_expressions` |
| `conditionalAndExpression`, `logicAndOp` | `ParseLogicalAnd` | `binop_01.cs`, `test_expressions` |
| `inclusiveOrExpression`, `bitOrOp` | `ParseBitOr` | `test_expressions` |
| `exclusiveOrExpression`, `bitXorOp` | `ParseBitXor` | `test_expressions` |
| `andExpression`, `bitAndOp` | `ParseBitAnd` | `test_expressions` |
| `equalityExpression`, `equalityOp` | `ParseEquality` | `test_expressions` |
| `instanceOfExpression` | `ParseInstanceOf` | `test_expressions`, `test_unsupported` |
| `relationalExpression`, `relationalOp` | `ParseRelational` | `if_01.cs`, `test_expressions` |
| `shiftExpression`, `shiftOp` | `ParseShift` | `test_expressions` |
| `additiveExpression`, `additiveOp` | `ParseAdditive` | `test_expressions` |
| `multiplicativeExpression`, `multiplicativeOp` | `ParseMultiplicative` | `test_expressions` |
| `unaryExpression` | `ParseUnary` | `test_expressions` |
| `unaryExpressionNotPlusMinus` | `ParseUnary`, `ParsePostfix` | `test_expressions`, `for_while_02.cs` |
| `castExpression` | `ParseCast`, `IsParenthesizedCast` | `casting_01.cs`, `test_expressions` |

## 기본식, 호출, 생성과 해제

식별자 뒤의 첫 인덱스와 연속된 인덱스는 같은 선택자 처리 코드를 사용한다. 호출 결과에 멤버 접근이나 인덱스를 이어 붙일 수 있다. `f()()`처럼 함수 호출 자체를 연달아 쓸 수는 없다. 배열을 만들 때는 모든 차원의 길이를 명시하거나, 길이를 모두 비우고 초기화 목록을 제공한다.

```ebnf
primary ::= 'this' | literal | 'new' creator | Identifier ('.' Identifier)* typeArguments? identifierSuffix?
identifierSuffix ::= '[' expression ']' | arguments
creator ::= createdName (arrayCreatorRest | classCreatorRest)
createdName ::= Identifier typeArguments? | primitiveType
arrayCreatorRest ::= '[' (']' ('[' ']')* arrayInitializer | expression ']' ('[' expression ']')*)
classCreatorRest ::= arguments
destroyer ::= Identifier selector*
selector ::= '.' Identifier typeArguments? arguments? | '[' expression ']'
arguments ::= '(' expressionList? ')'
```

| 구문 규칙 | 담당 함수 | 검증 사례 |
| --- | --- | --- |
| `primary` | `ParsePrimary`, `ParseExplicitTypeArgs`, `ParseSelectors` | `function_03.cs`, `test_expressions` |
| `identifierSuffix` | `ParsePrimary`, `ParseInvocation`, `ParseSelectors` | `function_03.cs`, `arr_10.cs` |
| `creator` | `ParseCreator` | `arr_10.cs` |
| `createdName` | `ParseCreatedName` | `generics_12.cs` |
| `arrayCreatorRest` | `ParseCreator`, `ParseArrayInitializer` | `arr_06.cs`, `arr_10.cs` |
| `classCreatorRest` | `ParseCreator`, `ParseArguments` | `function_03.cs` |
| `destroyer` | `ParseDelete`, `ParseDestroyer` | `delete_01.cs`, `arr_10.cs` |
| `selector` | `ParseSelectors` | `arr_10.cs`, `function_03.cs` |
| `arguments` | `ParseArguments`, `ParseExpressionList` | `function_03.cs` |

## 어휘 규칙

[Lexer.cpp](../dumlet/frontend/Lexer.cpp)는 현재 위치에서 가장 긴 토큰을 읽는다. [Token.h](../dumlet/frontend/Token.h)에 정의된 종류가 토큰으로 출력되고, 숫자의 자릿수처럼 토큰 내부를 정의하는 보조 규칙은 따로 출력되지 않는다. 구문에 직접 쓰인 `delete`와 `->`에는 각각 `DELETE_KW`와 `ARROW`라는 이름을 붙였다.

- `[...]`는 문자 집합, `~[...]`는 그 집합에 없는 문자 하나, `.`은 임의의 문자 하나다. `!`는 뒤의 패턴이 없는지 입력을 소비하지 않고 확인한다.
- 입력은 UTF-8이며 파일 맨 앞의 BOM은 건너뛴다. [SourceManager.cpp](../dumlet/frontend/SourceManager.cpp)는 원본 바이트 구간을 시작 포함, 끝 제외로 저장한다. 줄 번호는 1부터, 열 번호는 0부터 시작한다. LF에서 줄을 바꾸고 열은 탭을 포함해 코드 포인트 단위로 센다.
- `test_source_positions`와 `test_recovery`가 빈 파일, BOM, 여러 바이트로 인코딩되는 문자, 줄바꿈, 잘못된 UTF-8 및 오류 위치를 검사한다.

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
INSTANCEOF ::= 'instanceof'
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
SUPER ::= 'super'
SWITCH ::= 'switch'
THIS ::= 'this'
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
