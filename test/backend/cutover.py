"""Check the clean solution, tools, ABI dependencies and explicit staging list."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import shutil
import subprocess
import tempfile


def check(condition, message):
    if not condition:
        raise AssertionError(message)


def run(argv, work):
    result = subprocess.run(argv, cwd=work, capture_output=True, timeout=90)
    check(result.returncode == 0, (result.args, result.stdout, result.stderr))
    return result.stdout


def check_collision(root, dest):
    # Separate folders make this case possible on case-insensitive NTFS.
    work = dest / "duplicate"
    for folder, name in (("a", "List.dum"), ("b", "list.dum")):
        src = work / "stdlib" / folder / name
        src.parent.mkdir(parents=True)
        src.touch()
    shutil.copy(root / "copy_to_engine.bat", work)
    proc = subprocess.run(["cmd.exe", "/d", "/c", "copy_to_engine.bat", "target"],
                          cwd=work, timeout=30, capture_output=True)
    check(proc.returncode == 1 and b"Duplicate standard module" in proc.stderr
          and not (work / "target").exists(), (proc.returncode, proc.stderr))


def check_scripts(root, dest):
    legacy, std = dest / "script/lib", dest / "script/stdlib"
    sources = list((root / "stdlib").rglob("*.dum"))
    names = {p.name for p in sources}
    check(len({n.casefold() for n in names}) == len(sources), names)
    check(names == {p.name for p in std.iterdir()}, std)
    check({p.name for p in legacy.iterdir()} ==
          {"List.dum", "list_arc.dum", "ffi.dum", "boxing.dum", "refcnt.dum"}, legacy)
    hashes = {}
    for src in sources:
        data = src.read_bytes()
        check((std / src.name).read_bytes() == data, src)
        if src.name in ("boxing.dum", "refcnt.dum"):
            check((legacy / src.name).read_bytes() == data, src)
        hashes[src.name] = hashlib.sha256(data).hexdigest()

    def example(name, code, paths, expected, *, arc=False, once=False, twice=False):
        src = dest / (name + ".dum")
        src.write_text(code, encoding="utf-8")
        includes = [flag for path in paths for flag in ("-I", path)]
        flags = ["-r"] if arc else []
        run([dest / "dumlet/dl.exe", "--verify-ir", *includes, *flags,
             *(["-c"] if once else []), src, "-o", dest / name], dest)
        actual = run([dest / "dumlet/dvm.exe", *flags, *(["-t"] if twice else []),
                      dest / (name + ".vm")], dest)
        check(actual == expected, (name, actual, expected))

    for fixture in ("collections/list_intro", "math/motion", "algorithms/integers",
                    "integration/repeat_once", "integration/repeat_reset"):
        src = root / "test/stdlib" / (fixture + ".dum")
        body = src.read_text(encoding="utf-8")
        expected = re.search(r">>>\s*(.*?)\s*<<<", body, re.S).group(1).encode()
        for arc in (False, True):
            example(src.stem + ("_arc" if arc else "_manual"),
                    ("import refcnt;\n" if arc else "") + body, [std], expected, arc=arc,
                    once=src.stem == "repeat_once", twice=src.stem.startswith("repeat_"))

    for fixture in ("core/greet", "core/utf8", "text/builder", "text/format",
                    "integration/repeat_once", "integration/repeat_reset", "integration/closure"):
        src = root / "test/string" / (fixture + ".dum")
        body = src.read_text(encoding="utf-8")
        expected = re.search(r">>>\s*(.*?)\s*<<<", body, re.S).group(1).encode()
        for arc in (False, True):
            libs = [legacy] if src.stem == "closure" else [std]
            example("string_" + src.stem + ("_arc" if arc else "_manual"),
                    ("import refcnt;\n" if arc else "") + body, libs, expected, arc=arc,
                    once=src.stem == "repeat_once", twice=src.stem.startswith("repeat_"))

    # No native scene host is required to initialize the sample application.
    engine = dest / "sample"
    shutil.copytree(root / "test/Engine", engine)
    paths = [engine, engine / "engine", engine / "toolcomponents"]
    for module, libs in (("list_arc", [legacy]), ("List", [std, legacy])):
        code = (f"import ffi; import refcnt; import {module}; import Application;\n"
                "int main() { Application app = new Application();"
                ' if (app.state_ == AppState.CREATE) printf("ready"); return 0; }')
        example("engine_" + module, code, [*paths, *libs], b"readyready", arc=True, twice=True)
    return hashes


def verify(root, report):
    solution = (root / "dumlet.sln").read_text(encoding="utf-8-sig")
    projects = dict(re.findall(r'^Project\([^\n]*?= "([^"]+)", "[^"]+", "(\{[^}]+\})"',
                               solution, re.MULTILINE))
    check(set(projects) == {"dumlet", "dvm", "dvm_ffi", "ddb", "ddriver_cpp"}, projects)
    tools = {"dl.exe", "dumlet.exe", "dvm.exe", "ddb.exe", "dvm_ffi.dll"}
    manifest = {}
    for config in ("Debug", "Release"):
        for platform, arch in [("x64", "x64"), ("x86", "Win32")]:
            build = root / (arch + config)
            for project in projects.values():
                for prop in ("ActiveCfg", "Build.0"):
                    line = f"{project}.{config} Static|{platform}.{prop} = {config}|{arch}"
                    check(line in solution, line)
            check({p.name for p in build.glob("*.exe")} == tools - {"dvm_ffi.dll"}, build)
            manifest[build.name] = {}
            for name in sorted(tools):
                exe = build / name
                deps = run(["dumpbin.exe", "/nologo", "/dependents", exe], root)
                check(b"qbe" not in deps.lower(), deps)
                manifest[build.name][name] = {
                    "sha256": hashlib.sha256(exe.read_bytes()).hexdigest(),
                    "dependencies": re.findall(r"^\s+(\S+\.dll)\s*$", deps.decode(errors="replace"),
                                               flags=re.MULTILINE | re.IGNORECASE),
                }
    with tempfile.TemporaryDirectory(prefix="dumlet staging ") as temp:
        dest = Path(temp)
        run(["cmd.exe", "/d", "/c", "copy_to_engine.bat", str(dest)], root)
        packaged = dest / "dumlet"
        check({f.name for f in packaged.iterdir()} == tools | {"dvm_ffi.lib"}, packaged)
        for name in tools:
            check((packaged / name).read_bytes() == (root / "x64Debug" / name).read_bytes(), name)
        for arch in ("x64", "x86"):
            for config in ("Debug", "Release"):
                check((dest / "Lib" / (arch + config) / "dvm.lib").stat().st_size, arch)
        check((dest / "LICENSE.qbe.txt").is_file(), "utility license")
        check((dest / "include/dvm.h").is_file(), "missing VM header")
        check_collision(root, dest)
        modules = check_scripts(root, dest)
        src = dest / "smoke test.dum"
        src.write_text('void printf(string s, int x); int main(){printf("%d",2+3*4);return 0;}')
        log = run([packaged / "dl.exe", "-v", "-d", src, "-o", dest / "smoke"], dest)
        check(log.lower().count(b"dumlet.exe")==1 and b"qbe.exe" not in log.lower(), log)
        check((dest / "smoke.obj.json").stat().st_size and not (dest / "smoke.ssa").exists(), dest)
        check(run([packaged / "dvm.exe", dest / "smoke.vm"], dest) == b"14", "staged arithmetic")
    report.parent.mkdir(parents=True, exist_ok=True)
    report.write_text(json.dumps(manifest, indent=2) + "\n", encoding="utf-8")
    report.with_suffix(".stdlib.json").write_text(json.dumps(modules, indent=2) + "\n", encoding="utf-8")
    print(f"20 binaries, 40 Static mappings, {len(modules)} modules and staged examples passed")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", type=Path, default=Path.cwd())
    parser.add_argument("--report", type=Path, required=True)
    args = parser.parse_args()
    verify(args.root.resolve(), args.report)
