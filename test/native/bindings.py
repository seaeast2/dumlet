"""Additional C11 callback checks for run.py --suite ffi."""
from pathlib import Path

HERE = Path(__file__).resolve().parent
MIXED = """
float scale(float value);
string label(int[] data, float factor, string prefix);
int inspect(int[] data, string text);
int main() {
    int[] values = new int[]{7, -4, 13};
    string text = label(values, scale(1.25f), "눈" + 7);
    int answer = inspect(values, text);
    delete values;
    return answer + text.Length;
}
"""
STALE = """
int inspect(int[] data, string text);
int main() {
    int[] a = new int[1];
    int[] alias = a;
    delete a;
    return inspect(alias, "");
}
"""
EMPTY = """
int inspect(int[] data, string text);
int main() {
    int[] a = new int[0];
    int result = inspect(a, "");
    delete a;
    return result;
}
"""


def binding_suite(runner):
    callback = HERE.parent / "async/runtime/callback.dum"
    count = runner.reject("async-binding", callback)
    count += runner.reject("partial-binding", MIXED, ["--native-allow=scale", "--native-allow=inspect"])
    for name, source, allowed, scenarios in (
        ("borrowed", MIXED, ["scale", "label", "inspect"], ["mixed", "utf8", "nul", "mismatch"]),
        ("empty", EMPTY, ["inspect"], ["empty"]),
        ("stale", STALE, ["inspect"], ["stale"]),
        ("callback", callback, ["callback"], ["async-ok", "async-failure"]),
    ):
        folder = runner.work / ("ffi-" + name)
        folder.mkdir()
        flags = ["--opt=2", *("--native-allow=" + symbol for symbol in allowed)]
        generated = runner.emit(folder, source, flags)
        program = runner.build_exe(generated, HERE / "bindings.c", 2, asynchronous=name == "callback")
        for scenario in scenarios:
            runner.run(program, scenario)
            count += 1
    return count
