"""Compilation units, declarations, types, parameters and literal grammar."""

CASES = [
    dict(name="async_method", rules="globalMethodDeclaration methodDeclaration",
         source="async Task<int> get(int x){return x;} async Task main(){await get(7);}",
         ast=['"async":true', '"kind":"AwaitNode"']),
    dict(name="contextual_async_names", rules="globalMethodDeclaration methodDeclaration",
         source="class async {} class await {} async f(){return new async();} "
                "void g(){ await a; int async = 2; int await = async; }",
         ast=['"name":"async"', '"name":"await"']),
    dict(name="async_generic", rules="globalGenericMethodOrConstructorDecl asyncTypeParameters "
         "genericMethodOrConstructorDecl methodDeclaration typeArguments",
         source='void printf(string fmt, int n); '
                'async <T,U> Task<T> choose(T left,U right){return left;} '
                'async Task main(){printf("%d",await choose(7,3));}',
         ast=['"name":"choose","kind":"GenericFunctionDecl","async":true,'
              '"typeParams":[{"name":"T","arguments":[]},{"name":"U","arguments":[]}]',
              '"kind":"AwaitNode"'], output="7"),
    dict(name="async_member", rules="modifiers genericMethodOrConstructorDecl asyncTypeParameters",
         source="class C { const async <T> Task<T> read(T x){return x;} } async Task main(){}",
         ast=['"name":"read","const":true,"kind":"GenericFunctionDecl","async":true,'
              '"typeParams":[{"name":"T"']),
    dict(name="async_interface", rules="interfaceMemberDecl interfaceMethodOrFieldDecl",
         source="interface I { async Task load(); }",
         ast=['"name":"load","kind":"GenericFunctionDecl","async":true'],
         unsupported="ASYNC_DECL: an async function requires a body"),
    dict(name="async_generic_interface", rules="interfaceGenericMethodDecl asyncTypeParameters",
         source="interface I { const async <T> Task<T> load(T x); }",
         ast=['"name":"load","const":true,"kind":"GenericFunctionDecl","async":true,'
              '"typeParams":[{"name":"T"'],
         unsupported="ASYNC_DECL: an async function requires a body"),
    dict(name="async_typed_closure", rules="closureDeclaration formalParameters typeArguments "
         "variableModifier methodBody",
         source="(int,float)->Task<int> task = async (const int x,local float y)->Task<int> "
                "{await delay(1); return x;};",
         ast=['"kind":"ClosureNode"', '"async":true', '"kind":"AwaitNode"',
              '"name":"x","const":true', '"name":"y","local":true',
              '"name":"Task","arguments":[{"name":"int"}]']),
    dict(name="async_void_closure", rules="closureDeclaration formalParameters methodBody",
         source="()->Task callback = async ()->Task {await nextFrame();};",
         ast=['"kind":"ClosureNode"', '"async":true', '"kind":"AwaitNode"',
              '"name":"Task","arguments":[]']),
    dict(name="compute_kernel", rules="globalStatement computeAttribute globalMethodDeclaration",
         source="@compute void copy(int[] a,int[] b,int i,int n){b[i]=a[i];}",
         ast=['"name":"copy","kind":"GenericFunctionDecl"', '"kind":"ArrayRefNode"'],
         unsupported="compute functions require --backend=spirv"),
    dict(name="compute_frames", rules="globalStatement computeAttribute globalMethodDeclaration",
         source="@computeFrames async Task step(int[] a,int[] b,int i,int n)"
                "{b[i]=a[i]; await nextFrame();}",
         ast=['"name":"step","kind":"GenericFunctionDecl","async":true', '"kind":"AwaitNode"'],
         unsupported="compute functions require --backend=spirv"),
    dict(name="attribute_on_variable", rules="computeAttribute globalVariableDeclaration",
         source='void printf(string fmt,int n); @compute int count=7; '
                'int main(){printf("%d",count); return 0;}',
         ast=['"name":"count","kind":"VarDecl"'], output="7"),
    dict(name="attribute_on_generic", rules="computeAttribute globalGenericMethodOrConstructorDecl",
         source="@compute <T> T identity(T x){return x;}",
         ast=['"name":"identity","kind":"GenericFunctionDecl","typeParams":[{"name":"T"']),
    dict(name="attribute_on_operator", rules="computeAttribute globalMethodDeclaration "
         "operatorMethodDeclaration", source="class A {} @compute int operator+(A a){return 1;}",
         ast=['"name":"operator+"'], unsupported="COMPUTE_LAYOUT"),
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
         source='void printf(string fmt,int n); int[] none={}; int[][] rows={{},{1,},{},}; '
                'void main(){printf("%d",rows[1][0]);delete none;delete rows;}',
         ast=['"items":[]', '"name":"rows"', '"kind":"IntegerLiteralNode","value":1'], output="1"),
    dict(name="global_arrays_without_main", rules="globalVariableDeclaration variableInitializer arrayInitializer",
         source="int[] none = {}; int[][] rows = {{}, {1,}, {},};",
         ast=['"items":[]', '"name":"rows"'], unsupported="global array initializer requires a main function"),
    dict(name="explicit_array_without_main", rules="globalVariableDeclaration variableInitializer arrayInitializer",
         source="int f(){return 1;} int[] values=new int[]{f()};",
         unsupported="global array initializer requires a main function"),
    dict(name="scalar_braces", rules="globalVariableDeclaration variableInitializer arrayInitializer",
         source="int x = {};",
         ast=['"name":"x","kind":"VarDecl"', '"type":{"name":"int"}',
              '"kind":"NewOpNode"', '"kind":"ExprListNode","listKind":0,"items":[]'],
         unsupported="1:6 array initializer requires an array type"),
    dict(name="separate_array_shapes", rules="variableDeclarators variableInitializer arrayInitializer",
         source='void printf(string f,int n); void main(){int[][] a={{1},{2}}, b={{11,22,33},{0,1,2}}; '
                'int[][] c={{10,20}}; printf("%d",a[1][0]+b[0][2]+b[1][1]+c[0][1]); '
                'delete a;delete b;delete c;}', output="56"),
    dict(name="array_field_constructors", rules="classBodyDeclaration fieldDeclaration constructorBody arrayInitializer",
         source="""
            void printf(string f,int n);
            class Base { int[] numbers = {3,7}; }
            class Child extends Base {
                int[] a = {numbers[1]}, b = new int[] {1,2,3};
                int[][] grid = {{1,2},{3,4}};
                Child(int a) { this.a[0] += a; grid[1][1] = 9; }
                ~Child() { delete grid; delete b; delete a; delete numbers; }
            }
            void main() {
                local Child first = new Child();
                local Child second = new Child(1);
                printf("%d", first.a[0] + second.a[0] + first.grid[1][1] + second.grid[1][1] + second.b[2]);
            }
         """, output="31"),
    dict(name="generic_array_field", rules="typeParameters fieldDeclaration arrayInitializer",
         source='void printf(string f,int n); class C<T> { T[] data={}; } '
                'void main(){ C<int> item=new C<int>(); item.data[0]=6;printf("%d",item.data[0]); '
                'delete item.data;delete item;}', output="6"),
    dict(name="array_item_conversions", rules="variableInitializer arrayInitializer type",
         source='void printf(string f,int n); class Base {} class B extends Base {} '
                'void main(){Base[] refs={null,new B()}; float[] values={2,3.5}; '
                'printf("%d",(int)(values[0]+values[1])); delete refs[1];delete refs;delete values;}', output="5"),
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
    dict(name="enum_explicit_reset", rules="enumConstant enumConstants",
         source='enum Id { A, B=3, C, D=2147483647, E=-4, F } '
                'void printf(string fmt,int n); int main(){printf("%d",(int)Id.F);return 0;}',
         ast=['"value":0', '"value":4', '"kind":"UnaryOpNode","op":"-"', '"value":-3'],
         output="-3"),
    dict(name="repeated_modifiers", rules="modifiers modifier variableModifier formalParameters",
         source="class C { const const int field; const int value(local const local const int p)"
                "{return p;} }",
         ast=['"name":"field","const":true', '"name":"value","const":true',
              '"name":"p","const":true,"local":true']),
    dict(name="gettype_exceptions", rules="constructorDeclaratorRest methodDeclaration",
         source="class GetType { GetType(){} int GetType(int n){return n;} } int GetType(){return 1;}",
         ast=['"name":"GetType","kind":"GenericFunctionDecl"', '"name":"n","kind":"VarDecl"']),
    dict(name="function_return_types", rules="functionType type",
         source="() -> int[] rows; () -> () -> void factory;",
         ast=['"name":"ClosureBase.cClosureBase.v"', '"type":{"name":"int[]","base":{"name":"int"}}']),
    dict(name="function_as_base", rules="functionType normalClassDeclaration",
         source="class Child extends () -> int {}",
         ast=['"base":{"name":"ClosureBase.i","arguments":[]}']),
    dict(name="generic_operators", rules="genericMethodOrConstructorDecl "
         "genericMethodOrConstructorRest operatorMethodDeclaration operatorOp",
         source="class C { <T> T operator+(T x){return x;} } <T> T operator-(C c,T x){return x;}",
         ast=[f'"name":"operator{op}","kind":"GenericFunctionDecl","typeParams":[{{"name":"T"'
              for op in "+-"]),
    dict(name="unary_sign_and_spaced_index", rules="operatorMethodDeclaration operatorOp",
         source='void printf(string fmt,int x); class C { int operator-(){return 2;} '
                'int operator+(){return 3;} int operator [ ](int i){return i+1;} } '
                'int main(){C c=new C(); printf("%d",-c); printf("%d",+c); '
                'printf("%d",c[4]); delete c; return 0;}',
         ast=['"name":"operator-"', '"name":"operator+"', '"name":"operator[]"'], output="235"),
]

# Each input must build an AST before the normal compiler rejects it.
for name, rule, source, message in [
    ("compute_prototype", "computeAttribute", "@compute void f();", "COMPUTE_LAYOUT"),
    ("frames_sync", "computeAttribute", "@computeFrames void f(int[] a,int[] b,int i,int n){}",
     "COMPUTE_LAYOUT"),
    ("async_prototype", "globalMethodDeclaration", "async Task f();",
     "ASYNC_DECL: an async function requires a body"),
    ("async_return", "globalMethodDeclaration", "async int f(){return 1;} async Task main(){}",
     "ASYNC_DECL: expected Task or Task<T>"),
    ("task_void", "typeArguments", "async Task<void> f(){} async Task main(){}", "ASYNC_TYPE"),
    ("task_nested", "typeArguments", "async Task<Task<int> > f(){return 1;} async Task main(){}",
     "ASYNC_TYPE"),
    ("closure_result_arity", "closureDeclaration",
     "void f(){()->Task<int,float> task=async ()->Task<int,float>{return 1;};} async Task main(){}",
     "ASYNC_TYPE"),
    ("array_base", "normalClassDeclaration", "class Child extends int[] {}",
     "Primitive or array base class"),
    ("primitive_interface", "normalClassDeclaration", "class C implements int {}",
     "Primitive or array interface"),
    ("array_interface", "normalInterfaceDeclaration", "interface I extends int[] {}",
     "Primitive or array interface"),
    ("ctor_owner", "constructorDeclaratorRest", "class C { Other(){} }",
     "Constructor or destructor name differs from its class"),
    ("dtor_owner", "destructorDeclaratorRest", "class C { ~Other(){} }",
     "Constructor or destructor name differs from its class"),
    ("enum_reference", "enumConstant", "enum E { A=1, B=A }", "Non-constant enum initializer"),
    ("enum_div_zero", "enumConstant", "enum E { A=1/0 }", "Non-constant enum initializer"),
    ("enum_add_overflow", "enumConstant", "enum E { A=2147483647+1 }",
     "Non-constant enum initializer"),
    ("operator_prototype", "operatorMethodDeclaration", "class C { int operator+(int x); }",
     "operator requires a body"),
    ("operator_arity", "operatorMethodDeclaration", "class C { int operator~(int x){return x;} }",
     "invalid operator arity"),
    ("operator_global_index", "operatorMethodDeclaration", "int operator[](int a,int i){return a;}",
     "operator[] must be a member"),
    ("operator_primitive", "operatorMethodDeclaration", "int operator+(int x,int y){return x+y;}",
     "operator requires a class operand"),
]:
    CASES.append(dict(name="unsupported_" + name, rules=rule, source=source, unsupported=message))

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
    ("unresolved_import", "importDeclaration", "import noSuchModule;",
     "cannot find import 'noSuchModule.dum'"),
    ("missing_attribute", "computeAttribute", "@ void f(){}", "expected compute attribute"),
    ("unknown_attribute", "computeAttribute", "@Compute void f(){}", "unknown attribute"),
    ("multiple_attributes", "computeAttribute", "@compute @compute void f(){}", "Expected a type name"),
    ("attribute_on_class", "computeAttribute", "@compute class A{}", "Expected a type name"),
    ("attribute_on_method", "computeAttribute", "class C { @compute void f(){} }", "Expected a type name"),
    ("async_bound", "asyncTypeParameters", "async <T extends X> Task<T> get(T x){return x;}",
     "Expected '>' after type arguments"),
    ("async_operator", "operatorMethodDeclaration", "async Task operator+(int n){}",
     "Expected ';' after variables"),
    ("async_closure_return", "closureDeclaration", "()->int f=async ()->int{return 1;};",
     "ASYNC_DECL: an async closure returns Task"),
    ("async_closure_array", "closureDeclaration", "()->Task[] f=async ()->Task[]{return null;};",
     "ASYNC_DECL: an async closure returns Task"),
    ("nested_sync_closure", "closureDeclaration",
     "async Task main(){()->int f=()->int{return await get();};}", "ASYNC_CONTEXT"),
    ("global_modifier", "globalVariableDeclaration", "const int x;", "Expected a type name"),
    ("global_local", "globalVariableDeclaration", "local int x;", "Expected a type name"),
    ("field_local", "fieldDeclaration", "class C { local int x; }", "Expected a type name"),
    ("modifier_no_member", "modifiers", "class C { const ; }", "Expected a type name"),
    ("generic_field", "fieldDeclaration", "class C { <T> T x; }", "Expected '(' before parameters"),
    ("unnamed_class", "normalClassDeclaration", "class {}", "Expected a class or interface name"),
    ("empty_parameters", "typeParameters", "class A<> {}", "Expected a type parameter name"),
    ("missing_bound", "typeBound", "class A<T extends > {}", "Expected a type name"),
    ("multiple_bounds", "typeBound", "class A<T extends X & Y> {}", "Expected '>' after type parameters"),
    ("two_base_classes", "normalClassDeclaration", "class C extends X, Y {}", "Expected '{' before members"),
    ("interface_implements", "normalInterfaceDeclaration", "interface I implements J {}",
     "Expected '{' before members"),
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
    ("interface_operator", "interfaceMemberDecl", "interface I { int operator+(int n); }",
     "Expected a declaration name"),
    ("interface_constructor", "interfaceMemberDecl", "interface I { I(); }", "Expected a declaration name"),
    ("interface_destructor", "interfaceMemberDecl", "interface I { ~I(); }", "Expected a type name"),
    ("interface_gettype", "interfaceMemberDecl", "interface I { type GetType(); }",
     "GetType() is a built-in instance method"),
    ("class_gettype", "memberDeclaration", "class C { type GetType(); }",
     "GetType() is a built-in instance method"),
    ("generic_destructor", "memberDecl", "class C { <T> ~C(){} }", "Expected a type name"),
    ("global_constructor", "globalStatement", "Build(int n){}", "Expected a declaration name"),
    ("constructor_prototype", "constructorBody", "class C { C(); }", "expected '{'"),
    ("destructor_parameter", "destructorDeclaratorRest", "class C { ~C(int x) {} }",
     "A destructor takes no parameters"),
    ("destructor_prototype", "destructorBody", "class C { ~C(); }", "expected '{'"),
    ("operator_symbol", "operatorOp", "int operator%(int x);", "Expected an overloadable operator"),
    ("operator_remainder_assign", "operatorOp", "int operator%=(int x);", "Expected an overloadable operator"),
    ("operator_not", "operatorOp", "int operator!(int x);", "Expected an overloadable operator"),
    ("subscript_close", "operatorOp", "int operator[(int x);", "Expected ']' in operator[]"),
    ("missing_declarator", "variableDeclarators", "int a, ;", "Expected a variable name after ','"),
    ("array_hole", "arrayInitializer", "int[] a = {1,,2};", "Expected an expression"),
    ("array_dimension", "type", "int[4] a;", "Expected a declaration name"),
    ("array_on_name", "variableDeclaratorId", "int a[];", "Expected ';' after variables"),
    ("primitive_arguments", "primitiveType", "int<int> a;", "Expected a declaration name"),
    ("type_argument", "typeArgument", "Box<> b;", "Expected a type name"),
    ("adjacent_angles", "typeArguments", "Box<Box<int>> b;", "Expected '>' after type arguments"),
    ("function_arrow", "functionType", "(int, int) int add;", "Expected '->' before the return type"),
    ("grouped_type", "functionType", "(() -> int)[] a;", "Expected '->' before the return type"),
    ("named_function_type", "functionType", "(int x) -> int f;", "Expected ')' after function parameter types"),
    ("parameter_name", "formalParameterDeclsRest", "void f(int);", "Expected a parameter name"),
    ("parameter_default", "formalParameters", "void f(int x=1){}", "Expected ')' after parameters"),
    ("parameter_ellipsis", "formalParameters", "void f(...);", "Expected a type name"),
    ("parameter_comma", "formalParameters", "void f(int n,);", "Expected a type name"),
    ("closure_body", "closureDeclaration", "() -> int f = () -> int { return 1;", "expected '}' to close block"),
]:
    CASES.append(dict(name="reject_" + name, rules=rule, source=source, error=message))

# Suffixes select a spelling, but do not introduce wider machine types.
CASES.extend([
    dict(name="non_decimal_bit_pattern", rules="literal",
         source='void printf(string s,int n);void main(){printf("%d",0xffffffffL);}', output="-1"),
    dict(name="float_suffix_precision", rules="literal",
         source='void printf(string s,float n);void main(){printf("%f",16777217d);}',
         output="16777216.000000"),
    dict(name="decimal_too_large", rules="literal", source="int n=2147483648L;",
         error="Integer literal is out of range"),
    dict(name="non_decimal_too_large", rules="literal", source="int n=0x100000000;",
         error="Integer literal is out of range"),
    dict(name="float_too_large", rules="literal", source="float n=1e39D;",
         error="Floating-point literal is out of range"),
    dict(name="octal_utf8", rules="literal",
         source=r'void printf(string s); void main(){printf("\303\251");}', output="é"),
    dict(name="octal_invalid_utf8", rules="literal", source=r"void main(){string a='\377';}",
         unsupported="invalid UTF-8 or embedded NUL"),
    dict(name="octal_nul", rules="literal", source=r'void main(){string a="\0";}',
         unsupported="invalid UTF-8 or embedded NUL"),
])

# These declarations all parse. A compile must reject them before writing a VM.
for name, source in [
    ("global", "bool x={true}; void main(){}"),
    ("class", "class Item {} Item x={}; void main(){}"),
    ("field", "class C {int x={};} void main(){}"),
    ("local", "void main(){int a=0,x={1};}"),
    ("for", "void main(){for(int x={}; x<1; x++);}"),
    ("generic", "<T> T f(T a){T x={a};return x;} void main(){f(1);}"),
    ("generic_field", "class C<T> {T x={};} void main(){C<int> c=new C<int>();}"),
]:
    CASES.append(dict(name="non_array_braces_" + name, rules="variableInitializer arrayInitializer",
                      source=source, unsupported="array initializer requires an array type"))

for name, source, error in [
    ("too_deep", "int[] x={{1}}; void main(){}", "array initializer rank"),
    ("too_shallow", "void main(){int[][] x={1};}", "array initializer rank"),
    ("mixed_depth", "void main(){int[][] x={{1},2};}", "array initializer rank"),
    ("field_rank", "class C {int[] a={{1}};} void main(){}", "array initializer rank"),
    ("explicit_rank", "void main(){int[] a=new int[]{{1}};}", "array initializer rank"),
    ("string_in_int", 'void main(){int[] a={"x"};}', "array initializer element requires int, got string"),
    ("int_in_string", 'void main(){string[][] a=new string[][]{{1}};}', "array initializer element requires string, got int"),
    ("scalar_target", "void main(){int n=new int[]{2};}", "타입 오류"),
    ("wrong_element_type", "void main(){int[] n=new float[]{1.0};}", "타입 오류"),
    ("wrong_dimensions", "void main(){int[] n=new int[][]{{1}};}", "타입 오류"),
]:
    CASES.append(dict(name="array_initializer_" + name, rules="variableInitializer arrayInitializer",
                      source=source, unsupported=error))
