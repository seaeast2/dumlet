"""Statement and expression productions in docs/2026-12-12_Dumlet_문법_completed.md."""


def operators(spellings):
    return [f'"op":"{op}"' for op in spellings.split()]


CASES = [
    dict(name="await_precedence", rules="unaryExpression",
         source="async Task main(){Task<int> a = f(); int n = await a + 1; await a;}",
         ast=['"kind":"AwaitNode"', '"op":"+"']),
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
    dict(name="enhanced_for", rules="forControl enhancedForControl variableModifiers",
         source="void f(){ for (local const Item item : entries) visit(item); }",
         ast=["ForNode", '"iterable":', '"name":"entries"'], unsupported="enhanced for"),
    dict(name="updates", file="expressions/updates.dum",
         rules="assignmentStatement assignmentOperator expression unaryExpressionNotPlusMinus",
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
    dict(name="chained_selectors", rules="primary selector destroyer identifierSuffix arguments",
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
