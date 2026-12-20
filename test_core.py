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


def build_tools(build):
    if compiler(build).name == "dumletc":
        return [compiler(build), player(build)]
    return [build / "dl.exe", compiler(build), player(build)]


def compile_command(build, flags, source, base):
    if compiler(build).name != "dumletc":
        return [build / "dl.exe", *flags, source, "-o", base]
    # Fixtures contain Windows import paths and dl's shorthand for -init_once.
    options = ["-init_once" if flag == "-c" else flag.replace("\\", "/")
               for flag in flags]
    return [compiler(build), *options, source, "-o", Path(str(base) + ".vm")]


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


def invoke(command):
    result = subprocess.run(command, cwd=ROOT, capture_output=True, timeout=60)
    if result.returncode:
        message = (result.stderr or result.stdout).strip()
        try:
            detail = message.decode("utf-8")
        except UnicodeDecodeError:
            detail = message.decode("cp949", errors="replace")
        raise RuntimeError(f"{command[0].name} exited {result.returncode}\n{detail}")
    return result.stdout.decode("utf-8", errors="replace")


def run_test(build, source, output):
    """Return the failure reason, or None for a successful VM run."""
    try:
        contents = source.read_text(encoding="utf-8-sig")
        expected = re.search(r">>>\s*(.*?)\s*<<<", contents, re.DOTALL)
        if not expected:
            return "missing >>> ... <<< expectation"
        base = output / source.name
        vm, obj = (output / (source.name + suffix) for suffix in (".vm", ".obj.json"))
        for path in (vm, obj):
            path.unlink(missing_ok=True)
        flags = split_options(get_dl_option(contents))
        invoke(compile_command(build, flags, source, base))
        for path in ([vm, obj] if "-d" in flags else [vm]):
            if not path.is_file() or not path.stat().st_size:
                return f"missing or empty output {path.name}"
        actual = invoke([player(build), *split_options(get_dvm_option(contents)), vm])
        if actual != expected.group(1):
            return f"expected {expected.group(1)!r}, got {actual!r}"
    except (OSError, RuntimeError, subprocess.TimeoutExpired, ValueError) as error:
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
