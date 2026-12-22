#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Exercise cache/clean JSON variants using owned data, without compilers or networking.

Every invocation creates a new fixture below --tmp (or an exclusive --work).
Fixtures are retained. The CAS payload is inert text inserted through SQLite;
no object code or external build tool is created or executed.
"""
import argparse
import copy
import hashlib
import json
import os
from pathlib import Path
import sqlite3
import subprocess
import tempfile
import time

from jsonschema import Draft202012Validator

ROOT = Path(__file__).resolve().parents[1]
PRODUCTS = ("b", "native", "generated", "driver", "search", "eval", "compile_commands.json")
PRESERVED = ("cx.lock", "packages", "objects", "scenarios", "snapshots")
BRANCHES = ("cacheEmpty", "cacheClean", "cacheStats")


def digest(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def files(root):
    result = {}
    for path in sorted(root.rglob("*")):
        if path.is_symlink():
            raise AssertionError("unexpected linked fixture path: " + str(path))
        if path.is_file():
            result[path.relative_to(root).as_posix()] = digest(path)
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cx", type=Path, required=True)
    parser.add_argument("--tmp", type=Path, default=Path(tempfile.gettempdir()))
    parser.add_argument("--work", type=Path, help="exclusive new fixture directory")
    parser.add_argument("--schema", type=Path, default=ROOT / "schema/automation.schema.json")
    parser.add_argument("--baseline-schema", type=Path, help="record historical schema rejection without weakening current validation")
    parser.add_argument("--out", type=Path)
    args = parser.parse_args()
    cx = args.cx.resolve(strict=True)
    pin = digest(cx)
    if args.work:
        if args.work.exists() or args.work.is_symlink():
            parser.error("--work must be a new path; existing fixtures are retained")
        work = args.work.absolute()
        work.mkdir(parents=True, exist_ok=False)
        work = work.resolve(strict=True)
    else:
        args.tmp.mkdir(parents=True, exist_ok=True)
        work = Path(tempfile.mkdtemp(prefix="cx-cache-contract-", dir=args.tmp.resolve()))
    project = work / "project"
    project.mkdir()
    (project / "src").mkdir()
    (project / "cx.toml").write_text('[package]\nname="cache-contract"\nversion="0.1.0"\ncpp=23\n', encoding="utf-8")
    (project / "src/main.cpp").write_text("int main(){return 0;}\n", encoding="utf-8")
    # clean/cache need not parse or regenerate a user's lock file.
    (project / "cx.lock").write_bytes(b"retained user lock sentinel\n")
    (project / "user-data.txt").write_bytes(b"retained user data\n")
    user_files = files(project)
    contract = json.loads(args.schema.read_bytes())
    Draft202012Validator.check_schema(contract)
    validator = Draft202012Validator(contract)
    branches = {name: Draft202012Validator({"$defs": contract["$defs"], "$ref": "#/$defs/" + name}) for name in BRANCHES}
    baseline = Draft202012Validator(json.loads(args.baseline_schema.read_bytes())) if args.baseline_schema else None
    env = {"HOME": str(work / "home"), "USERPROFILE": str(work / "home"),
           "TEMP": str(work), "TMP": str(work), "LC_ALL": "C", "LANG": "C", "NO_COLOR": "1",
           "PATH": os.path.join(os.environ.get("SystemRoot", r"C:\Windows"), "System32") if os.name == "nt" else ""}
    if os.name == "nt":
        for key in ("SYSTEMROOT", "WINDIR"):
            if key in os.environ:
                env[key] = os.environ[key]
    records = []
    checks = []

    def expect(ok, label):
        checks.append(label)
        assert ok, label

    def owned():
        expect(project.is_absolute() and project.resolve(strict=True).is_relative_to(work), "absolute owned project")
        cache = project / ".cx"
        expect(not project.is_symlink() and not cache.is_symlink(), "fixture has no cache redirect")
        if cache.exists():
            expect(cache.resolve(strict=True).is_relative_to(project), "cache stays inside owned project")
            expect(not getattr(cache, "is_junction", lambda: False)(), "cache is not a junction")
        for name, sha in user_files.items():
            expect(digest(project / name) == sha, "user file retained: " + name)

    def call(action, branch):
        owned()
        argv = [str(cx), *action, "--json"]
        started = time.monotonic()
        result = subprocess.run(argv, cwd=project, env=env, capture_output=True, timeout=30)
        raw = result.stdout.decode("utf-8")
        data = json.loads(raw)
        row = {"argv": argv, "cwd": str(project), "exitCode": result.returncode,
               "stdout": raw, "stderr": result.stderr.decode("utf-8", errors="replace"),
               "seconds": time.monotonic() - started, "response": data,
               "baselineAccepted": baseline.is_valid(data) if baseline else None}
        records.append(row)
        (work / "responses.json").write_text(json.dumps(records, indent=2) + "\n", encoding="utf-8")
        expect(result.returncode == 0, "successful " + " ".join(action))
        errors = list(validator.iter_errors(data))
        expect(not errors, "schema accepted " + " ".join(action) + (": " + errors[0].message[:300] if errors else ""))
        matched = [name for name, check in branches.items() if check.is_valid(data)]
        row["branches"] = matched
        expect(matched == [branch], "exact cache branch " + " ".join(action))
        expect(data["dryRun"] == ("--dry-run" in action), "dryRun matches argv")
        owned()
        return data

    # Early manage() return does not create .cx and is not content verification.
    short = None
    for action in (["clean", "--dry-run"], ["clean"], ["clean"], ["cache"],
                   ["cache", "stats", "--dry-run"], ["cache", "stats"],
                   ["cache", "verify", "--dry-run"], ["cache", "verify"],
                   ["cache", "verify", "--repair", "--dry-run"],
                   ["cache", "prune", "--dry-run"], ["cache", "prune"],
                   ["cache", "clear", "--dry-run"], ["cache", "clear"]):
        data = call(action, "cacheEmpty")
        short = short or data
        expect(all(data[name] == 0 for name in ("actions", "objects", "bytes")), "absent cache zero counters")
        expect(not (project / ".cx").exists(), "empty query does not create cache")
    base = project / ".cx"
    base.mkdir()
    full_zero = call(["cache", "stats"], "cacheStats")
    call(["cache", "verify"], "cacheStats")
    blob = b"inert normal cache-contract data\n"
    object_id = hashlib.sha256(blob).hexdigest()
    action_id = hashlib.sha256(b"normal fixture action").hexdigest()
    object_path = base / "objects" / object_id[:2] / object_id[2:]
    object_path.parent.mkdir(parents=True)
    object_path.write_bytes(blob)
    db = sqlite3.connect(base / "cache.sqlite3")
    db.execute("INSERT INTO records(key,value) VALUES(?,?)", ("action/" + action_id, json.dumps([object_id])))
    db.commit()
    db.close()
    full = call(["cache", "stats"], "cacheStats")
    expect((full["actions"], full["objects"], full["bytes"]) == (1, 1, len(blob)), "populated CAS counters")
    verified = call(["cache", "verify"], "cacheStats")
    expect(verified["checkedContent"] is True and not verified["invalid"], "valid CAS content verified")
    for name in PRODUCTS:
        path = base / name
        if name.endswith(".json"):
            path.write_bytes(b"[]\n")
        else:
            path.mkdir()
            (path / "generated.txt").write_bytes(b"owned generated product\n")
    for name in ("packages", "scenarios", "snapshots"):
        path = base / name
        path.mkdir()
        (path / "retained.txt").write_bytes(b"retained cache category\n")
    before_clean = files(project)
    preview = call(["clean", "--dry-run"], "cacheClean")
    expect(set(preview["paths"]) == set(PRODUCTS), "preview lists generated products")
    expect(files(project) == before_clean, "clean dry-run preserves all bytes")
    cleaned = call(["clean"], "cacheClean")
    expect(set(cleaned["paths"]) == set(PRODUCTS), "real clean lists removed products")
    expect(cleaned["preserved"] == list(PRESERVED), "clean retained categories")
    for name in PRODUCTS:
        expect(not (base / name).exists(), "generated product removed: " + name)
    expect(object_path.read_bytes() == blob, "clean retains cached objects")
    for name in ("packages", "scenarios", "snapshots"):
        expect((base / name / "retained.txt").read_bytes() == b"retained cache category\n", "clean retains " + name)
    expect(call(["clean"], "cacheClean")["paths"] == [], "repeat clean has empty product list")
    call(["cache", "stats"], "cacheStats")
    call(["cache", "prune", "--max-bytes", "0", "--dry-run"], "cacheStats")
    expect(object_path.read_bytes() == blob, "prune preview retains CAS payload")
    call(["cache", "prune", "--max-bytes", "0"], "cacheStats")
    expect(not object_path.exists(), "prune removes owned detached CAS payload")
    call(["cache", "clear", "--dry-run"], "cacheStats")
    call(["cache", "clear"], "cacheStats")
    call(["cache", "stats"], "cacheStats")

    negatives = []
    def refuse(label, value):
        expect(not validator.is_valid(value), "contract negative: " + label)
        negatives.append(label)

    for label, value, definition in (("empty", short, "cacheEmpty"), ("clean", cleaned, "cacheClean"), ("full", full_zero, "cacheStats")):
        for key in contract["$defs"][definition]["required"]:
            bad = copy.deepcopy(value)
            bad.pop(key)
            refuse(label + " missing " + key, bad)
        for key, wrong in (("dryRun", "false"), ("dryRun", 0), ("schema", "1"), ("action", "unrecognized")):
            bad = copy.deepcopy(value)
            bad[key] = wrong
            refuse(label + " wrong " + key + " " + repr(wrong), bad)
        additive = copy.deepcopy(value)
        additive["futureMetadata"] = {"version": 2}
        expect(validator.is_valid(additive), "additive field retained: " + label)
    for key in ("actions", "objects", "bytes"):
        for wrong in (False, "0", -1, 1):
            bad = copy.deepcopy(short)
            bad[key] = wrong
            refuse("empty wrong " + key + " " + repr(wrong), bad)
    for key, wrong in (("paths", "b"), ("paths", [1]), ("preserved", [False])):
        bad = copy.deepcopy(cleaned)
        bad[key] = wrong
        refuse("clean wrong " + key, bad)
    for key, wrong in (("invalid", "none"), ("invalid", False),
                       ("checkedContent", "false"), ("checkedContent", 0),
                       ("objects", False), ("bytes", -1)):
        bad = copy.deepcopy(full_zero)
        bad[key] = wrong
        refuse("zero full wrong type cannot fall back: " + key + " " + repr(wrong), bad)
    for label, value, action in (("empty", short, "export"), ("clean", cleaned, "stats"), ("full", full_zero, "clean")):
        bad = copy.deepcopy(value)
        bad["action"] = action
        refuse("wrong cache variant action: " + label, bad)
    for key in ("invalid", "checkedContent"):
        bad = copy.deepcopy(full_zero)
        bad.pop(key)
        refuse("zero full cannot fall back: missing " + key, bad)
    bad = copy.deepcopy(full_zero)
    bad.pop("invalid")
    bad.pop("checkedContent")
    refuse("zero full cannot fall back: missing both verification fields", bad)
    for key in ("paths", "preserved"):
        bad = copy.deepcopy(short)
        bad["action"] = "clean"
        bad[key] = []
        refuse("partial clean cannot fall back: " + key, bad)
    expect(pin == digest(cx), "CX input binary unchanged")
    report = {"format": "cx.cache-contract-tests/1", "ok": True, "system": os.name,
              "work": str(work), "cx": str(cx), "cxSha256": pin, "cxUnchanged": True,
              "schema": str(args.schema.resolve()), "schemaSha256": digest(args.schema),
              "commands": len(records), "checks": len(checks), "contractNegatives": negatives,
              "records": records, "baselineRejected": sum(r["baselineAccepted"] is False for r in records),
              "fixtureInventory": files(project), "compilerOrNetworkUsed": False,
              "environmentScope": "No CX variables inherited; PATH is empty on POSIX, System32 only on Windows; no compiler requested. All clean operations use a new owned absolute project."}
    target = args.out or work / "result.json"
    target.parent.mkdir(parents=True, exist_ok=True)
    target.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print(json.dumps({"ok": True, "commands": len(records), "checks": len(checks), "negativeContracts": len(negatives), "report": str(target), "work": str(work)}))


if __name__ == "__main__":
    main()
