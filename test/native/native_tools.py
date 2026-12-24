"""C and C++ build commands shared by the native and async checks."""
import os
from pathlib import Path

WINDOWS = os.name == "nt"
EXE = ".exe" if WINDOWS else ""


class Toolchain:
    def __init__(self, cc=None, sanitize=False):
        self.cc = cc or os.getenv("CC") or ("cl" if WINDOWS else "cc")
        self.msvc = Path(self.cc).stem.lower() in ("cl", "clang-cl")
        if self.msvc and sanitize:
            raise ValueError("Combined ASan+UBSan requires a GCC or Clang toolchain on Linux")
        self.cxx = self.cc if self.msvc else os.getenv("CXX", "clang++" if "clang" in self.cc else "c++")
        self.checks = (["-g", "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
                        "-fno-omit-frame-pointer"] if sanitize else [])

    def compile(self, source, obj, level, *, cpp=False, defines=()):
        driver = self.cxx if cpp else self.cc
        if self.msvc:
            return [driver, "/nologo", "/TP" if cpp else "/TC", "/std:c++17" if cpp else "/std:c11",
                    "/utf-8", "/fp:strict", "/Idvm", "/Od" if not level else "/O2",
                    *["/D"+d for d in defines], "/c", source, "/Fo"+str(obj)]
        return [driver, "-std=c++17" if cpp else "-std=c11", f"-O{level}", "-ffp-contract=off", "-Idvm",
                *self.checks, *["-D"+d for d in defines], "-c", source, "-o", obj]

    def link(self, objects, output, *, cpp=False):
        driver = self.cxx if cpp else self.cc
        if self.msvc:
            return [driver, "/nologo", *objects, "/Fe"+str(output), "/link", "/INCREMENTAL:NO"]
        if self.checks and not WINDOWS:
            return [driver, *self.checks, "-no-pie", *objects, "-lm", "-o", output]
        return [driver, *objects, "-lm", "-o", output]
