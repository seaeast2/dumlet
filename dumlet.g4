grammar dumlet;

// starting point for parsing a java file
/* The annotations are separated out to make parsing faster, but must be associated with
   a packageDeclaration or a typeDeclaration (and not an empty one). */
/*compilationUnit
    :   annotations
        (   packageDeclaration importDeclaration* typeDeclaration*
        |   classOrInterfaceDeclaration typeDeclaration*
        )
        EOF
    |   packageDeclaration? importDeclaration* typeDeclaration*
        EOF
    ;*/

compilationUnit
    : importDeclaration* globalStatement* EOF
    ;

// 일단 Package 는 구현 안함.AA aa = new AA(); // 암시적 전역 변수 초기화 함수 생성
//packageDeclaration
//    :   'package' qualifiedName ';'
//    ;

importDeclaration
    //:   'import' 'static'? qualifiedName ('.' '*')? ';'
    :   'import' qualifiedName ';'
    ;

globalStatement
    : globalVariableDeclaration // global variable
    | globalMethodDeclaration // global function
    | globalGenericMethodOrConstructorDecl
    | typeDeclaration // class
//    | statement // 최초 test 목적. 차후에는 main() 함수를 인식하거나, 자동으로 class Global 를 생성하도록 하는 방식으로 가야 할 것 같다.
    | ';'
    ;

globalVariableDeclaration
    :   /*variableModifiers*/ type variableDeclarators ';'
    ;

globalMethodDeclaration
    : type ( methodDeclaration | operatorMethodDeclaration )
    ;

globalGenericMethodOrConstructorDecl
    : genericMethodOrConstructorDecl
    ;

typeDeclaration
    :   classOrInterfaceDeclaration
    ;

classOrInterfaceDeclaration
//  :   classOrInterfaceModifiers (classDeclaration | interfaceDeclaration)
    : classDeclaration | interfaceDeclaration
    ;

/*classOrInterfaceModifiers
    :   classOrInterfaceModifier*
    ;*/

/*classOrInterfaceModifier
    :   *//*annotation    |   // class or interface*//*
       (   'public'     // class or interface
        |   'protected'  // class or interface
//        |   'private'    // class or interface
//        |   'abstract'   // class or interface
        |   'static'     // class or interface
//        |   'final'      // class only -- does not apply to interfaces
//        |   'strictfp'   // class or interface
        )
    ;*/

modifiers
    :   modifier*
    ;

classDeclaration
    :   normalClassDeclaration
    |   enumDeclaration
    ;

normalClassDeclaration
    :   'class' Identifier typeParameters?
        ('extends' type)?
        ('implements' typeList)?
        classBody
    ;

typeParameters
    :   '<' typeParameter (',' typeParameter)* '>'
    ;

typeParameter
    :   Identifier ('extends' typeBound)?
    ;

typeBound
    //:   type ('&' type)*
    :   type
    ;

enumDeclaration
    :   ENUM Identifier /*('implements' typeList)?*/ enumBody
    ;

enumBody
    :   '{' enumConstants? /*','? enumBodyDeclarations?*/ '}'
    ;

enumConstants
    :   enumConstant (',' enumConstant)*
    ;

enumConstant
    :  // annotations? Identifier arguments? classBody?
    Identifier ('=' expression)?
    ;

/*enumBodyDeclarations
    :   ';' (classBodyDeclaration)*
    ;*/

interfaceDeclaration
    :   normalInterfaceDeclaration
//    |   annotationTypeDeclaration
    ;

normalInterfaceDeclaration
    :   'interface' Identifier typeParameters? ('extends' typeList)? interfaceBody
    ;

typeList
    :   type (',' type)*
    ;

classBody
    :  '{' classBodyDeclaration* '}'
    ;

interfaceBody
    :   '{' interfaceBodyDeclaration* '}'
    ;

classBodyDeclaration
    :   ';'
//    |   /*'static'?*/ block
    |   modifiers memberDecl
    ;

memberDecl
    :   genericMethodOrConstructorDecl
    |   memberDeclaration
    |   'void' Identifier voidMethodDeclaratorRest
    |   Identifier constructorDeclaratorRest
    |   '~' Identifier destructorDeclaratorRest
//    |   interfaceDeclaration
//    |   classDeclaration
    ;

memberDeclaration
    : type (methodDeclaration | operatorMethodDeclaration | fieldDeclaration)
    ;

genericMethodOrConstructorDecl
    : typeParameters genericMethodOrConstructorRest
    ;

genericMethodOrConstructorRest
    //: (type | 'void') Identifier methodDeclaratorRest
    : (type | 'void') ( methodDeclaration | operatorMethodDeclaration )
    | Identifier constructorDeclaratorRest
    ;

methodDeclaration
    : Identifier methodDeclaratorRest
    ;

operatorMethodDeclaration
    : 'operator' operatorOp methodDeclaratorRest
    ;

operatorOp
    : '+'
    | '-'
    | '*'
    | '/'
    | '&&'
    | '||'
    | '=='
    | '!='
    | '+='
    | '-='
    | '*='
    | '/='
    | '[' ']'
    | '&'
    | '|'
    | '^'
    | '~'
    | '<<'
    | '>>'
    | '&='
    | '|='
    | '^='
    | '<<='
    | '>>='
    ;

closureDeclaration
    : closureParameters methodBody
    ;

fieldDeclaration
    :   variableDeclarators ';'
    ;

interfaceBodyDeclaration
    :   modifiers interfaceMemberDecl
    |   ';'
    ;

interfaceMemberDecl
    :   interfaceMethodOrFieldDecl
    |   interfaceGenericMethodDecl
    |   'void' Identifier voidInterfaceMethodDeclaratorRest
//    |   interfaceDeclaration
//    |   classDeclaration
    ;

interfaceMethodOrFieldDecl
    :   type Identifier interfaceMethodOrFieldRest
    ;

interfaceMethodOrFieldRest
//    :   constantDeclaratorsRest ';'
    :   interfaceMethodDeclaratorRest
    ;

methodDeclaratorRest
//    :   formalParameters ('[' ']')*
        /*('throws' qualifiedNameList)?*/
    :   formalParameters
        (   methodBody
        |   ';'
        )
    ;

voidMethodDeclaratorRest
    :   formalParameters/* ('throws' qualifiedNameList)?*/
        (   methodBody
        |   ';'
        )
    ;

interfaceMethodDeclaratorRest
    :   formalParameters /*('[' ']')* ('throws' qualifiedNameList)?*/ ';'
    ;

interfaceGenericMethodDecl
    :   typeParameters (type | 'void') Identifier interfaceMethodDeclaratorRest
    ;

voidInterfaceMethodDeclaratorRest
    :   formalParameters /*('throws' qualifiedNameList)?*/ ';'
    ;

// 생성자
constructorDeclaratorRest
    :   formalParameters /*('throws' qualifiedNameList)?*/ constructorBody
    ;

// 소멸자
destructorDeclaratorRest
    : '(' ')' destructorBody
    ;


/*constantDeclarator
    :   Identifier constantDeclaratorRest
    ;*/

variableDeclarators
    :   variableDeclarator (',' variableDeclarator)*
    ;

variableDeclarator
    :   variableDeclaratorId ('=' variableInitializer)?
    ;

/*constantDeclaratorsRest
    :   constantDeclaratorRest (',' constantDeclarator)*
    ;

constantDeclaratorRest
    :   ('[' ']')* '=' variableInitializer
    ;*/

variableDeclaratorId
//    :   Identifier ('[' ']')*
    :   Identifier
    ;

variableInitializer
    :   arrayInitializer
    |   expression
    ;

arrayInitializer
    :   '{' (variableInitializer (',' variableInitializer)* (',')? )? '}'
    ;

modifier
    :/*   annotation  |*/
    (   //'public'
//        |   'protected'
//        |   'private'
//        |   'static'
//        |   'abstract'
//        |   'final'
        'const'
//        |   'native'
//        |   'synchronized'
//        |   'transient'
//        |   'volatile'
//        |   'strictfp'
        )
    ;

/*packageOrTypeName
    :   qualifiedName
    ;*/

enumConstantName
    :   Identifier
    ;

/*typeName
    :   qualifiedName
    ;*/

type
	:	classOrInterfaceType ('[' ']')*
	|	functionType ('[' ']')*
	|	primitiveType ('[' ']')*
	;

classOrInterfaceType
//	:	Identifier /*typeArguments?*/ ('.' Identifier /*typeArguments?*/ )* // inner class를 지원할 때 사용
    : Identifier typeArguments?
	;

functionType
    : '(' typeList? ')''->' type
    ;

primitiveType
    : 'bool'
//    |   'char'
//    |   'byte'
//    |   'short'
    | 'int'
//    |   'long'
    | 'float'
//    |   'double'
    | 'void'
    | 'string'
    | 'object' // TODO : object 는 primitive 타입이 아닌데 여기 와도 되나?
    ;

variableModifier
    : 'const'
    | 'local'
//  : 'final'
//  |  annotation
    ;

typeArguments
    :   '<' typeArgument (',' typeArgument)* '>'
    ;

typeArgument
    :   type
//    |   '?' (('extends' | 'super') type)?
    ;

/*qualifiedNameList
    :   qualifiedName (',' qualifiedName)*
    ;*/

formalParameters
    :   '(' formalParameterDecls? ')'
    ;

// closure 정의시 파라미터
closureParameters
    : '(' formalParameterDecls? ')' '->' type
    ;

formalParameterDecls
    :   variableModifiers type formalParameterDeclsRest
    ;

formalParameterDeclsRest
    :   variableDeclaratorId (',' formalParameterDecls)?
//    |   '...' variableDeclaratorId
    ;

methodBody
    :   block
    ;

constructorBody
    :   block
    ;

destructorBody
    :   block
    ;

qualifiedName
    //:   Identifier ('.' Identifier)*
    :   Identifier
    ;

literal
    :   IntegerLiteral
    |   FloatingPointLiteral
    |   CharacterLiteral
    |   StringLiteral
    |   BooleanLiteral
    |   'null'
    ;

// ANNOTATIONS

/*annotations
    :   annotation+
    ;*/

/*annotation
    :   '@' annotationName ( '(' ( elementValuePairs | elementValue )? ')' )?
    ;*/

/*annotationName
    : Identifier ('.' Identifier)*
    ;*/

/*elementValuePairs
    :   elementValuePair (',' elementValuePair)*
    ;*/

/*elementValuePair
    :   Identifier '=' elementValue
    ;*/

/*elementValue
    :   conditionalExpression
    |   annotation
    |   elementValueArrayInitializer
    ;*/

/*elementValueArrayInitializer
    :   '{' (elementValue (',' elementValue)*)? (',')? '}'
    ;*/

/*annotationTypeDeclaration
    :   '@' 'interface' Identifier annotationTypeBody
    ;*/

/*annotationTypeBody
    :   '{' (annotationTypeElementDeclaration)* '}'
    ;*/

/*annotationTypeElementDeclaration
    :   modifiers annotationTypeElementRest
	|	';' // this is not allowed by the grammar, but apparently allowed by the actual compiler
    ;*/

/*annotationTypeElementRest
    :   type annotationMethodOrConstantRest ';'
    |   normalClassDeclaration ';'?
    |   normalInterfaceDeclaration ';'?
    |   enumDeclaration ';'?
    |   annotationTypeDeclaration ';'?
    ;*/

/*annotationMethodOrConstantRest
    :   annotationMethodRest
    |   annotationConstantRest
    ;*/

/*annotationMethodRest
    :   Identifier '(' ')' defaultValue?
    ;*/

/*annotationConstantRest
    :   variableDeclarators
    ;*/

/*defaultValue
    :   'default' elementValue
    ;*/

// STATEMENTS / BLOCKS

block
    :   '{' blockStatement* '}'
    ;

blockStatement
    :   localVariableDeclarationStatement
//    |   classOrInterfaceDeclaration
    |   statement
    ;

localVariableDeclarationStatement
    :    localVariableDeclaration ';'
    ;

localVariableDeclaration
    :   variableModifiers type variableDeclarators
    ;

variableModifiers
    :   variableModifier*
    ;

statement
    :	block
//    |   ASSERT expression (':' expression)? ';'
    |   'if' parExpression statement ('else' statement)?
    |   'for' '(' forControl ')' statement
    |   'while' parExpression statement
    |   'do' statement 'while' parExpression ';'
//    |   'try' block (catches finallyBlock? | finallyBlock)
//	|	'try' resourceSpecification block catches? finallyBlock?
    |   'switch' parExpression '{' switchBlockStatementGroups '}'
//    |   'synchronized' parExpression block
    |   'return' expression? ';'
//    |   'throw' expression ';'
    |   'break' Identifier? ';'
    |   'continue' Identifier? ';'
    |   'delete' destroyer ';'
    |   ';'
    |   assignmentStatement ';' // 대입연산은 statement 로 뺌
    |   statementExpression ';'
    |   Identifier ':' statement
    ;

/*catches
    :   catchClause+
    ;*/

/*catchClause
    :   'catch' '(' variableModifiers catchType Identifier ')' block
    ;*/

/*catchType
	:	qualifiedName ('|' qualifiedName)*
	;*/

/*finallyBlock
	:	'finally' block
	;*/

/*resourceSpecification
	:	'(' resources ';'? ')'
	;*/

/*resources
	:	resource (';' resource)*
	;*/

/*resource
	:	variableModifiers classOrInterfaceType variableDeclaratorId '=' expression
	;*/

/*formalParameter
    :   variableModifiers type variableDeclaratorId
    ;*/

switchBlockStatementGroups
    :   (switchBlockStatementGroup)*
    ;

/* The change here (switchLabel -> switchLabel+) technically makes this grammar
   ambiguous; but with appropriately greedy parsing it yields the most
   appropriate AST, one in which each group, except possibly the last one, has
   labels and statements. */
switchBlockStatementGroup
    :   switchLabel+ blockStatement*
    ;

switchLabel
    :   'case' enumConstantName ':'
    |   'case' constantExpression ':'
    |   'default' ':'
    ;

forControl
    :   enhancedForControl
    |   forInit? ';' expression? ';' forUpdate?
    ;

forInit
    :   localVariableDeclaration
    |   expressionList
    ;

enhancedForControl
    :   variableModifiers type Identifier ':' expression
    ;

forUpdate
    :   expressionList
    ;

assignmentStatement // 대입연산
    : conditionalExpression assignmentOperator expression
    ;


// EXPRESSIONS

parExpression
    :   '(' expression ')'
    ;

expressionList
    :   expression (',' expression)*
    ;

statementExpression
    :   expression
    ;

constantExpression
    :   expression
    ;

expression
    : closureDeclaration // 클로저는 expression 임
    //| conditionalExpression (assignmentOperator expression)?
    | conditionalExpression
    ;

assignmentOperator
    :   '='
    |   '+='
    |   '-='
    |   '*='
    |   '/='
    |   '&='
    |   '|='
    |   '^='
    |   '%='
    |   '<<='
    |   '>>='
//    |   '>>>='
    ;

conditionalExpression
    :   conditionalOrExpression ( '?' expression ':' conditionalExpression )?
    ;

conditionalOrExpression
    :   conditionalAndExpression ( logicOrOp conditionalAndExpression )*
    ;

logicOrOp
    : '||'
    ;

conditionalAndExpression
    :   inclusiveOrExpression ( logicAndOp inclusiveOrExpression )*
    ;

logicAndOp
    : '&&'
    ;

inclusiveOrExpression
    :   exclusiveOrExpression ( bitOrOp exclusiveOrExpression )*
    ;

bitOrOp
    : '|'
    ;

exclusiveOrExpression
    :   andExpression ( bitXorOp andExpression )*
    ;

bitXorOp
    : '^'
    ;

andExpression
    :   equalityExpression ( bitAndOp equalityExpression )*
    ;

bitAndOp
    : '&'
    ;

equalityExpression
    :   instanceOfExpression ( equalityOp instanceOfExpression )*
    ;

equalityOp
    : '=='
    | '!='
    ;

instanceOfExpression
    :   relationalExpression ('instanceof' type)?
    ;

relationalExpression
    :   shiftExpression ( relationalOp shiftExpression )*
    ;

relationalOp
    :   '<='
    |   '>='
    |   '<'
    |   '>'
    ;

shiftExpression
    :   additiveExpression ( shiftOp additiveExpression )*
    ;

shiftOp
//    :   t1='<' t2='<'
//        { $t1.getLine() == $t2.getLine() &&
//          $t1.getCharPositionInLine() + 1 == $t2.getCharPositionInLine() }?
//    |   t1='>' t2='>' t3='>'
//        { $t1.getLine() == $t2.getLine() &&
//          $t1.getCharPositionInLine() + 1 == $t2.getCharPositionInLine() &&
//          $t2.getLine() == $t3.getLine() &&
//          $t2.getCharPositionInLine() + 1 == $t3.getCharPositionInLine() }?
//    |   t1='>' t2='>'
//        { $t1.getLine() == $t2.getLine() &&
//          $t1.getCharPositionInLine() + 1 == $t2.getCharPositionInLine() }?
    : '<<'
    | '>>'
    ;


additiveExpression
    :   multiplicativeExpression ( additiveOp multiplicativeExpression )*
    ;

additiveOp
    : '+'
    | '-'
    ;

multiplicativeExpression
    :   unaryExpression ( multiplicativeOp unaryExpression )*
    ;

multiplicativeOp
    : '*'
    | '/'
    | '%'
    ;

unaryExpression
    :   '+' unaryExpression
    |   '-' unaryExpression
//    |   '++' unaryExpression
//    |   '--' unaryExpression
    |   unaryExpressionNotPlusMinus
    ;

unaryExpressionNotPlusMinus
    :   '~' unaryExpression
    |   '!' unaryExpression
    |   castExpression
//  |   postfix
    |   primary selector* ('++'|'--')?
    ;

castExpression
    // (x) + y and (x) - y group x. Write (T)(-y) to cast a negative operand.
    : '(' Identifier ')' unaryExpressionNotPlusMinus
    | '(' (primitiveType | functionType | Identifier typeArguments) ('[' ']')* ')' unaryExpression
    | '(' Identifier ('[' ']')+ ')' unaryExpression
    ;

/*postfix
    : primary ('++'|'--')?
    | primary (
        arrayIndexSuffix // Array index reference
        | '.'primary // class Member reference
        | arguments // Function call
        )*
    ;*/

primary
    :   parExpression
    |   'this' // arguments?
    |   'operator' operatorOp arguments
//    |   'super' superSuffix
    |   literal
    |   'new' creator
//    |   'delete' destroyer
//	|	nonWildcardTypeArguments explicitGenericInvocationSuffix /*(explicitGenericInvocationSuffix  | 'this' arguments) */
    |   Identifier  ('.' Identifier)* typeArguments? identifierSuffix?
//    |   primitiveType ('[' ']')* '.' 'class'
//    |   'void' '.' 'class'
    ;

/*arrayIndexSuffix
    : '[' expression ']'
    ;*/

identifierSuffix
//    : ('[' ']')+ '.' 'class'
    : '[' expression ']'
    |   arguments
//    |   '.' 'class'
//    |   '.' explicitGenericInvocation
//    |   '.' 'this'
//    |   '.' 'super' arguments
//    |   '.' 'new' nonWildcardTypeArguments? innerCreator
    ;
// creator --------------------------------------------------
creator
    //: nonWildcardTypeArguments createdName classCreatorRest
    : createdName (arrayCreatorRest | classCreatorRest)
    ;

createdName
    //: Identifier /*typeArgumentsOrDiamond?*/ ('.' Identifier /*typeArgumentsOrDiamond?*/)* // inner class 를 지원 할 때
    : Identifier typeArguments? /*typeArgumentsOrDiamond?*/
	| primitiveType
    ;

/*innerCreator
    :   Identifier nonWildcardTypeArgumentsOrDiamond? classCreatorRest
    ;*/

arrayCreatorRest
    :   '['
        (   ']' ('[' ']')* arrayInitializer
//        |   expression ']' ('[' expression ']')* ('[' ']')*
        |   expression ']' ('[' expression ']')* // 배열 생성은 무조건 [4][6] 처럼 크기를 지정 해야 함.
        )
    ;

classCreatorRest
    :   arguments
//    :   arguments classBody?
    ;

// destoryer --------------------------------------------------
destroyer
    : Identifier selector*
    ;



// destoryer --------------------------------------------------
/*
explicitGenericInvocation
    :   nonWildcardTypeArguments explicitGenericInvocationSuffix
    ;
*/

/*
nonWildcardTypeArguments
    :   '<' typeList '>'
    ;
*/


/*
typeArgumentsOrDiamond
	:	'<' '>'
	|	typeArguments
	;
*/

/*nonWildcardTypeArgumentsOrDiamond
	:	'<' '>'
	|	nonWildcardTypeArguments
	;*/

selector
    :   '.' Identifier typeArguments? arguments?
    |   '.' 'operator' operatorOp arguments
//	|	'.' explicitGenericInvocation
//    |   '.' 'this'
//    |   '.' 'super' superSuffix
//    |   '.' 'new' nonWildcardTypeArguments? innerCreator
    |   '[' expression ']'
    ;

/*
superSuffix
    :   arguments
    |   '.' Identifier arguments?
    ;
*/

/*
explicitGenericInvocationSuffix
	:	'super' superSuffix
	|	Identifier arguments
	;
*/

arguments
    :   '(' expressionList? ')'
    ;

// LEXER

// §3.9 Keywords

//ABSTRACT : 'abstract';
ASSERT : 'assert';
//BOOLEAN : 'boolean';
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
//FINAL : 'final';
//FINALLY : 'finally';
FLOAT : 'float';
FOR : 'for';
IF : 'if';
GOTO : 'goto';
IMPLEMENTS : 'implements';
IMPORT : 'import';
INSTANCEOF : 'instanceof';
INT : 'int';
INTERFACE : 'interface';
LONG : 'long';
LOCAL : 'local';
//NATIVE : 'native';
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
//STRICTFP : 'strictfp';
SUPER : 'super';
SWITCH : 'switch';
//SYNCHRONIZED : 'synchronized';
THIS : 'this';
//THROW : 'throw';
//THROWS : 'throws';
//TRANSIENT : 'transient';
//TRY : 'try';
VOID : 'void';
VOLATILE : 'volatile';
WHILE : 'while';

// §3.10.1 Integer Literals

IntegerLiteral
	:	DecimalIntegerLiteral
	|	HexIntegerLiteral
	|	OctalIntegerLiteral
	|	BinaryIntegerLiteral
	;

fragment
DecimalIntegerLiteral
	:	DecimalNumeral IntegerTypeSuffix?
	;

fragment
HexIntegerLiteral
	:	HexNumeral IntegerTypeSuffix?
	;

fragment
OctalIntegerLiteral
	:	OctalNumeral IntegerTypeSuffix?
	;

fragment
BinaryIntegerLiteral
	:	BinaryNumeral IntegerTypeSuffix?
	;

fragment
IntegerTypeSuffix
	:	[lL]
	;

fragment
DecimalNumeral
	:	'0'
	|	NonZeroDigit (Digits? | Underscores Digits)
	;

fragment
Digits
	:	Digit (DigitsAndUnderscores? Digit)?
	;

fragment
Digit
	:	'0'
	|	NonZeroDigit
	;

fragment
NonZeroDigit
	:	[1-9]
	;

fragment
DigitsAndUnderscores
	:	DigitOrUnderscore+
	;

fragment
DigitOrUnderscore
	:	Digit
	|	'_'
	;

fragment
Underscores
	:	'_'+
	;

fragment
HexNumeral
	:	'0' [xX] HexDigits
	;

fragment
HexDigits
	:	HexDigit (HexDigitsAndUnderscores? HexDigit)?
	;

fragment
HexDigit
	:	[0-9a-fA-F]
	;

fragment
HexDigitsAndUnderscores
	:	HexDigitOrUnderscore+
	;

fragment
HexDigitOrUnderscore
	:	HexDigit
	|	'_'
	;

fragment
OctalNumeral
	:	'0' Underscores? OctalDigits
	;

fragment
OctalDigits
	:	OctalDigit (OctalDigitsAndUnderscores? OctalDigit)?
	;

fragment
OctalDigit
	:	[0-7]
	;

fragment
OctalDigitsAndUnderscores
	:	OctalDigitOrUnderscore+
	;

fragment
OctalDigitOrUnderscore
	:	OctalDigit
	|	'_'
	;

fragment
BinaryNumeral
	:	'0' [bB] BinaryDigits
	;

fragment
BinaryDigits
	:	BinaryDigit (BinaryDigitsAndUnderscores? BinaryDigit)?
	;

fragment
BinaryDigit
	:	[01]
	;

fragment
BinaryDigitsAndUnderscores
	:	BinaryDigitOrUnderscore+
	;

fragment
BinaryDigitOrUnderscore
	:	BinaryDigit
	|	'_'
	;

// §3.10.2 Floating-Point Literals

FloatingPointLiteral
	:	DecimalFloatingPointLiteral
	|	HexadecimalFloatingPointLiteral
	;

fragment
DecimalFloatingPointLiteral
	:	Digits '.' Digits? ExponentPart? FloatTypeSuffix?
	|	'.' Digits ExponentPart? FloatTypeSuffix?
	|	Digits ExponentPart FloatTypeSuffix?
	|	Digits FloatTypeSuffix
	;

fragment
ExponentPart
	:	ExponentIndicator SignedInteger
	;

fragment
ExponentIndicator
	:	[eE]
	;

fragment
SignedInteger
	:	Sign? Digits
	;

fragment
Sign
	:	[+\-]
	;

fragment
FloatTypeSuffix
	:	[fFdD]
	;

fragment
HexadecimalFloatingPointLiteral
	:	HexSignificand BinaryExponent FloatTypeSuffix?
	;

fragment
HexSignificand
	:	HexNumeral '.'?
	|	'0' [xX] HexDigits? '.' HexDigits
	;

fragment
BinaryExponent
	:	BinaryExponentIndicator SignedInteger
	;

fragment
BinaryExponentIndicator
	:	[pP]
	;

// §3.10.3 Boolean Literals

BooleanLiteral
	:	'true'
	|	'false'
	;

// §3.10.4 Character Literals

CharacterLiteral
	:	'\'' SingleCharacter '\''
	|	'\'' EscapeSequence '\''
	;

fragment
SingleCharacter
	:	~['\\]
	;

// §3.10.5 String Literals

StringLiteral
	:	'"' StringCharacters? '"'
	;

fragment
StringCharacters
	:	StringCharacter+
	;

fragment
StringCharacter
	:	~["\\]
	|	EscapeSequence
	;

// §3.10.6 Escape Sequences for Character and String Literals

fragment
EscapeSequence
	:	'\\' [btnfr"'\\]
	|	OctalEscape
	;

fragment
OctalEscape
	:	'\\' OctalDigit
	|	'\\' OctalDigit OctalDigit
	|	'\\' ZeroToThree OctalDigit OctalDigit
	;

fragment
ZeroToThree
	:	[0-3]
	;

// §3.10.7 The Null Literal

NullLiteral
	:	'null'
	;

// §3.11 Separators

LPAREN : '(';
RPAREN : ')';
LBRACE : '{';
RBRACE : '}';
LBRACK : '[';
RBRACK : ']';
SEMI : ';';
COMMA : ',';
DOT : '.';

// §3.12 Operators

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


// §3.8 Identifiers (must appear after all keywords in the grammar)

Identifier
	:	JavaLetter JavaLetterOrDigit*
	;

fragment
JavaLetter
	:	[a-zA-Z$_] // these are the "java letters" below 0xFF
	/*|	// covers all characters above 0xFF which are not a surrogate
		~[\u0000-\u00FF\uD800-\uDBFF]
		{Character.isJavaIdentifierStart(_input.LA(-1))}?
	|	// covers UTF-16 surrogate pairs encodings for U+10000 to U+10FFFF
		[\uD800-\uDBFF] [\uDC00-\uDFFF]
		{Character.isJavaIdentifierStart(Character.toCodePoint((char)_input.LA(-2), (char)_input.LA(-1)))}?*/
	;

fragment
JavaLetterOrDigit
	:	[a-zA-Z0-9$_] // these are the "java letters or digits" below 0xFF
	/*|	// covers all characters above 0xFF which are not a surrogate
		~[\u0000-\u00FF\uD800-\uDBFF]
		{Character.isJavaIdentifierPart(_input.LA(-1))}?
	|	// covers UTF-16 surrogate pairs encodings for U+10000 to U+10FFFF
		[\uD800-\uDBFF] [\uDC00-\uDFFF]
		{Character.isJavaIdentifierPart(Character.toCodePoint((char)_input.LA(-2), (char)_input.LA(-1)))}?*/
	;

//
// Additional symbols not defined in the lexical specification
//

AT : '@';
ELLIPSIS : '...';

//
// Whitespace and comments
//

WS  :  [ \t\r\n\u000C]+ -> skip
    ;

COMMENT
    :   '/*' .*? '*/' -> skip
    ;

LINE_COMMENT
    :   '//' ~[\r\n]* -> skip
    ;
