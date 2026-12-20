"""Run dumlet fixtures against one build, with a separate directory per comparison."""
import argparse
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import re
import subprocess

ROOT = Path(__file__).resolve().parent
TESTS = ROOT / "test"


def compiler(build):
    return build / ("dumletc" if (build / "dumletc").is_file() else "dumlet.exe")


def player(build):
    return build / ("dvm" if compiler(build).name == "dumletc" else "dvm.exe")


def driver(build):
    return build / ("dl" if compiler(build).name == "dumletc" else "dl.exe")


def build_tools(build):
    return [driver(build), compiler(build), player(build)]


def fixture_flags(build, flags):
    # Historical fixture headers use Windows separators in import paths.
    if compiler(build).name == "dumletc":
        return [s.replace("\\", "/") if i and flags[i - 1] == "-I" else s
                for i, s in enumerate(flags)]
    return flags


def compile_command(build, flags, source, base):
    return [driver(build), *fixture_flags(build, flags), source, "-o", base]


def get_dl_option(contents):
    match = re.search(r"@>>\s*(.*?)\s*@<<", contents, re.DOTALL)
    return match.group(1) if match else ""


def get_dvm_option(contents):
    match = re.search(r">>@\s*(.*?)\s*<<@", contents, re.DOTALL)
    return match.group(1) if match else ""


def split_options(text):
    """Read fixture arguments with Windows quoting, preserving path separators."""
    args = []
    i = 0
    while i < len(text):
        if text[i].isspace():
            i += 1
            continue
        word = []
        quoted = False
        while i < len(text) and (quoted or not text[i].isspace()):
            start = i
            while i < len(text) and text[i] == "\\":
                i += 1
            slashes = i - start
            if i < len(text) and text[i] == '"':
                # Pairs escape a backslash before a quote. An odd last
                # backslash escapes the quote itself, per the Windows CRT.
                word.append("\\" * (slashes // 2))
                if slashes % 2:
                    word.append('"')
                else:
                    quoted = not quoted
                i += 1
            else:
                word.append("\\" * slashes)
                if i < len(text) and (quoted or not text[i].isspace()):
                    word.append(text[i])
                    i += 1
        if quoted:
            raise ValueError("unclosed quote in fixture options")
        args.append("".join(word))
    return args


OUTPUT = re.compile(r">>>\s*(.*?)\s*<<<", re.S)
REJECT = re.compile(r"^// EXPECT_REJECT: (.+)$", re.M)
INTENT = "// 테스트 목적: "
MARKER = "// EXPECT_ERROR_HERE"


def read_case(path):
    """Require one human-readable purpose and exactly one behavioral oracle."""
    code = path.read_text(encoding="utf-8-sig")
    lines = code.splitlines()
    if len([s for s in lines if s.startswith(INTENT) and s[len(INTENT):].strip()]) != 1:
        raise ValueError(f"{path.name}: add exactly one purpose comment")
    outputs, rejects = OUTPUT.findall(code), REJECT.findall(code)
    marks = [i for i, row in enumerate(lines, 1) if row.endswith(MARKER)]
    dl = split_options(get_dl_option(code))
    vm = split_options(get_dvm_option(code))
    if ("-r" in dl) != ("-r" in vm):
        raise ValueError(f"{path.name}: enable ARC in both the driver and VM")
    if len(outputs) == 1 and outputs[0] and not rejects and not marks:
        return None
    if outputs or len(rejects) != 1 or len(marks) != 1:
        raise ValueError(f"{path.name}: give either expected stdout or one located diagnostic")
    kind, *needles = (s.strip() for s in rejects[0].split("; "))
    if kind not in ("parse", "semantic") or not needles or not all(needles):
        raise ValueError(f"{path.name}: invalid diagnostic contract")
    patterns = []
    for needle in needles:
        if re.fullmatch(r"[A-Za-z0-9_]+", needle):
            needle = rf"\b{needle}\b"
        patterns.append(re.compile(needle, re.I))
    return kind, marks[0], len(lines[marks[0] - 1].split(MARKER)[0].rstrip()), patterns


def reject_reason(proc, vm, source, expectation):
    """Reject crashes, missing locations or unrelated diagnostics."""
    _, line, end_column, patterns = expectation
    if proc["error"] or proc["exitCode"] != 1:
        return "compiler-did-not-report-a-normal-rejection"
    if vm.exists():
        return "unexpected-vm-file"
    location = re.compile(rf"{re.escape(source.name)}\s*:\s*{line}:(\d+)\s+(.*)")
    log = proc["stderr"] + "\n" + proc["stdout"]
    for hit in location.finditer(log):
        if int(hit[1]) < end_column and all(p.search(hit[2]) for p in patterns):
            return None
    return "wrong-diagnostic-or-location"


def decode_message(raw):
    try:
        return raw.decode("utf-8")
    except UnicodeDecodeError:
        return raw.decode("cp949", errors="replace")


def rejection_result(command):
    result = subprocess.run(command, cwd=ROOT, capture_output=True, timeout=60)
    return dict(error=None, exitCode=result.returncode,
                stdout=decode_message(result.stdout), stderr=decode_message(result.stderr))


def invoke(command):
    result = subprocess.run(command, cwd=ROOT, capture_output=True, timeout=60)
    if result.returncode:
        message = (result.stderr or result.stdout).strip()
        detail = decode_message(message)
        raise RuntimeError(f"{command[0].name} exited {result.returncode}\n{detail}")
    return result.stdout.decode("utf-8", errors="replace")


def run_test(build, source, output):
    """Require exact output or a declared, located compiler rejection."""
    try:
        contents = source.read_text(encoding="utf-8-sig")
        expected = OUTPUT.search(contents)
        reject = read_case(source) if REJECT.search(contents) else None
        if not expected and not reject:
            return "missing >>> ... <<< expectation"
        base = output / source.name
        vm, obj = (output / (source.name + suffix) for suffix in (".vm", ".obj.json"))
        for path in (vm, obj):
            path.unlink(missing_ok=True)
        flags = split_options(get_dl_option(contents))
        command = compile_command(build, flags, source, base)
        if reject:
            options = [flag for flag in fixture_flags(build, flags) if flag not in ("-c", "-d")]
            parsed = rejection_result([compiler(build), *options, "--parse-only", source])
            if reject[0] == "parse":
                reason = reject_reason(parsed, vm, source, reject)
                if reason:
                    return reason
            elif parsed["exitCode"]:
                return "parse-only-did-not-succeed"
            result = rejection_result(command)
            reason = reject_reason(result, vm, source, reject)
            if reason:
                return f"{reason}: {result['stderr'] or result['stdout']}"
            return "unexpected-debug-file" if obj.exists() else None
        invoke(command)
        for path in ([vm, obj] if "-d" in flags else [vm]):
            if not path.is_file() or not path.stat().st_size:
                return f"missing or empty output {path.name}"
        actual = invoke([player(build), *split_options(get_dvm_option(contents)), vm])
        actual = actual.replace("\r\n", "\n")
        if actual != expected.group(1):
            return f"expected {expected.group(1)!r}, got {actual!r}"
    except (OSError, RuntimeError, subprocess.TimeoutExpired, ValueError, re.error) as error:
        return str(error)
    return None


def main(single=False):
    parser = argparse.ArgumentParser()
    parser.add_argument("build", type=Path, help="Linux out or Windows build directory")
    if single:
        parser.add_argument("filename", help="one file in test/")
    else:
        parser.add_argument("--jobs", type=int, default=1)
    parser.add_argument("--output-dir", type=Path, help="directory for VM, debug files and test_log.txt")
    args = parser.parse_args()
    build = args.build.resolve()
    tools = build_tools(build)
    if compiler(build).suffix == ".exe":
        tools.append(build / "dvm_ffi.dll")
    for tool in tools:
        if not tool.is_file():
            parser.error(f"cannot find {tool}")
    output = (args.output_dir or TESTS / "tmp").resolve()
    output.mkdir(parents=True, exist_ok=True)
    if single:
        sources = [TESTS / args.filename]
        if not sources[0].is_file():
            parser.error(f"cannot find {sources[0]}")
    else:
        sources = sorted(TESTS.glob("*.dum"))
        if not sources or args.jobs < 1:
            parser.error("need at least one test and a positive job count")

    failed = []
    with ThreadPoolExecutor(max_workers=1 if single else args.jobs) as pool:
        for source, error in zip(sources, pool.map(lambda p: run_test(build, p, output), sources)):
            if error is None:
                print("[SUCCESS]", source.name)
            else:
                failed.append(source.name)
                print("[FAIL]", source.name, error)
    print(f"{len(sources) - len(failed)} passed, {len(failed)} failed")
    if not single:
        log = (output if args.output_dir else ROOT) / "test_log.txt"
        log.write_text("Failed tests\n" + "".join(name + "\n" for name in failed), encoding="utf-8")
    return int(bool(failed))
