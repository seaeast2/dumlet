"""Audit the guest object pools and string arena before VM teardown."""
import json
import re

from compare import run, save


def counters(log, key):
    hits = re.findall(rf"^{key} (\{{[^\r\n]+\}})\r?$", log, re.M)
    return json.loads(hits[0]) if len(hits) == 1 else None


def audit(probe, folder, result):
    proc = run(folder, "heap", [probe, *result["execute"]["argv"][1:]])
    text = counters(proc["stderr"], "STRING_HEAP")
    objects = counters(proc["stderr"], "ARC_HEAP")
    errors = []
    if proc["error"] or proc["exitCode"] or proc["stdout"] != result["expected"]:
        errors.append("probe-output")
    for stats, field in ((text, "liveBytes"), (objects, "live")):
        if not stats or stats["alloc"] != stats["free"] or stats["invalid"] or stats[field]:
            errors.append(field)
    save(folder / "heap.json", dict(process=proc, strings=text, objects=objects, errors=errors))
    return text, objects, errors
