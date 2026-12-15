"""Validate a report emitted by an actual embedding host; never launch stock DVM."""

import argparse
import hashlib
import json
from pathlib import Path


def validate(report, vm_sha):
    """Check the evidence format; provenance is verified on the host machine."""
    name = report["host"]
    if not isinstance(name, str) or not name.strip() or name.strip().lower() in {
        "dvm", "dvm.exe", "stub", "mock", "fake",
    }:
        raise ValueError("a real embedding host must provide the report")
    if report["vm_sha256"] != vm_sha:
        raise ValueError("report does not match the supplied VM file")
    trials = report["trials"]
    if len(trials) != 2 or len({t["instance"] for t in trials}) != 2:
        raise ValueError("use two fresh VM instances, with two runs in each")
    used_ids = set()
    for trial in trials:
        if not isinstance(trial["instance"], str) or not trial["instance"].strip():
            raise ValueError("each fresh instance needs an ID")
        if trial["loads"] != 1 or trial["runs"] != 2:
            raise ValueError("each trial must load once, then run the same VM twice")
        callbacks = trial["callbacks"]
        if len(callbacks) != 2:
            raise ValueError("expected one native callback per run")
        ids = []
        for run, call in enumerate(callbacks, 1):
            if (call["run"] != run or call["name"] != "dumlet_image_create"
                    or call["argument"] != "host-ffi-probe"):
                raise ValueError("wrong native callback name, argument or run order")
            returned = call["returned"]
            if type(returned) is not int or not 1 <= returned <= 2147483647 or returned in used_ids:
                raise ValueError("all four host-returned IDs must be distinct positive int32 values")
            used_ids.add(returned)
            ids.append(returned)
        if trial["stdout"] != f"I40;T41R{ids[0]};T42R{ids[1]};":
            raise ValueError("wrong VM initialization count, state progression or FFI return value")


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--report", required=True, type=Path)
    ap.add_argument("--vm", required=True, type=Path)
    args = ap.parse_args()
    try:
        actual = hashlib.sha256(args.vm.read_bytes()).hexdigest()
        validate(json.loads(args.report.read_text(encoding="utf-8-sig")), actual)
    except (OSError, TypeError, ValueError, KeyError) as exc:
        print(f"Host report rejected: {exc}")
        return 1
    print("Host report matches the expected trace; verify provenance on the embedding host.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
