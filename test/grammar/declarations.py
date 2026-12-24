"""Compilation units, declarations, types, parameters and literal grammar."""

CASES = [
    dict(name="async_method", rules="globalMethodDeclaration methodDeclaration",
         source="async Task<int> get(int x){return x;} async Task main(){await get(7);}",
         ast=['"async":true', '"kind":"AwaitNode"']),
    dict(name="contextual_async_names", rules="globalMethodDeclaration methodDeclaration",
         source="class async {} class await {} async f(){return new async();} "
                "void g(){ await a; int async = 2; int await = async; }",
         ast=['"name":"async"', '"name":"await"']),
    dict(name="empty_unit", rules="compilationUnit", source="",
         ast=['"variables":[]', '"functions":[]', '"classes":[]', '"enums":[]']),
    dict(name="globals_and_imports", file="declarations/modules.dum",
         imports=["offset.dum", "console.dum"],
         rules=("compilationUnit importDeclaration qualifiedName globalStatement "
                "globalVariableDeclaration globalMethodDeclaration "
                "globalGenericMethodOrConstructorDecl genericMethodOrConstructorDecl "
                "genericMethodOrConstructorRest methodDeclaration methodDeclaratorRest "
                "variableDeclarators variableDeclarator variableDeclaratorId variableInitializer"),
         ast=['"file":"offset.dum"', '"file":"console.dum"', '"name":"spare"',
              '"name":"identity","kind":"GenericFunctionDecl","typeParams":[{"name":"T"'],
         output="22"),
    dict(name="generic_hierarchy", file="declarations/hierarchy.dum",
         rules=("typeDeclaration classOrInterfaceDeclaration classDeclaration normalClassDeclaration "
                "interfaceDeclaration normalInterfaceDeclaration typeParameters typeParameter "
                "typeBound typeList classBody interfaceBody classBodyDeclaration modifiers modifier "
                "memberDecl memberDeclaration fieldDeclaration genericMethodOrConstructorDecl "
                "genericMethodOrConstructorRest constructorDeclaratorRest methodDeclaratorRest "
                "voidMethodDeclaratorRest interfaceBodyDeclaration interfaceMemberDecl "
                "interfaceMethodOrFieldDecl interfaceMethodOrFieldRest interfaceMethodDeclaratorRest "
                "interfaceGenericMethodDecl voidInterfaceMethodDeclaratorRest"),
         ast=['"name":"Channel","kind":"GenericClassDecl","interface":true',
              '"bound":{"name":"Root"', '"interfaces":[{"name":"Reader"',
              '"base":{"name":"Store"', '"interfaces":[{"name":"Channel"',
              '"name":"peek","const":true', '"name":"limit","const":true',
              '"name":"Queue","kind":"GenericFunctionDecl","typeParams":[{"name":"V"',
              '"name":"convert","kind":"GenericFunctionDecl","typeParams":[{"name":"V"',
              '"name":"accept","kind":"GenericFunctionDecl","typeParams":[{"name":"U"',
              '"name":"nativeCall"']),
    dict(name="interface_and_lifetime", file="declarations/members.dum",
         rules=("classBody classBodyDeclaration memberDecl memberDeclaration fieldDeclaration "
                "methodDeclaration methodDeclaratorRest voidMethodDeclaratorRest "
                "constructorDeclaratorRest constructorBody destructorDeclaratorRest destructorBody "
                "methodBody interfaceDeclaration interfaceBody interfaceMethodDeclaratorRest "
                "voidInterfaceMethodDeclaratorRest"),
         ast=['"name":"Meter.dtor"', '"destructor":true,"body":', '"name":"read"',
              '"name":"add"', '"name":"Meter","kind":"GenericFunctionDecl"'],
         output="R12D12"),
    dict(name="enum_values_and_labels", file="declarations/enums.dum",
         rules="classDeclaration enumDeclaration enumBody enumConstants enumConstant enumConstantName",
         ast=['"kind":"EnumDecl","constants":[]', '"key":"Running"', '"key":"Idle"',
              '"kind":"BinaryOpNode","op":"*"', '"kind":"IntegerLiteralNode","value":7',
              '"kind":"LabelNode","name":"Ready"', '"kind":"LabelNode","name":"Running"']),
    dict(name="nested_arrays", file="declarations/arrays.dum",
         rules=("variableDeclarators variableDeclarator variableDeclaratorId variableInitializer "
                "arrayInitializer type primitiveType"),
         ast=['"name":"int[][]"', '"kind":"ExprListNode"', '"kind":"ArrayRefNode"'],
         output="18"),
    dict(name="empty_array_initializers", rules="variableInitializer arrayInitializer",
         source="int[] none = {}; int[][] rows = {{}, {1,}, {},};",
         ast=['"items":[]', '"name":"rows"', '"kind":"IntegerLiteralNode","value":1']),
    dict(name="type_arguments_and_parameters", file="declarations/signatures.dum",
         rules=("type classOrInterfaceType functionType typeList primitiveType typeArguments "
                "typeArgument variableModifier formalParameters formalParameterDecls "
                "formalParameterDeclsRest"),
         ast=['"name":"Box","arguments":[]', '"name":"Pair[][]"', '"name":"float[]"',
              '"name":"Pair","arguments":[{"name":"string"},{"name":"Box"',
              '"name":"ClosureBase.v"', '"name":"ClosureBase.bifs"',
              '"name":"name","const":true', '"name":"value","local":true',
              '"name":"index","const":true,"local":true']),
    dict(name="closure_arity", file="declarations/closures.dum",
         rules=("closureDeclaration closureParameters functionType formalParameterDecls "
                "formalParameterDeclsRest methodBody"),
         ast=['"kind":"ClosureNode","class":"Closure.0"',
              '"kind":"ClosureNode","class":"Closure.1"', '"name":"ClosureBase.iii"'],
         output="42"),
    dict(name="literal_nodes", file="declarations/literals.dum",
         rules="literal type primitiveType globalVariableDeclaration",
         ast=['"kind":"IntegerLiteralNode","value":9', '"kind":"FloatLiteralNode","value":0.25',
              "\"kind\":\"StringLiteralNode\",\"value\":\"'Q'\"",
              r'"kind":"StringLiteralNode","value":"\"meter\""',
              '"kind":"BoolLiteralNode","value":true', '"kind":"BoolLiteralNode","value":false',
              '"kind":"NullLiteralNode"']),
    dict(name="generic_constructor_at_module_scope",
         rules="globalGenericMethodOrConstructorDecl genericMethodOrConstructorRest constructorBody",
         source="<T> Build(T arg) {}", ast=['"name":"Build"', '"typeParams":[{"name":"T"'],
         unsupported="Global generic constructors"),
    dict(name="invalid_base", rules="normalClassDeclaration type",
         source="class Child extends int {}", ast=['"name":"Child"'],
         unsupported="Primitive or array base class"),
    dict(name="nonconstant_enum", rules="enumConstant",
         source="enum Id { A = unknown }", ast=['"key":"A"', '"name":"unknown"'],
         unsupported="Non-constant enum initializer"),
    dict(name="enum_value_overflow", rules="enumConstants",
         source="enum Id { A = 2147483647, B }", ast=['"key":"B"'],
         unsupported="Enum value outside the integer range"),
]

# Run each spelling both as an operator and as an explicit method call.
for name, symbol in [
    ("add", "+"), ("sub", "-"), ("mul", "*"), ("div", "/"),
    ("and", "&&"), ("or", "||"), ("eq", "=="), ("ne", "!="),
    ("add_assign", "+="), ("sub_assign", "-="), ("mul_assign", "*="),
    ("div_assign", "/="), ("subscript", "[]"),
    ("bit_and", "&"), ("bit_or", "|"), ("bit_xor", "^"), ("bit_not", "~"),
    ("left_shift", "<<"), ("right_shift", ">>"),
    ("bit_and_assign", "&="), ("bit_or_assign", "|="), ("bit_xor_assign", "^="),
    ("left_shift_assign", "<<="), ("right_shift_assign", ">>="),
]:
    unary = symbol == "~"
    parameter = "" if unary else "int delta"
    operand = "1" if unary else "delta"
    expression = {"~": "~a", "[]": "a[7]"}.get(symbol, f"a {symbol} 7")
    explicit = f"a.operator{symbol}({'' if unary else '8'})"
    if name.endswith("_assign"):
        # Compound assignment is a statement. Observe the changed receiver.
        implicit_call = f'{expression}; printf("%d,", a.value);'
    else:
        implicit_call = f'printf("%d,", {expression});'
    CASES.append(dict(
        name="declare_operator_" + name,
        rules=("globalMethodDeclaration operatorMethodDeclaration operatorOp "
               "memberDeclaration methodDeclaratorRest"),
        source=f"""
            void printf(string format, int value);
            class Scalar {{
                int value;
                Scalar(int initial) {{ value = initial; }}
                int operator{symbol}({parameter}) {{
                    value += {operand};
                    return value;
                }}
            }}
            int main() {{
                Scalar a = new Scalar(10);
                {implicit_call}
                printf("%d", {explicit});
                delete a;
                return 0;
            }}
        """,
        ast=[f'"name":"operator{symbol}","kind":"GenericFunctionDecl","typeParams":[]',
             '"kind":"MemberRefNode"', '"kind":"FuncCallNode"'],
        output="11,12" if unary else "17,25",
    ))

# Check the failing production rather than accepting any nonzero exit code.
for name, rule, source, message in [
    ("empty_import", "qualifiedName", "import ;", "expected a module name"),
    ("dotted_import", "importDeclaration", "import a.b;", "expected ';' after import"),
    ("late_import", "compilationUnit", "; import a;", "imports must precede declarations"),
    ("global_modifier", "globalVariableDeclaration", "const int x;", "Expected a type name"),
    ("unnamed_class", "normalClassDeclaration", "class {}", "Expected a class or interface name"),
    ("empty_parameters", "typeParameters", "class A<> {}", "Expected a type parameter name"),
    ("missing_bound", "typeBound", "class A<T extends > {}", "Expected a type name"),
    ("trailing_base", "typeList", "class A implements B, {}", "Expected a type name"),
    ("enum_comma", "enumConstants", "enum E { A, }", "Expected an enum constant"),
    ("enum_initializer", "enumConstant", "enum E { A = }", "Expected an expression"),
    ("interface_field", "interfaceMethodOrFieldRest", "interface I { int n; }",
     "Expected '(' before parameters"),
    ("interface_method_body", "interfaceMethodDeclaratorRest", "interface I { int read() {} }",
     "Expected ';' after interface method"),
    ("interface_void_body", "voidInterfaceMethodDeclaratorRest", "interface I { void reset() {} }",
     "Expected ';' after interface method"),
    ("interface_generic_body", "interfaceGenericMethodDecl", "interface I { <T> T f(T t) {} }",
     "Expected ';' after interface method"),
    ("constructor_prototype", "constructorBody", "class C { C(); }", "expected '{'"),
    ("destructor_parameter", "destructorDeclaratorRest", "class C { ~C(int x) {} }",
     "A destructor takes no parameters"),
    ("destructor_prototype", "destructorBody", "class C { ~C(); }", "expected '{'"),
    ("operator_symbol", "operatorOp", "int operator%(int x);", "Expected an overloadable operator"),
    ("subscript_close", "operatorOp", "int operator[(int x);", "Expected ']' in operator[]"),
    ("missing_declarator", "variableDeclarators", "int a, ;", "Expected a variable name after ','"),
    ("array_hole", "arrayInitializer", "int[] a = {1,,2};", "Expected an expression"),
    ("type_argument", "typeArgument", "Box<> b;", "Expected a type name"),
    ("adjacent_angles", "typeArguments", "Box<Box<int>> b;", "Expected '>' after type arguments"),
    ("function_arrow", "functionType", "(int, int) int add;", "Expected '->' before the return type"),
    ("named_function_type", "functionType", "(int x) -> int f;", "Expected ')' after function parameter types"),
    ("parameter_name", "formalParameterDeclsRest", "void f(int);", "Expected a parameter name"),
    ("parameter_comma", "formalParameters", "void f(int n,);", "Expected a type name"),
    ("closure_body", "closureDeclaration", "() -> int f = () -> int { return 1;", "expected '}' to close block"),
]:
    CASES.append(dict(name="reject_" + name, rules=rule, source=source, error=message))
