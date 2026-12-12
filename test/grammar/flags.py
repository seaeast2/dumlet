"""Enum constant folding, flag types and explicit conversion boundaries."""


CASES = [
    dict(name="permissions", file="flags/permissions.dum",
         rules="enumConstant bitOrOp bitAndOp bitXorOp unaryExpressionNotPlusMinus "
               "shiftOp assignmentOperator castExpression",
         ast=['"key":"NextSign"', '"value":-2147483647', '"kind":"CastNode"',
              *(f'"op":"{op}"' for op in "& | ^ ~ << >> &= |= ^=".split())],
         output="3,4,-5,-4,-2147483647,-2,-1,3,2,4,-4,7,5,4,6,1,3,9,8,"),
    dict(name="overloaded_mask", file="flags/mask.dum",
         rules="operatorMethodDeclaration operatorOp bitOrOp bitAndOp assignmentOperator",
         ast=['"name":"operator&"', '"name":"operator|"', '"name":"operator^="'],
         output="2,7,1,0,"),
    dict(name="global_operator_results", file="flags/globals.dum",
         rules="globalVariableDeclaration variableInitializer operatorMethodDeclaration "
               "additiveOp bitOrOp shiftOp",
         output="2,10,12,2,8"),
    dict(name="object_arithmetic_without_operator",
         rules="additiveExpression additiveOp",
         source="class Plain {} int main() { Plain a = new Plain(); a + a; return 0; }",
         unsupported="no matching operator: operator+"),
]


for name, expr in [
    ("negative_left_count", "1 << -1"),
    ("negative_right_count", "1 >> -1"),
    ("large_left_count", "1 << 32"),
    ("large_right_count", "1 >> (16 + 16)"),
    ("boolean_operand", "true | 1"),
    ("float_operand", "~1.25f"),
    ("nested_float_operand", "1 << (2 + 1.5f)"),
]:
    CASES.append(dict(name=name, rules="enumConstant",
                      source=f"enum Bad {{ Flag = {expr} }}",
                      unsupported="Non-constant enum initializer"))


for name, expr in [
    ("distinct_enums", "a | b"),
    ("integer_right", "a & 1"),
    ("integer_left", "1 ^ a"),
    ("enum_left_shift", "a << 1"),
    ("enum_right_shift", "a >> 1"),
    ("enum_count", "1 << a"),
    ("matching_enum_shift", "a >> a"),
    ("distinct_enums_assign", "a |= b"),
    ("integer_assign", "a ^= 1"),
    ("enum_left_shift_assign", "a <<= 1"),
    ("enum_right_shift_assign", "a >>= 1"),
    ("constant_assign", "Left.One &= a"),
]:
    diagnostic = ("An enum constant is not writable" if name == "constant_assign" else
                  "Bitwise compound assignment requires" if "=" in expr else
                  "Bitwise operators require")
    CASES.append(dict(name=name, rules="expression assignmentOperator",
                      source="enum Left { One = 1 } enum Right { Two = 2 } "
                             "int main() { Left a = Left.One; Right b = Right.Two; "
                             f"{expr}; return 0; }}",
                      unsupported=diagnostic))
