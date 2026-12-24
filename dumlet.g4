grammar dumlet;

// GRAMMAR.md의 EBNF에서 생성한 ANTLR 4 문법이다.
// 갱신 명령은 python3 test/grammar/sync_antlr.py --write
// 시작 규칙은 compilationUnit이다. 실제 컴파일러는 dumlet/frontend/를 사용한다.
// await 판별, 숫자 범위, 중복 default, GetType 재선언과 import 해석은 C++에서 검사한다.
// 각 규칙의 문맥 조건과 대상별 제약은 GRAMMAR.md를 참고한다.

// 파일과 전역 선언

// C++ 렉서는 파일 첫 글자의 BOM만 제거한다. EOF는 ANTLR 내장 토큰이다.
compilationUnit : BOM? importDeclaration* globalStatement* EOF;
importDeclaration : 'import' qualifiedName ';';

globalStatement
    : computeAttribute? (globalVariableDeclaration | globalMethodDeclaration | globalGenericMethodOrConstructorDecl)
    | typeDeclaration
    | ';'
    ;

computeAttribute : '@' ('compute' | 'computeFrames');
globalVariableDeclaration : type variableDeclarators ';';
globalMethodDeclaration : 'async'? type methodDeclaration | type operatorMethodDeclaration;
globalGenericMethodOrConstructorDecl : genericMethodOrConstructorDecl;
typeDeclaration : classOrInterfaceDeclaration;
classOrInterfaceDeclaration : classDeclaration | interfaceDeclaration;
modifiers : modifier*;

// 클래스, 인터페이스, 열거형

classDeclaration : normalClassDeclaration | enumDeclaration;

normalClassDeclaration
    : 'class' identifier typeParameters? ('extends' type)? ('implements' typeList)? classBody
    ;

typeParameters : '<' typeParameter (',' typeParameter)* '>';
// async 함수의 타입 매개변수에는 extends를 쓸 수 없다.
asyncTypeParameters : '<' identifier (',' identifier)* '>';
typeParameter : identifier ('extends' typeBound)?;
typeBound : type;
enumDeclaration : ENUM identifier enumBody;
enumBody : '{' enumConstants? '}';
enumConstants : enumConstant (',' enumConstant)*;
enumConstant : identifier ('=' expression)?;
interfaceDeclaration : normalInterfaceDeclaration;

normalInterfaceDeclaration
    : 'interface' identifier typeParameters? ('extends' typeList)? interfaceBody
    ;

typeList : type (',' type)*;
classBody : '{' classBodyDeclaration* '}';
interfaceBody : '{' interfaceBodyDeclaration* '}';

// 멤버, 생성자, 연산자와 클로저

classBodyDeclaration : ';' | modifiers memberDecl;

memberDecl
    : genericMethodOrConstructorDecl
    | memberDeclaration
    | 'void' identifier voidMethodDeclaratorRest
    | identifier constructorDeclaratorRest
    | '~' identifier destructorDeclaratorRest
    ;

memberDeclaration
    : 'async'? type methodDeclaration
    | type (operatorMethodDeclaration | fieldDeclaration)
    ;

genericMethodOrConstructorDecl
    : typeParameters genericMethodOrConstructorRest
    | 'async' asyncTypeParameters type methodDeclaration
    ;

genericMethodOrConstructorRest
    : type (methodDeclaration | operatorMethodDeclaration)
    | identifier constructorDeclaratorRest
    ;

methodDeclaration : identifier methodDeclaratorRest;
operatorMethodDeclaration : 'operator' operatorOp methodDeclaratorRest;

operatorOp
    : '+' | '-' | '*' | '/' | '&&' | '||' | '==' | '!=' | '+=' | '-=' | '*=' | '/='
    | '[' ']' | '&' | '|' | '^' | '~' | '<<' | '>>' | '&=' | '|=' | '^=' | '<<=' | '>>='
    ;

closureDeclaration
    : closureParameters methodBody
    | 'async' formalParameters '->' 'Task' typeArguments? methodBody
    ;

fieldDeclaration : variableDeclarators ';';
interfaceBodyDeclaration : modifiers interfaceMemberDecl | ';';

interfaceMemberDecl
    : 'async'? interfaceMethodOrFieldDecl
    | interfaceGenericMethodDecl
    | 'void' identifier voidInterfaceMethodDeclaratorRest
    ;

interfaceMethodOrFieldDecl : type identifier interfaceMethodOrFieldRest;
interfaceMethodOrFieldRest : interfaceMethodDeclaratorRest;
methodDeclaratorRest : formalParameters (methodBody | ';');
voidMethodDeclaratorRest : methodDeclaratorRest;
interfaceMethodDeclaratorRest : formalParameters ';';

interfaceGenericMethodDecl
    : (typeParameters | 'async' asyncTypeParameters) type identifier interfaceMethodDeclaratorRest
    ;

voidInterfaceMethodDeclaratorRest : interfaceMethodDeclaratorRest;
constructorDeclaratorRest : formalParameters constructorBody;
destructorDeclaratorRest : '(' ')' destructorBody;

// 변수와 배열 초기화

variableDeclarators : variableDeclarator (',' variableDeclarator)*;
variableDeclarator : variableDeclaratorId ('=' variableInitializer)?;
variableDeclaratorId : identifier;
variableInitializer : arrayInitializer | expression;
arrayInitializer : '{' (variableInitializer (',' variableInitializer)* (',')?)? '}';
modifier : 'const';
enumConstantName : identifier;

// 타입과 매개변수

type : (classOrInterfaceType | primitiveType) ('[' ']')* | functionType;
classOrInterfaceType : identifier typeArguments?;
functionType : '(' typeList? ')' '->' type;
primitiveType : 'bool' | 'int' | 'float' | 'void' | 'string' | 'object' | 'type';
variableModifier : 'const' | 'local';
typeArguments : '<' typeArgument (',' typeArgument)* '>';
typeArgument : type;
formalParameters : '(' formalParameterDecls? ')';
closureParameters : formalParameters '->' type;
formalParameterDecls : variableModifiers type formalParameterDeclsRest;
formalParameterDeclsRest : variableDeclaratorId (',' formalParameterDecls)?;
methodBody : block;
constructorBody : block;
destructorBody : block;
qualifiedName : identifier;

literal
    : IntegerLiteral
    | FloatingPointLiteral
    | CharacterLiteral
    | StringLiteral
    | BooleanLiteral
    | NullLiteral
    ;

// 블록과 문장

block : '{' blockStatement* '}';
// 비동기 본문의 await t;는 문맥에 따라 대기식으로 읽는다.
blockStatement : localVariableDeclarationStatement | statement;
localVariableDeclarationStatement : localVariableDeclaration ';';
localVariableDeclaration : variableModifiers type variableDeclarators;
variableModifiers : variableModifier*;

statement
    : block
    | 'if' parExpression statement ('else' statement)?
    | 'for' '(' forControl ')' statement
    | 'while' parExpression statement
    | 'do' statement 'while' parExpression ';'
    | 'switch' parExpression '{' switchBlockStatementGroups '}'
    | 'return' expression? ';'
    | 'break' identifier? ';'
    | 'continue' identifier? ';'
    | 'delete' destroyer ';'
    | ';'
    | assignmentStatement ';'
    | statementExpression ';'
    | identifier ':' statement
    ;

switchBlockStatementGroups : switchBlockStatementGroup*;
switchBlockStatementGroup : switchLabel+ blockStatement*;

switchLabel
    : 'case' enumConstantName ':'
    | 'case' constantExpression ':'
    | 'default' ':'
    ;

forControl : enhancedForControl | forInit? ';' expression? ';' forUpdate?;
forInit : localVariableDeclaration | expressionList;
enhancedForControl : variableModifiers type identifier ':' expression;
forUpdate : expressionList;
// 대입은 독립 문장이다. 왼쪽에 값을 쓸 수 있는지는 의미 분석에서 검사한다.
assignmentStatement : conditionalExpression assignmentOperator expression;
parExpression : '(' expression ')';
expressionList : expression (',' expression)*;
statementExpression : expression;
constantExpression : expression;

// 식과 우선순위 (낮은 순서부터)

expression : closureDeclaration | conditionalExpression;

assignmentOperator
    : '=' | '+=' | '-=' | '*=' | '/=' | '&=' | '|=' | '^=' | '%=' | '<<=' | '>>='
    ;

conditionalExpression : conditionalOrExpression ('?' expression ':' conditionalExpression)?;
conditionalOrExpression : conditionalAndExpression (logicOrOp conditionalAndExpression)*;
logicOrOp : '||';
conditionalAndExpression : inclusiveOrExpression (logicAndOp inclusiveOrExpression)*;
logicAndOp : '&&';
inclusiveOrExpression : exclusiveOrExpression (bitOrOp exclusiveOrExpression)*;
bitOrOp : '|';
exclusiveOrExpression : andExpression (bitXorOp andExpression)*;
bitXorOp : '^';
andExpression : equalityExpression (bitAndOp equalityExpression)*;
bitAndOp : '&';
equalityExpression : isExpression (equalityOp isExpression)*;
equalityOp : '==' | '!=';
isExpression : relationalExpression ('is' type)?;
relationalExpression : shiftExpression (relationalOp shiftExpression)*;
relationalOp : '<=' | '>=' | '<' | '>';
shiftExpression : additiveExpression (shiftOp additiveExpression)*;
shiftOp : '<<' | '>>';
additiveExpression : multiplicativeExpression (additiveOp multiplicativeExpression)*;
additiveOp : '+' | '-';
multiplicativeExpression : unaryExpression (multiplicativeOp unaryExpression)*;
multiplicativeOp : '*' | '/' | '%';
unaryExpression : ('+' | '-') unaryExpression | unaryExpressionNotPlusMinus;

unaryExpressionNotPlusMinus
    : ('~' | '!') unaryExpression
    | awaitExpression
    | castExpression
    | postfixExpression
    ;

// await는 현재 비동기 본문에서만 단항 연산자다. 클로저마다 문맥이 새로 시작된다.
awaitExpression : 'await' unaryExpression;
// 단순 이름 뒤의 +와 -는 (x) - y처럼 이항 연산자로 읽는다.
castExpression
    : '(' identifier ')' unaryExpressionNotPlusMinus
    | '(' (primitiveType | identifier typeArguments) ('[' ']')* ')' unaryExpression
    | '(' identifier ('[' ']')+ ')' unaryExpression
    | '(' functionType ')' unaryExpression
    ;

postfixExpression : primary selector* ('++' | '--')?;

// 기본식, 호출, 생성과 해제

typeOfExpression : 'typeof' '(' type ')';

primary
    : typeOfExpression
    | parExpression
    | 'this'
    | literal
    | 'new' creator
    | 'operator' operatorOp arguments
    | identifier identifierSuffix?
    ;

// 타입 인수만 쓴 함수 참조는 구문 분석까지만 허용된다.
identifierSuffix : arguments | typeArguments arguments?;
creator : createdName (arrayCreatorRest | classCreatorRest);
createdName : classOrInterfaceType | primitiveType;
arrayCreatorRest : '[' (']' ('[' ']')* arrayInitializer | expression ']' ('[' expression ']')*);
classCreatorRest : arguments;
destroyer : identifier selector*;

selector
    : '.' identifier identifierSuffix?
    | '.' 'operator' operatorOp arguments
    | '[' expression ']'
    ;

arguments : '(' expressionList? ')';

// 문맥 키워드도 이름으로 쓸 수 있다. C++ 렉서는 모두 Identifier로 내보낸다.
identifier : Identifier | 'Task' | 'async' | 'await' | 'compute' | 'computeFrames';

// 예약어

ASSERT : 'assert';
BOOL : 'bool';
BREAK : 'break';
BYTE : 'byte';
CASE : 'case';
CATCH : 'catch';
CHAR : 'char';
CLASS : 'class';
CONST : 'const';
CONTINUE : 'continue';
DEFAULT : 'default';
DO : 'do';
DOUBLE : 'double';
ELSE : 'else';
ENUM : 'enum';
EXTENDS : 'extends';
FLOAT : 'float';
FOR : 'for';
IF : 'if';
GOTO : 'goto';
IMPLEMENTS : 'implements';
IMPORT : 'import';
IS : 'is';
TYPEOF : 'typeof';
INT : 'int';
INTERFACE : 'interface';
LONG : 'long';
LOCAL : 'local';
NEW : 'new';
OBJECT : 'object';
OPERATOR : 'operator';
PACKAGE : 'package';
PRIVATE : 'private';
PROTECTED : 'protected';
PUBLIC : 'public';
RETURN : 'return';
SHORT : 'short';
STATIC : 'static';
STRING : 'string';
SWITCH : 'switch';
THIS : 'this';
TYPE : 'type';
VOID : 'void';
VOLATILE : 'volatile';
WHILE : 'while';
DELETE_KW : 'delete';

// 정수

IntegerLiteral
    : DecimalIntegerLiteral
    | HexIntegerLiteral
    | OctalIntegerLiteral
    | BinaryIntegerLiteral
    ;

fragment DecimalIntegerLiteral : DecimalNumeral IntegerTypeSuffix?;
fragment HexIntegerLiteral : HexNumeral IntegerTypeSuffix?;
fragment OctalIntegerLiteral : OctalNumeral IntegerTypeSuffix?;
fragment BinaryIntegerLiteral : BinaryNumeral IntegerTypeSuffix?;
fragment IntegerTypeSuffix : [lL];
fragment DecimalNumeral : '0' | NonZeroDigit (Digits? | Underscores Digits);
fragment Digits : Digit (DigitsAndUnderscores? Digit)?;
fragment Digit : '0' | NonZeroDigit;
fragment NonZeroDigit : [1-9];
fragment DigitsAndUnderscores : DigitOrUnderscore+;
fragment DigitOrUnderscore : Digit | '_';
fragment Underscores : '_'+;
fragment HexNumeral : '0' [xX] HexDigits;
fragment HexDigits : HexDigit (HexDigitsAndUnderscores? HexDigit)?;
fragment HexDigit : [0-9a-fA-F];
fragment HexDigitsAndUnderscores : HexDigitOrUnderscore+;
fragment HexDigitOrUnderscore : HexDigit | '_';
fragment OctalNumeral : '0' Underscores? OctalDigits;
fragment OctalDigits : OctalDigit (OctalDigitsAndUnderscores? OctalDigit)?;
fragment OctalDigit : [0-7];
fragment OctalDigitsAndUnderscores : OctalDigitOrUnderscore+;
fragment OctalDigitOrUnderscore : OctalDigit | '_';
fragment BinaryNumeral : '0' [bB] BinaryDigits;
fragment BinaryDigits : BinaryDigit (BinaryDigitsAndUnderscores? BinaryDigit)?;
fragment BinaryDigit : [01];
fragment BinaryDigitsAndUnderscores : BinaryDigitOrUnderscore+;
fragment BinaryDigitOrUnderscore : BinaryDigit | '_';

// 부동소수점 수

FloatingPointLiteral : DecimalFloatingPointLiteral | HexadecimalFloatingPointLiteral;

fragment DecimalFloatingPointLiteral
    : Digits '.' Digits? ExponentPart? FloatTypeSuffix?
    | '.' Digits ExponentPart? FloatTypeSuffix?
    | Digits ExponentPart FloatTypeSuffix?
    | Digits FloatTypeSuffix
    ;

fragment ExponentPart : ExponentIndicator SignedInteger;
fragment ExponentIndicator : [eE];
fragment SignedInteger : Sign? Digits;
fragment Sign : [+\-];
fragment FloatTypeSuffix : [fFdD];
fragment HexadecimalFloatingPointLiteral : HexSignificand BinaryExponent FloatTypeSuffix?;
fragment HexSignificand : HexNumeral '.'? | '0' [xX] HexDigits? '.' HexDigits;
fragment BinaryExponent : BinaryExponentIndicator SignedInteger;
fragment BinaryExponentIndicator : [pP];

// 논리값, 문자, 문자열과 null

BooleanLiteral : 'true' | 'false';
CharacterLiteral : '\'' SingleCharacter '\'' | '\'' EscapeSequence '\'';
fragment SingleCharacter : ~['\\];
StringLiteral : '"' StringCharacters? '"';
fragment StringCharacters : StringCharacter+;
fragment StringCharacter : ~["\\] | EscapeSequence;
fragment EscapeSequence : '\\' [btnfr"'\\] | OctalEscape;

fragment OctalEscape
    : '\\' OctalDigit
    | '\\' OctalDigit OctalDigit
    | '\\' ZeroToThree OctalDigit OctalDigit
    ;

fragment ZeroToThree : [0-3];
NullLiteral : 'null';

// 구분 기호와 연산자

LPAREN : '(';
RPAREN : ')';
LBRACE : '{';
RBRACE : '}';
LBRACK : '[';
RBRACK : ']';
SEMI : ';';
COMMA : ',';
DOT : '.';
ASSIGN : '=';
GT : '>';
LT : '<';
BANG : '!';
TILDE : '~';
QUESTION : '?';
COLON : ':';
EQUAL : '==';
LE : '<=';
GE : '>=';
NOTEQUAL : '!=';
AND : '&&';
OR : '||';
INC : '++';
DEC : '--';
ADD : '+';
SUB : '-';
MUL : '*';
DIV : '/';
BITAND : '&';
BITOR : '|';
CARET : '^';
MOD : '%';
LSHIFT : '<<';
// 중첩 타입의 닫는 꺾쇠는 Box<Box<int> >처럼 띄어 쓴다.
RSHIFT : '>>';
ADD_ASSIGN : '+=';
SUB_ASSIGN : '-=';
MUL_ASSIGN : '*=';
DIV_ASSIGN : '/=';
AND_ASSIGN : '&=';
OR_ASSIGN : '|=';
XOR_ASSIGN : '^=';
MOD_ASSIGN : '%=';
LSHIFT_ASSIGN : '<<=';
RSHIFT_ASSIGN : '>>=';
URSHIFT_ASSIGN : '>>>=';
ARROW : '->';

// 식별자

// instanceof는 폐기된 표기다. 이 토큰은 어떤 구문 규칙에서도 허용하지 않는다.
OBSOLETE_INSTANCEOF : 'instanceof';
Identifier : JavaLetter JavaLetterOrDigit*;
fragment JavaLetter : [a-zA-Z$_];
fragment JavaLetterOrDigit : [a-zA-Z0-9$_];
AT : '@';
ELLIPSIS : '...';

// 공백, 주석과 파일 시작 표시

WS : [ \t\r\n\u000C]+ -> skip;
COMMENT : '/*' .*? '*/' -> skip;
LINE_COMMENT : '//' ~[\r\n]* -> skip;
BOM : '\uFEFF';
