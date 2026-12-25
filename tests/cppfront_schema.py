#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Validate real builtin Cpp2 info JSON and reject broken identity contracts."""
import argparse
import copy
import hashlib
import json
import os
from pathlib import Path
import subprocess
from jsonschema import Draft202012Validator

ROOT = Path(__file__).resolve().parents[1]


def sha(file):
    return hashlib.sha256(file.read_bytes()).hexdigest()


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--cx", type=Path, required=True)
    ap.add_argument("--cxc-root", type=Path, required=True)
    ap.add_argument("--out", type=Path)
    args = ap.parse_args()
    cx, sdk = args.cx.resolve(strict=True), args.cxc_root.resolve(strict=True)
    driver = sdk / "bin" / ("cxc.exe" if os.name == "nt" else "cxc")
    component = json.loads((sdk / "share/cxc/cpp2.json").read_bytes())
    inputs = [cx, driver, sdk / "share/cxc/sdk.json", sdk / "share/cxc/cpp2.json",
              *(sdk / name for name in component["files"])]
    before = {str(file): sha(file) for file in inputs}
    env = {k: v for k, v in os.environ.items() if not k.startswith("CX_")}
    env["CX_CXC"] = str(driver)
    command = [str(cx), "tool", "cppfront", "info", "--json"]
    proc = subprocess.run(command, cwd=ROOT, env=env, capture_output=True, text=True, timeout=120)
    assert proc.returncode == 0, (proc.stdout, proc.stderr)
    data = json.loads(proc.stdout)
    schema_file = ROOT / "schema/automation.schema.json"
    schema = json.loads(schema_file.read_bytes())
    Draft202012Validator.check_schema(schema)
    validator = Draft202012Validator(schema)
    checks = []
    def check(name, valid, sample):
        errors = list(validator.iter_errors(sample))
        ok = bool(errors) != valid
        checks.append(dict(name=name, ok=ok, expected="accept" if valid else "reject"))
        if not ok:
            raise AssertionError((name, [(e.json_path, e.message[:400]) for e in errors]))
    check("actual current info response", True, data)
    extra = copy.deepcopy(data)
    extra["futureMetadata"] = {"details": [1, "value"]}
    extra["headers"]["future.hpp"] = "1" * 64
    extra["componentFiles"]["include/cxc/cpp2/future.hpp"] = "1" * 64
    check("normal future metadata and hash entries remain extensible", True, extra)
    windows = copy.deepcopy(data)
    windows.update(host="windows-x64-gnu", path="C:/sdk/libexec/cxc/cppfront.exe",
                   include="C:/sdk/include/cxc/cpp2", cxcRoot="C:/sdk", cxcDriver="C:/sdk/bin/cxc.exe",
                   cxcSdkManifest="C:/sdk/share/cxc/sdk.json", componentManifest="C:/sdk/share/cxc/cpp2.json")
    digest = windows["componentFiles"].pop("libexec/cxc/cppfront", data["executableSha256"])
    windows["componentFiles"]["libexec/cxc/cppfront.exe"] = digest
    check("Windows contract uses its builtin executable name", True, windows)
    for field in schema["$defs"]["cppfrontInfo"]["required"]:
        changed = copy.deepcopy(data)
        changed.pop(field)
        check("missing " + field, False, changed)
        changed = copy.deepcopy(data)
        changed[field] = [] if isinstance(data[field], dict) else {"wrong": "type"}
        check("wrong type " + field, False, changed)
    for field, value in (("provider", "external"), ("builtin", False), ("present", False),
                         ("executed", False), ("schema", True), ("schema", 2),
                         ("language", "upstream"), ("dialect", "other"),
                         ("minimumSafety", "legacy"), ("revision", "a" * 39),
                         ("sha256", "a" * 63), ("cxcDriverSha256", "G" * 64),
                         ("componentManifestSha256", None), ("cxcVersion", "")):
        changed = copy.deepcopy(data)
        changed[field] = value
        check("invalid " + field + " " + repr(value), False, changed)
    for field in ("headers", "componentFiles"):
        for name in list(data[field]):
            changed = copy.deepcopy(data)
            changed[field][name] = "not-a-sha256"
            check("invalid " + field + " hash " + name, False, changed)
            changed = copy.deepcopy(data)
            changed[field].pop(name)
            check("missing required " + field + " entry " + name, False, changed)
    after = {str(file): sha(file) for file in inputs}
    assert before == after
    result = dict(format="cx.cppfront-schema-tests/1", passed=len(checks), checks=checks,
                  command=command, exitCode=proc.returncode, response=data,
                  stdout=proc.stdout, stderr=proc.stderr, inputsBefore=before, inputsAfter=after,
                  schemaSha256=sha(schema_file))
    if args.out:
        args.out.parent.mkdir(parents=True, exist_ok=True)
        args.out.write_text(json.dumps(result, indent=2) + "\n", encoding="utf-8")
    print(str(len(checks)) + " builtin info schema checks passed", flush=True)


if __name__ == "__main__":
    main()
