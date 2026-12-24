"""Require diagnostics at the exact inner statement, even under dead branches."""
from textwrap import indent

# Keep the enclosing constructs valid. The runner checks each one with a
# repaired statement so a malformed wrapper cannot satisfy a rejection case.
SCOPES = {
    "guard": "if (i>0 && i<5) {\n    @\n}",
    "else": "if (i==0) continue;\nelse {\n    @\n}",
    "dead": "if (false) {\n    @\n}",
    "switch": "switch (i) {\n    case 1: {\n        @\n        break;\n    }\n    default: break;\n}",
    "while": "int j=i;\nwhile (j>0) {\n    j--;\n    @\n}",
    "for": "for (int j=0; j<=i; j++) {\n    if (j==0) continue;\n    @\n}",
    "do": "do {\n    @\n} while (false);",
    "nested": "if ((i&1)==0) {\n    if (i==0) continue;\n    else {\n        @\n    }\n}",
}
PARSE = {
    "group": ("int x=(i+1;", "Expected ')' after grouped expression"),
    "conditional": ("int x=i>0 ? i+3;", "Expected ':' after the true branch"),
    "index": ("int x=data[i;", "Expected ']' after array index"),
    "operand": ("int x=(1 + ) * i;", "Expected an expression"),
}
TASK = {
    "await-int": ("await (i+1);", "await requires a Task"),
    "cast-task": ("int x=(int)nextFrame();", "Tasks cannot be cast"),
    "void-result": ("int x=await nextFrame();", "invalid task assignment"),
    "delay": ("await delay(-1);", "negative delay"),
}


def cases():
    for scope, wrapper in SCOPES.items():
        for asynchronous, rules in [(False, PARSE), (True, TASK)]:
            if asynchronous:
                header, tail = "async Task main() {", "}"
                tag, repair = "ASYNC_TYPE", "await nextFrame();"
            else:
                header = "int main() {\n    int[] data=new int[4];"
                tail = "    delete data;\n    return 0;\n}"
                tag, repair = "syntax error", "int x=i+1;"
            template = (header + "\n    for (int i=0; i<4; i++) {\n" +
                        indent(wrapper, "        ") + "\n    }\n" + tail + "\n")
            line = template[:template.index("@")].count("\n") + 1
            for name, (bad, reason) in rules.items():
                yield (f"{scope}-{name}", template.replace("@", bad), line,
                       f"{tag}: {reason}", template.replace("@", repair))
