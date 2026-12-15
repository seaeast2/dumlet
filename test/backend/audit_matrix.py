"""Audit suite.py output without modifying the 159 archived expectations."""
import argparse
import hashlib
import json
import re
from pathlib import Path

from acceptance import MODES
from compare import ROOT, TESTS, digest, save


def require(condition, where):
    if not condition:
        raise ValueError(f"incomplete or unexpected result: {where}")


def load(path):
    return json.loads(path.read_bytes())


def classify(folder, sources):
    """Keep strict comparisons, but test the intent behind four stale oracles."""
    checks = {}
    for name, line, column, reason in [
        ("error_03.dum", 22, 11, r"타입 오류.*대입"),
        ("return_01.dum", 10, 4, r"lowering: invalid return type in foo\.f: expected F32, got Void"),
    ]:
        case = folder / name
        row = load(case / "result.json")
        require(row["sourceHash"] == sources[name] and row["stage"] == "compile"
                and row["exitCode"] == 1 and row["artifacts"][".vm"] is None
                and not (case / "out.vm").exists(), case)
        require(re.search(rf"{re.escape(name)}\s*:\s*{line}:{column}\s+{reason}",
                          row["stderr"]), case)
        checks[name] = dict(rejectedAt=[line, column])
    for name, count in [("new_01.dum", 3), ("new_02.dum", 1)]:
        case = folder / name
        row = load(case / "result.json")
        require(row["sourceHash"] == sources[name] and row["stage"] in ("passed", "output")
                and row["exitCode"] == 0 and row["execute"]["error"] is None, case)
        offsets = [int(x) for x in row["stdout"].split()]
        # Each input requests ten bytes. Absolute offsets include allocator
        # headers and string data. The strict baseline still checks exact bytes.
        require(len(offsets) == count and all(x > 0 and x % 4 == 0 for x in offsets)
                and all(b - a >= 10 for a, b in zip(offsets, offsets[1:])), case)
        checks[name] = dict(alignedOffsets=offsets)
    return checks


def audit(root, build, toolset):
    directory = root / build
    rows = load(directory / "matrix.json")
    require(set(rows) == set(MODES), directory)
    sources = {p.name: digest(p) for p in TESTS.glob("*.dum")}
    require(len(sources) == 159, TESTS)
    tools = {p: digest(ROOT / build / p) for p in
             ("dl.exe", "dumlet.exe", "dvm.exe", "dvm_ffi.dll", "ddb.exe")}
    probe = TESTS / "tmp/arc-probe" / build / "probe.exe"
    reference = Path(rows["default"]["baseline"]["reference"])
    ref = load(reference / "manifest.json")
    require(ref["sources"] == sources, reference)
    libraries = ref["libraries"]
    require(all(digest(TESTS / p) == sha for p, sha in libraries.items()), reference)
    # Fingerprint the actual saved results as well as the reference manifest.
    baseline = hashlib.sha256()
    for name in sorted(sources):
        result = reference / name / "result.json"
        require(load(result)["sourceHash"] == sources[name], result)
        baseline.update(result.read_bytes())
    summary = dict(build=build, toolset=toolset, tools=tools, probe=digest(probe),
                   baseline=digest(reference / "manifest.json"), results=baseline.hexdigest(),
                   inputs=hashlib.sha256(json.dumps(sources, sort_keys=True).encode()).hexdigest(),
                   libraries=hashlib.sha256(json.dumps(libraries, sort_keys=True).encode()).hexdigest(),
                   modes={})
    for mode, checks in rows.items():
        folder = directory / "dvm" / mode
        manifest = load(folder / "manifest.json")
        require(manifest["tools"] == tools and manifest["sources"] == sources
                and manifest["libraries"] == libraries, folder)
        require(all(not c["changed"] and c["count"] == (20 if k == "extra" else 159)
                    for k, c in checks.items()), folder)
        main = checks["baseline"]
        require(Path(main["reference"]) == reference and checks["extra"]["passed"] == 20, folder)
        intent = classify(folder, sources)
        summary["modes"][mode] = dict(passed=main["passed"], failed=main["failed"],
                                      separateChecks=intent, extra=checks["extra"]["passed"],
                                      manifest=digest(folder / "manifest.json"))
    return summary


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--full", type=Path, required=True)
    parser.add_argument("--toolset", required=True)
    parser.add_argument("--report", type=Path, required=True)
    args = parser.parse_args()
    builds = ("x64Debug", "x64Release", "Win32Debug", "Win32Release")
    report = {b: audit(args.full, b, args.toolset) for b in builds}
    save(args.report, report)
    print("4 configurations, 9 modes, 159 baseline and 20 extra inputs per mode checked")
