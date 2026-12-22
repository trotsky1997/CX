#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Check local index-add JSON using new metadata-only package/registry fixtures.

No compiler, network, SDK or pre-existing package source is required or edited.
The synthetic package sources, registry and command captures are retained.
"""
import argparse
import copy
import hashlib
import json
import os
from pathlib import Path
import subprocess
import tempfile
import time

from jsonschema import Draft202012Validator

ROOT = Path(__file__).resolve().parents[1]


def digest(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def materials(root):
    paths = [root / "cx.toml", *sorted((root / "src").rglob("*"))]
    return {p.relative_to(root).as_posix(): digest(p) for p in paths if p.is_file()}


def logical_id(document):
    wire = json.dumps(document, sort_keys=True, ensure_ascii=False, separators=(",", ":"))
    return hashlib.sha256(wire.encode("utf-8")).hexdigest()


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--cx", type=Path, required=True)
    ap.add_argument("--tmp", type=Path, default=Path(tempfile.gettempdir()))
    ap.add_argument("--schema", type=Path, default=ROOT / "schema/automation.schema.json")
    ap.add_argument("--baseline-schema", type=Path)
    ap.add_argument("--out", type=Path)
    args = ap.parse_args()
    args.tmp.mkdir(parents=True, exist_ok=True)
    work = Path(tempfile.mkdtemp(prefix="cx-index-edit-", dir=args.tmp.resolve()))
    registry = work / "registry"
    registry.mkdir()
    index_file = registry / "index.json"
    cx = args.cx.resolve(strict=True)
    cx_pin = digest(cx)
    contract = json.loads(args.schema.read_bytes())
    Draft202012Validator.check_schema(contract)
    validator = Draft202012Validator(contract)
    alternatives = {entry["$ref"].split("/")[-1]: Draft202012Validator({"$defs": contract["$defs"], **entry}) for entry in contract["oneOf"]}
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

    def call(cwd, argv, branch, status=0):
        expect(cwd.is_absolute() and cwd.resolve(strict=True).is_relative_to(work), "owned absolute source cwd")
        expect(not cwd.is_symlink() and not index_file.is_symlink(), "no fixture redirect")
        command = [str(cx), "--json", *map(str, argv)]
        start = time.monotonic()
        result = subprocess.run(command, cwd=cwd, env=env, capture_output=True, timeout=30)
        data = json.loads(result.stdout.decode("utf-8"))
        row = {"argv": command, "cwd": str(cwd), "exitCode": result.returncode,
               "stdout": result.stdout.decode("utf-8"), "stderr": result.stderr.decode("utf-8", errors="replace"),
               "response": data, "seconds": time.monotonic() - start,
               "baselineAccepted": baseline.is_valid(data) if baseline else None}
        records.append(row)
        (work / "responses.json").write_text(json.dumps(records, indent=2) + "\n", encoding="utf-8")
        expect(result.returncode == status, "expected exit for " + " ".join(map(str, argv)))
        errors = list(validator.iter_errors(data))
        expect(not errors, "response schema: " + (errors[0].message[:300] if errors else "valid"))
        matches = [name for name, v in alternatives.items() if v.is_valid(data)]
        row["branches"] = matches
        expect(matches == [branch], "unique response branch " + branch)
        return data

    host = call(work, ["--version"], "version")["host"]

    def package(path, name, version, module, answer):
        (path / "src").mkdir(parents=True)
        (path / "cx.toml").write_bytes((f'[package]\nname="{name}"\nversion="{version}"\ncpp=23\nexports=["{module}"]\n').encode("utf-8"))
        (path / "src/library.cppm").write_bytes((f'export module {module};\nexport constexpr int fixture_value(){{return {answer};}}\n').encode("utf-8"))
        return path

    def index():
        return json.loads(index_file.read_bytes())

    def add(cwd, project, *, dry=False, member=None, owner="audit", error=None):
        before = index_file.read_bytes() if index_file.exists() else None
        argv = ["index", "add", "--index-dir", registry, "--owner", owner, "--project", project]
        if dry:
            argv.append("--dry-run")
        if member:
            argv += ["-p", member]
        data = call(cwd, argv, "error" if error else "indexEdit", 1 if error else 0)
        if error:
            expect(data["error"]["code"] == error, "retained metadata error " + error)
        else:
            expect(Path(data["path"]).is_absolute() and Path(data["path"]).resolve() == index_file.resolve(), "response path is actual registry file")
            expect(data["dryRun"] is dry, "dryRun reflects invocation")
        if dry or error:
            expect((index_file.read_bytes() if index_file.exists() else None) == before, "dry/error does not change visible index bytes")
        if not dry and not error:
            expect(data["indexId"] == logical_id(index()), "indexId matches actual logical index")
        return data

    old_source = package(registry / "sources/checkout-v0-1-0", "index-fixture", "0.1.0", "index.fixture", 42)
    old_materials = materials(old_source)
    dry_first = add(old_source, "checkout-v0-1-0", dry=True)
    expect(dry_first["changed"] is True and dry_first["added"] == ["index-fixture@0.1.0"], "new dry-run reports prospective addition")
    expect(not index_file.exists(), "new dry-run does not publish index")
    first = add(old_source, "checkout-v0-1-0")
    expect(first["indexId"] == dry_first["indexId"], "dry-run prospective indexId matches real result")
    old_release = copy.deepcopy(index()["packages"]["index-fixture"]["versions"][0])
    expect(old_release["metadataTarget"] == host, "metadataTarget is actual producer host")
    for dry in (False, True):
        repeat = add(old_source, "checkout-v0-1-0", dry=dry)
        expect(repeat["added"] == [] and repeat["changed"] is False and repeat["indexId"] == first["indexId"], "old version idempotent")
    call(work, ["index", "check", "--index-dir", registry], "indexCheck")
    new_source = package(registry / "sources/checkout-v0-2-0", "index-fixture", "0.2.0", "index.fixture", 43)
    dry_next = add(new_source, "checkout-v0-2-0", dry=True)
    next_result = add(new_source, "checkout-v0-2-0")
    expect(next_result["added"] == ["index-fixture@0.2.0"] and next_result["indexId"] == dry_next["indexId"], "new version with a distinct checkout alias")
    for dry in (False, True):
        expect(add(new_source, "checkout-v0-2-0", dry=dry)["added"] == [], "new version idempotent")
    expect(index()["packages"]["index-fixture"]["versions"][0] == old_release, "old version record preserved")
    monorepo = registry / "sources/fixture-monorepo"
    selected = package(monorepo / "packages/selected-1.0.0", "selected-fixture", "1.0.0", "index.selected", 7)
    other = package(monorepo / "packages/other", "other-fixture", "1.0.0", "index.other", 8)
    (monorepo / "cx.toml").write_bytes(b'[workspace]\ndefault="chosen"\npublish=["chosen","other"]\n[workspace.members]\nchosen="packages/selected-1.0.0"\nother="packages/other"\n')
    preview_selected = add(monorepo, "fixture-monorepo", dry=True, member="chosen")
    selected_result = add(monorepo, "fixture-monorepo", member="chosen")
    expect(selected_result["added"] == ["selected-fixture@1.0.0"] and selected_result["indexId"] == preview_selected["indexId"], "selector indexes only chosen library")
    expect(index()["packages"]["selected-fixture"]["versions"][0]["source"]["path"] == "packages/selected-1.0.0", "workspace member source path retained")
    expect(add(monorepo, "fixture-monorepo", member="chosen")["changed"] is False, "selector idempotent")
    preview_all = add(monorepo, "fixture-monorepo", dry=True)
    all_result = add(monorepo, "fixture-monorepo")
    expect(all_result["added"] == ["other-fixture@1.0.0"] and all_result["indexId"] == preview_all["indexId"], "publish list adds remaining library")
    expect(add(monorepo, "fixture-monorepo")["added"] == [], "publish list idempotent")
    check = call(work, ["index", "check", "--index-dir", registry], "indexCheck")
    expect(check["packages"] == 3 and check["releases"] == 4, "final registry package/version counts")
    collision = package(work / "collision-copy", "index-fixture", "0.1.0", "index.fixture", 99)
    add(collision, "checkout-v0-1-0", error="immutable")
    add(old_source, "invalid.checkout", error="index")
    add(old_source, "checkout-v0-1-0", owner="other", error="owner")
    add(old_source, "renamed-checkout", error="immutable")
    expect(materials(old_source) == old_materials, "original synthetic0.1 source bytes preserved")
    expect(index()["packages"]["index-fixture"]["versions"][0] == old_release, "original synthetic0.1 release remains exact")
    final = index()
    for pkg in final["packages"].values():
        for release in pkg["versions"]:
            expect(release["metadataTarget"] == host, "all metadataTarget values preserve producer host")
    negatives = []

    def refuse(label, value):
        expect(not validator.is_valid(value), "contract negative " + label)
        negatives.append(label)

    for key in contract["$defs"]["indexEdit"]["required"]:
        bad = copy.deepcopy(first)
        bad.pop(key)
        refuse("missing " + key, bad)
    for key, wrong in (("schema", "1"), ("schema", True), ("format", "cx-index-check/1"),
                       ("path", ""), ("path", 7), ("added", "index-fixture@0.1.0"),
                       ("added", [1]), ("added", ["bad"]), ("added", ["fixture@01.0.0"]),
                       ("changed", "true"), ("changed", 1), ("dryRun", "false"), ("dryRun", 0),
                       ("indexId", "f" * 63), ("indexId", "Z" * 64), ("indexId", 7)):
        bad = copy.deepcopy(first)
        bad[key] = wrong
        refuse("wrong " + key + " " + repr(wrong), bad)
    bad = copy.deepcopy(first)
    bad["added"] *= 2
    refuse("duplicate added release", bad)
    for changed, added in ((True, []), (False, ["index-fixture@0.1.0"])):
        bad = copy.deepcopy(first)
        bad.update(changed=changed, added=added)
        refuse("changed disagrees with added", bad)
    for sample in (first, repeat, dry_next):
        extra = copy.deepcopy(sample)
        extra["futureMetadata"] = {"schema": 2}
        expect(validator.is_valid(extra), "unknown additive field accepted")
    expect(cx_pin == digest(cx), "CX binary input unchanged")
    report = {"format": "cx.index-edit-contract-tests/1", "ok": True, "system": os.name,
              "host": host, "work": str(work), "cx": str(cx), "cxSha256": cx_pin,
              "schema": str(args.schema.resolve()), "schemaSha256": digest(args.schema),
              "commands": len(records), "checks": len(checks), "contractNegatives": negatives,
              "baselineRejected": sum(r["baselineAccepted"] is False for r in records),
              "records": records, "finalIndex": final, "oldSourceFiles": old_materials,
              "sourceInventory": {p.relative_to(registry / "sources").as_posix(): digest(p) for p in sorted((registry / "sources").rglob("*")) if p.is_file()},
              "oldSourceAndReleaseUnchanged": True, "cxUnchanged": True,
              "compilerOrNetworkRequired": False,
              "environmentScope": "No CX variables inherited; POSIX PATH empty, Windows PATH System32 only; metadata operations on a new owned registry."}
    output = args.out or work / "result.json"
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print(json.dumps({"ok": True, "commands": len(records), "checks": len(checks), "negativeContracts": len(negatives), "report": str(output), "work": str(work)}))


if __name__ == "__main__":
    main()
