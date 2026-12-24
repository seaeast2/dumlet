"""Statement and expression productions in GRAMMAR.md."""


def operators(spellings):
    return [f'"op":"{op}"' for op in spellings.split()]


CASES = [
    dict(name="await_precedence", rules="unaryExpression awaitExpression",
         source="async Task main(){Task<int> a = f(); int n = await a + 1; await a;}",
         ast=['"kind":"AwaitNode"', '"op":"+"']),
    dict(name="async_body", file="expressions/async_body.dum",
         rules="awaitExpression castExpression forControl forInit forUpdate unaryExpression",
         ast=["ClosureNode", "AwaitNode", "CastNode", "ForNode"], output="29,30,"),
    dict(name="named_cast_await", rules="unaryExpressionNotPlusMinus awaitExpression castExpression",
         source="async Task main(){ (T)await service.read(2)[1]; }",
         ast=["CastNode", "AwaitNode", "MemberRefNode", "FuncCallNode", "ArrayRefNode"]),
    dict(name="sync_await_identifier", rules="localVariableDeclaration primary identifierSuffix",
         source="void f(){ await(x); await y; }",
         ast=['"kind":"VariableNode","name":"await"', '"name":"y","kind":"VarDecl"',
              '"type":{"name":"await","arguments":[]}']),
    dict(name="await_member", rules="selector identifierSuffix",
         source='void printf(string f,int n); class Named { int await(){return 7;} } '
                'async Task main(){ Named n=new Named(); printf("%d",n.await()); delete n; }',
         ast=['"kind":"MemberRefNode","name":"await"'], output="7"),
    dict(name="sync_closure_await", rules="awaitExpression",
         source="async Task main(){ ()->void f = ()->void { await nextFrame(); }; }",
         error="ASYNC_CONTEXT"),
    dict(name="await_missing_operand", rules="awaitExpression",
         source="async Task main(){ await; }", error="Expected an expression"),
    dict(name="await_requires_task", rules="awaitExpression",
         source="async Task main(){ await 123; }", ast=["AwaitNode"],
         unsupported="ASYNC_TYPE: await requires a Task"),
    dict(name="sync_await_call", rules="unaryExpression", source="void f(){ await foo(); }",
         error="ASYNC_CONTEXT"),
    dict(name="control_flow", file="expressions/control.dum",
         rules="block blockStatement localVariableDeclarationStatement localVariableDeclaration "
               "variableModifiers statement parExpression forControl forInit forUpdate "
               "expressionList statementExpression",
         ast=["BlockNode", "VarDecl", "IfNode", "ForNode", "WhileNode", "DoWhileNode",
              "BreakNode", "ContinueNode", "ReturnNode", "ExprListNode", "ExprStmtNode"],
         # The else belongs to the inner if. Continue runs both for updates.
         output="7,13,18,29,3,3,"),
    dict(name="local_modifiers", rules="variableModifiers localVariableDeclaration",
         source="void f(){ local const Item first, second; const local Item third; "
                "const int n = 7; }",
         ast=['"name":"first","const":true,"local":true',
              '"name":"second","const":true,"local":true',
              '"name":"third","const":true,"local":true',
              '"name":"n","const":true', '"kind":"IntegerLiteralNode","value":7']),
    dict(name="switch_fallthrough", file="expressions/switch.dum",
         rules="statement switchBlockStatementGroups switchBlockStatementGroup switchLabel "
               "constantExpression",
         ast=['"cases":[]', "CaseNode", "LabelNode", '"default":', '"op":"+"'],
         # Two consecutive labels, a default in the middle, and an empty final group.
         output="4,11,4,1,0,"),
    dict(name="named_case", rules="switchLabel",
         source="enum State { Ready, Busy } void f(State s){ switch (s){ case Ready: break; "
                "case Busy: default: return; } }",
         ast=['"kind":"LabelNode","name":"Ready"', '"kind":"LabelNode","name":"Busy"']),
    dict(name="switch_expression", file="expressions/switch_expression.dum",
         rules="switchBlockStatementGroup switchLabel constantExpression",
         ast=["LabelNode", "FuncCallNode"],
         # Evaluate the selected value once, skip default, stop matching at 2.
         output="2129"),
    dict(name="statement_label", rules="statement",
         source='void printf(string f,int n); int main(){ here: if(true) printf("%d",3); return 0; }',
         ast=['"kind":"LabelNode","name":"here"', "IfNode"], output="3"),
    dict(name="enhanced_for", rules="forControl enhancedForControl variableModifiers",
         source="void f(){ for (local const Item item : entries) visit(item); }",
         ast=["ForNode", '"iterable":', '"name":"entries"'], unsupported="enhanced for"),
    dict(name="updates", file="expressions/updates.dum",
         rules="assignmentStatement assignmentOperator expression unaryExpressionNotPlusMinus postfixExpression",
         ast=["AssignNode", "OpAssignNode", "SuffixOpNode", "ArrayRefNode",
              *operators("= += -= *= /= %= <<= >>= &= |= ^= ++ --")],
         # Every intermediate value is visible, including both postfix results.
         output="18,23,20,60,15,3,24,12,8,11,12,12,13,12,1,10,8,"),
    dict(name="precedence", file="expressions/precedence.dum",
         rules="expression conditionalExpression conditionalOrExpression logicOrOp "
               "conditionalAndExpression logicAndOp inclusiveOrExpression bitOrOp "
               "exclusiveOrExpression bitXorOp andExpression bitAndOp equalityExpression "
               "equalityOp relationalExpression relationalOp shiftExpression shiftOp "
               "additiveExpression additiveOp multiplicativeExpression multiplicativeOp "
               "unaryExpression unaryExpressionNotPlusMinus castExpression primary parExpression",
         ast=["CondExprNode", "UnaryOpNode", "CastNode", "BinaryOpNode",
              *operators("|| && | ^ & == != <= >= < > << >> + - * / % ~ !")],
         output="14,12,2,1,4,11,1,2,3,9,2,1,-3,-3,3,4,4,20,1,-1,5,20,-1,0,"),
    dict(name="closures_as_values", file="expressions/closures.dum",
         rules="expression primary identifierSuffix arguments expressionList",
         ast=["ClosureNode", "FuncCallNode", '"name":"combine"'], output="27,6,"),
    dict(name="reflection", rules="isExpression typeOfExpression",
         source='void printf(string f, string v); class A {} int main(){ A x = new A(); '
                'type actual = x.GetType(); '
                'if (x is A && actual == typeof(A)) printf("%s", actual.Name); delete x; return 0; }',
         ast=["IsNode", "TypeOfNode", '"name":"A"', '"name":"type"'], output="A"),
    dict(name="selectors_and_delete", file="expressions/objects.dum",
         rules="statement primary identifierSuffix creator createdName classCreatorRest "
               "destroyer selector arguments",
         ast=["MemberRefNode", "NewOpNode", "DeleteOpNode", "FuncCallNode", "ArrayRefNode"],
         output="V14D9D5"),
    dict(name="array_creation", file="expressions/arrays.dum",
         rules="creator createdName arrayCreatorRest primary identifierSuffix selector destroyer",
         ast=["NewOpNode", "ArrayRefNode", '"name":"int[][]"', '"length":', '"init":'],
         output="3,1,6,4,"),
    dict(name="array_signature_overloads", rules="primary arguments identifierSuffix selector",
         source="""
            void printf(string fmt, int value);
            class i1 {}
            int pick(i1 item) { return 1; }
            int pick(int item) { return item; }
            int pick(int[] row) { return row[0]; }
            int pick(float[] row) { return (int)row[0]; }
            int pick(int[][] grid) { return 7; }
            int main() {
                i1 tag = new i1();
                int[] row = {5};
                float[] floats = {6.0f};
                int[][] grid = {{8}};
                printf("%d", pick(tag));
                printf("%d", pick(2));
                printf("%d", pick(row));
                printf("%d", pick(floats));
                printf("%d", pick(grid));
                delete row; delete floats; delete grid; delete tag;
                return 0;
            }
         """, ast=["ArrayRefNode", "FuncCallNode", "CastNode"], output="12567"),
    dict(name="array_signature_return_method", rules="creator arrayCreatorRest primary selector arguments",
         source='void printf(string fmt,int v); int[] make(){return new int[]{5,7};} '
                'class Reader { int read(int[] a){return a[1];} } '
                'int main(){Reader r=new Reader(); int[] a=make(); printf("%d",r.read(a)); '
                'delete a; delete r; return 0;}',
         ast=["NewOpNode", "MemberRefNode", "ArrayRefNode"], output="7"),
    dict(name="array_signature_closure_returns", rules="expression creator arrayCreatorRest arguments",
         source="""
            () -> int[] rows;
            () -> () -> void factory;
            void printf(string fmt, int v);
            int main() {
                rows = () -> int[] { return new int[]{9}; };
                () -> float[] other = () -> float[] { return new float[]{2.0f}; };
                int[] a = rows();
                float[] b = other();
                printf("%d", a[0]); printf("%d", (int)b[0]);
                delete a; delete b;
                return 0;
            }
         """, ast=["ClosureNode", '"name":"int[]"', '"name":"float[]"'], output="92"),
    dict(name="array_signature_closure_arguments", rules="expression arguments identifierSuffix",
         source='void printf(string fmt,int v); int main(){ '
                '(int[])->int read=(int[] a)->int{return a[0];}; '
                '(float[])->int peek=(float[] a)->int{return (int)a[0];}; '
                'int[] x={1}; float[] y={2.0f}; printf("%d",read(x)); printf("%d",peek(y)); '
                'delete x; delete y; return 0;}',
         ast=["ClosureNode", "FuncCallNode", "ArrayRefNode"], output="12"),
    dict(name="array_signature_specialization", rules="primary arguments selector identifierSuffix",
         source='void printf(string fmt,int v); class Box<T>{T value;} '
                '<T> T identity(T x){return x;} int main(){ '
                'int[] a={5}; Box<int[]> box=new Box<int[]>(); box.value=identity<int[]>(a); '
                'printf("%d",box.value[0]); delete a; delete box; return 0;}',
         ast=["MemberRefNode", "ArrayRefNode", '"typeArguments":'], output="5"),
    dict(name="chained_selectors", rules="primary selector destroyer identifierSuffix arguments postfixExpression",
         source="class C { C self(){ return this; } void f(){ this.self().row[0].run(); "
                "new C().self().row[1]--; delete owner.get().row[k]; } }",
         ast=['"name":"this"', '"name":"self"', '"name":"run"', "MemberRefNode",
              "ArrayRefNode", "DeleteOpNode", "SuffixOpNode"]),
    dict(name="explicit_type_arguments", rules="primary identifierSuffix selector arguments",
         source="void f(){ identity<int>(1); holder.get().map<int, T>(x, y); "
                "identity<T>; holder.field<T>; }",
         ast=['"typeArguments":', "MemberRefNode", "FuncCallNode"],
         unsupported="Explicit type arguments"),
    dict(name="index_this", rules="primary selector",
         source="class C { int at(int i){ return this[i]; } }",
         ast=["ArrayRefNode", '"name":"this"'], unsupported="Indexing 'this'"),
    dict(name="ternary_branches", rules="expression conditionalExpression",
         source="void f(){ a ? b ? c : d : e; a ? (int)(b+c) : (int)f; }",
         ast=["CondExprNode", "CastNode", '"op":"+"']),
    dict(name="ternary_closures", rules="expression conditionalExpression parExpression",
         source="void f(){ ()->int g = ok ? ()->int {return 1;} : (()->int {return 2;}); }",
         ast=["CondExprNode", "ClosureNode"]),
    dict(name="conditional_assignment_lhs", rules="assignmentStatement conditionalExpression",
         source="void f(){ a ? b : c = d; }", ast=["AssignNode", "CondExprNode"]),
    dict(name="non_writable_assignment", rules="assignmentStatement",
         source="int main(){ int a = 0; (a + 1) = 7; return a; }",
         ast=["AssignNode", "BinaryOpNode"], unsupported="대입문의 왼쪽이 값을 담을 수 없는 형식"),
    dict(name="type_or_comparison", rules="localVariableDeclaration relationalExpression",
         source="void f(){ a < b > c; x = a < b > c; }",
         ast=['"name":"c","kind":"VarDecl"', '"name":"a","arguments":[{"name":"b"',
              *operators("< >")]),
    dict(name="generic_or_comparison", rules="primary identifierSuffix arguments",
         source="void f(){ x = a < b > (c); }",
         ast=["FuncCallNode", '"typeArguments":']),
    dict(name="cast_forms", rules="castExpression unaryExpression",
         source="void f(){ (T[])-x; (Box<int>)+x; ((int)->float)-x; (T)~x; }",
         ast=["CastNode", '"name":"T[]"', '"name":"Box"', "ClosureBase.", *operators("- + ~")]),
    dict(name="cast_not_indirect_call", rules="castExpression parExpression",
         source="void f(){ (callee)(x); }",
         ast=["CastNode", '"name":"callee","arguments":[]', '"kind":"VariableNode","name":"x"']),
    dict(name="minimum_integer", rules="unaryExpression",
         source="void f(){ -2_147_483_648L; }",
         ast=['"kind":"IntegerLiteralNode","value":-2147483648']),
    dict(name="operator_index_call", rules="selector arguments",
         source='class Mask { int bits; int operator[](int i){return bits >> i;} } '
                'void printf(string f,int n); int main(){local Mask m=new Mask(); '
                'm.bits=12; printf("%d",m.operator[](2)); return 0;}',
         ast=["MemberRefNode", "FuncCallNode"], output="3"),
    dict(name="index_after_creation", rules="parExpression creator arrayCreatorRest selector",
         source="void f(){ (new int[2])[0]; new int[2][3]; }",
         ast=['"kind":"ArrayRefNode","base":', '"base":{"name":"int[', '"length":']),
    dict(name="is_before_equality", rules="isExpression equalityExpression",
         source='void printf(string f,int n); class A {} int main(){ A x = new A(); '
                'if (x is A == true) printf("%d",1); delete x; return 0; }',
         ast=["IsNode", '"op":"=="'], output="1"),
    dict(name="is_primitive", rules="isExpression",
         source="int main(){ object x = null; return x is int ? 1 : 0; }",
         ast=["IsNode"], unsupported="is requires a reference type on the right"),
    dict(name="is_array_or_object", rules="isExpression",
         source='void printf(string f,int v); int main(){ int[] a = new int[1]; object ref = a; '
                'if(ref is object && ref is int[] && !(null is int[])) printf("%d",1); '
                'delete a; return 0; }',
         ast=["IsNode", "NullLiteralNode"], output="1"),
    dict(name="typeof_primitives", rules="typeOfExpression selector",
         source='void printf(string f,string v); int main(){ printf("%s",typeof(int).Name); '
                'printf("%s",typeof(string).Name); return 0; }',
         ast=["TypeOfNode", "MemberRefNode"], output="intstring"),
    dict(name="typeof_reflection", rules="typeOfExpression",
         source="int main(){ type t = typeof(type); return 0; }",
         ast=["TypeOfNode"], unsupported="unsupported reflection type type"),
]


for jump in ("break", "continue"):
    CASES.append(dict(name=f"labeled_{jump}", rules="statement",
                      source=f"void f(){{ outer: for (;;) {{ {jump} outer; }} }}",
                      ast=['"kind":"LabelNode","name":"outer"', '"label":"outer"'],
                      unsupported="labeled break or continue"))


# The grammar permits all eight subsets of the optional classic for clauses.
for flags in range(8):
    clauses = [clause if flags & (1 << i) else ""
               for i, clause in enumerate(("start()", "more()", "step()"))]
    CASES.append(dict(name=f"for_clauses_{flags:03b}", rules="statement forControl",
                      source="void f(){ for (" + ";".join(clauses) + ") ; }",
                      ast=["ForNode", *(f'"name":"{s[:-2]}"' for s in clauses if s)]))


# Each rejected input must fail for the intended reason, not just any syntax error.
for name, rule, body, diagnostic in [
    ("if_local_requires_block", "statement", "if(true) int x = 1;", "Expected an expression"),
    ("label_local_requires_block", "statement", "outer: int x = 1;", "Expected an expression"),
    ("assignment_condition", "parExpression", "if(x = 1);", "expected ')' after condition"),
    ("assignment_ternary", "conditionalExpression", "a ? b = c : d;", "Expected ':' after the true branch"),
    ("statement_comma", "statementExpression", "a, b;", "expected ';' after expression"),
    ("case_assignment", "switchLabel", "switch(x){case y = 1: ;}", "expected ':' after switch label"),
    ("consecutive_defaults", "switchLabel", "switch(x){default: default: ;}", "duplicate default label"),
    ("for_condition_assignment", "forControl", "for(;x = 1;);", "expected ';' after for condition"),
    ("enhanced_for_many", "enhancedForControl", "for(T x,y:data);", "expected ';' after for initializer"),
    ("ungrouped_else_closure", "conditionalExpression", "ok ? f : ()->int {return 0;};", "Expected an expression"),
    ("postfix_selector", "postfixExpression", "obj.a--.x;", "expected ';' after expression"),
    ("minimum_grouped", "unaryExpression", "-(2147483648);", "Integer literal is out of range"),
    ("operator_without_arguments", "selector", "a.operator&;", "Expected '(' before arguments"),
    ("delete_function", "destroyer", "delete make();", "expected ';' after delete"),
    ("delete_group", "destroyer", "delete (x);", "Expected an identifier after 'delete'"),
    ("missing_block_end", "block", "if (true) {", "expected '}' to close block"),
    ("missing_local_semicolon", "localVariableDeclarationStatement", "int i = 1",
     "expected ';' after local declaration"),
    ("missing_if_parens", "parExpression", "if true ;", "expected '(' before condition"),
    ("missing_while_close", "parExpression", "while (true ;", "expected ')' after condition"),
    ("missing_do_condition", "statement", "do {} ;", "expected 'while' after do body"),
    ("missing_do_semicolon", "statement", "do {} while (false)", "expected ';' after do-while"),
    ("missing_jump_semicolon", "statement", "break exit", "expected ';' after jump"),
    ("missing_case_colon", "switchLabel", "switch(x){case 1 break;}", "expected ':' after switch label"),
    ("duplicate_default", "switchLabel", "switch(x){default: ; default: break;}",
     "duplicate default label in switch"),
    ("unlabeled_switch", "switchBlockStatementGroup", "switch(x){return;}", "expected 'case' or 'default'"),
    ("for_assignment_init", "forInit", "for(i = 0; ; ) ;", "expected ';' after for initializer"),
    ("for_assignment_update", "forUpdate", "for(; ; i = 0) ;", "expected ')' after for clauses"),
    ("for_missing_condition_end", "forControl", "for(; true) ;", "expected ';' after for condition"),
    ("enhanced_for_extra", "enhancedForControl", "for(T x : data, more) ;", "expected ')' after iterable"),
    ("chained_assignment", "assignmentStatement", "a = b = c;", "expected ';' after expression"),
    ("assignment_return", "expression", "return x = 2;", "expected ';' after return"),
    ("assignment_argument", "arguments", "f(x = 1);", "Expected ')' after arguments"),
    ("bad_ternary", "conditionalExpression", "a ? b;", "Expected ':' after the true branch"),
    ("double_is", "isExpression", "a is B is C;",
     "expected ';' after expression"),
    ("prefix_increment", "unaryExpression", "++x;", "Expected an expression"),
    ("prefix_decrement", "unaryExpression", "--x;", "Expected an expression"),
    ("double_postfix", "unaryExpressionNotPlusMinus", "x++--;", "expected ';' after expression"),
    ("grouping", "parExpression", "(a+b;", "Expected ')' after grouped expression"),
    ("cast_operand", "castExpression", "(int)(a+b;", "Expected ')' after grouped expression"),
    ("double_call", "identifierSuffix", "f()();", "expected ';' after expression"),
    ("call_subscript", "identifierSuffix", "values[i]();", "expected ';' after expression"),
    ("trailing_argument", "expressionList", "f(x,);", "Expected an expression"),
    ("missing_member", "selector", "f().;", "Expected a member name after '.'"),
    ("empty_index", "selector", "a[];", "Expected an expression"),
    ("missing_index_close", "selector", "a[b;", "Expected ']' after array index"),
    ("unconstructed", "creator", "new Item;", "Expected constructor arguments or array dimensions"),
    ("unsized_array", "arrayCreatorRest", "new int[];", "Expected '{' before array elements"),
    ("mixed_dimensions", "arrayCreatorRest", "new int[1][];", "Expected an expression"),
    ("mixed_dimensions_reverse", "arrayCreatorRest", "new int[][1];", "Expected ']' in array creation"),
    ("delete_this", "destroyer", "delete this.member;", "Expected an identifier after 'delete'"),
    ("delete_creation", "destroyer", "delete new T();", "Expected an identifier after 'delete'"),
    ("missing_delete_semicolon", "statement", "delete a[0]", "expected ';' after delete"),
]:
    CASES.append(dict(name=name, rules=rule, source="void f(){ " + body + " }", error=diagnostic))
