#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Canonical local workspace/model/lock user dogfood on actual CX and Native SDK."""
import argparse
import json
import os
from pathlib import Path
import shutil
import tempfile
import time

from s01_native_first_dogfood_cli import absolute, policy_ok, safety_report
from s15_native_sdk_trace import step
from s22_native_workspace_trace import MEMBERS, workspace_trace

WORK_FIELDS = (
    "ancestorProbes", "manifestReads", "manifestFiles", "manifestBytes", "manifestNodes",
    "manifestReuses", "packageEvaluations", "packageCacheHits", "workspaceAliases",
    "aliasIdentityChecks", "manifestDirectoryEntries", "patternDirectories",
    "patternCompiles", "patternMatches", "patternEntries", "patternStepBudgetReserved", "elapsedNs",
)


def config_work(report, workspace):
    assert report["format"] == "cx-config-check/1" and report["status"] == "valid" and report["target"] == "linux-x64", report
    assert {row["alias"] for row in report["packages"]} == MEMBERS
    assert all(row["cpp"] == 26 and row["name"] == row["alias"] for row in report["packages"])
    work = report["work"]
    assert all(type(work.get(key)) is int and work[key] >= 0 for key in WORK_FIELDS), work
    files = [workspace / "cx.toml", *(workspace / name / "cx.toml" for name in sorted(MEMBERS))]
    assert work["manifestFiles"] == len(files) and work["manifestReads"] == len(files), work
    assert work["manifestBytes"] == sum(file.stat().st_size for file in files), (work, files)
    assert work["workspaceAliases"] == len(MEMBERS) and work["packageEvaluations"] == len(MEMBERS), work
    assert 0 < work["manifestNodes"] <= 262144 and 0 < work["ancestorProbes"] <= 256, work
    assert work["aliasIdentityChecks"] == len(MEMBERS) and work["patternCompiles"] == work["patternMatches"] == work["patternStepBudgetReserved"] == 0, work
    return work


def checked_lock(lock):
    data = json.loads(lock.read_text())
    assert data["format"] == 1 and isinstance(data["requests"], dict), data
    selections = [row for row in data["requests"].values() if row.get("roots")]
    actual = {tuple(row["roots"]) for row in selections}
    assert all((name,) in actual for name in MEMBERS), actual
    assert any(set(root) == MEMBERS for root in actual), actual
    for row in selections:
        assert row["schema"] == 1 and isinstance(row["packages"], dict), row
        if len(row["roots"]) == 1:
            member = row["roots"][0]
            assert set(row["packages"]) == {member}, row
    # Preserve actual selected context/lock bytes, not a reconstructed hash.
    return {"requests": len(selections), "roots": [list(root) for root in sorted(actual)]}


def require_error(result, code, fragment=None):
    assert result.returncode != 0, result
    failure = json.loads(result.stdout)
    error = failure["error"]
    assert error["code"] == code, failure
    if fragment is not None:
        assert fragment in json.dumps(error), failure
    return failure


def require_model_error(result, code, fragment):
    assert result.returncode != 0, result
    failure = json.loads(result.stdout)
    assert failure["format"] == "cx-config-check/1" and failure["status"] == "invalid", failure
    assert any(row["code"] == code and fragment in json.dumps(row) for row in failure["diagnostics"]), failure
    return failure


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--cx", type=Path, required=True)
    p.add_argument("--cxc", type=Path, required=True)
    p.add_argument("--work", type=Path)
    p.add_argument("--receipts", type=Path)
    p.add_argument("--strace", default="strace")
    args = p.parse_args()
    cx, driver = args.cx.resolve(), args.cxc.resolve()
    fixture = Path(__file__).resolve().parent / "fixtures/s22-native-workspace"
    receipts = args.receipts.resolve() if args.receipts else None
    if receipts:
        receipts.mkdir(parents=True, exist_ok=True)
    if args.work:
        args.work.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="s22-native-workspace-", dir=args.work) as tmp:
        root = Path(tmp).resolve()
        shutil.copytree(fixture, root, dirs_exist_ok=True)
        workspace, caller = root / "workspace", root / "caller"
        manifest, lock = workspace / "cx.toml", workspace / "cx.lock"
        env = {**os.environ, "CX_CXC": str(driver), "NO_COLOR": "1", "LC_ALL": "C"}
        actions = []
        started = time.monotonic()

        def invoke(label, arguments, expected, members=(), links=0, apps=(), explicit=True, manifest_path=None):
            cwd = caller if explicit else workspace
            before = time.monotonic()
            argv = [cx]
            if explicit:
                argv += ["--manifest-path", manifest if manifest_path is None else manifest_path]
            argv += arguments
            result, records = step(label, args.strace, argv, cwd, env, receipts)
            assert (result.returncode == expected if expected is not None else result.returncode != 0), (label, result)
            trace = workspace_trace(records, driver, workspace, cwd, list(members), links, list(apps))
            actions.append({"step": label, "nativeCompiles": len(trace["compiles"]), "internalLinks": len(trace["links"]),
                            "targetRuns": len(trace["apps"]), "elapsedSeconds": time.monotonic() - before})
            assert not (caller / ".cx").exists() and not (caller / "cx.lock").exists()
            if links:
                for item in trace["compiles"]:
                    assert item["object"].read_bytes()[:4] == b"\x7fELF"
                    policy, summary, diagnostics = safety_report(item["sidecar"])
                    assert policy_ok(policy, summary) and not diagnostics and summary["objectBytes"] == item["object"].stat().st_size
            return result, trace

        # All metadata/model routes are canonical grouped commands.
        checked, _ = invoke("workspace-config",
            ["project", "config", "--check", "--workspace", "--target", "linux-x64", "--json"], 0)
        model_work = config_work(json.loads(checked.stdout), workspace)
        member_manifest = workspace / "chosen-app/cx.toml"
        child_check, _ = invoke("member-config", ["project", "config", "--check", "--json"], 0,
                                manifest_path=member_manifest)
        child = json.loads(child_check.stdout)
        assert child["status"] == "valid" and [row["alias"] for row in child["packages"]] == ["chosen-app"], child
        child_work = child["work"]
        assert child_work["manifestFiles"] == 2 and child_work["manifestReads"] == 2 and child_work["manifestReuses"] >= 1
        assert child_work["manifestBytes"] == manifest.stat().st_size + member_manifest.stat().st_size
        assert child_work["packageEvaluations"] == 1 and child_work["workspaceAliases"] == len(MEMBERS)
        metadata, _ = invoke("selected-metadata", ["project", "metadata", "-p", "chosen-app", "--json"], 0)
        meta = json.loads(metadata.stdout)
        assert Path(meta["root"]).resolve() == workspace and meta["current"] == "default-app", meta
        assert set(meta["packages"]) == {"chosen-app"}, meta
        assert meta["packages"]["chosen-app"]["name"] == "chosen-app"
        plan, _ = invoke("selected-plan", ["project", "plan", "-p", "chosen-app", "--offline",
                                            "--target", "linux-x64", "--json"], 0, explicit=False)
        model = json.loads(plan.stdout)
        assert model["target"] == "linux-x64" and model["roots"] == ["chosen-app"] and set(model["packages"]) == {"chosen-app"}, model

        missing, _ = invoke("missing-lock", ["run", "-p", "chosen-app", "--offline", "--locked", "--json"], None)
        require_error(missing, "locked")
        assert not lock.exists()
        locked, _ = invoke("lock-local-workspace", ["--json", "lock", "--workspace", "--dev", "--offline"], 0)
        assert lock.is_file()
        current_lock = lock.read_bytes()
        lock_model = checked_lock(lock)

        # Implicit root chooses the declared default, explicit selector reaches
        # the other real app from an unrelated caller without compiling it.
        invoke("default-member-run", ["run", "--offline", "--locked", "-j1"], 17,
               members=("default-app",), links=1, apps=("default-app",))
        built, chosen = invoke("chosen-member-build", ["build", "-p", "chosen-app", "--offline", "--locked", "--json", "-j1"],
                               0, members=("chosen-app",), links=1)
        build = json.loads(built.stdout).get("data", json.loads(built.stdout))
        assert set(build["outputs"]) == {"chosen-app"} and build["plan"]["roots"] == ["chosen-app"], build
        executable = absolute(build["outputs"]["chosen-app"], workspace)
        assert executable.is_file() and executable.is_relative_to(workspace)
        invoke("chosen-member-run", ["run", "-p", "chosen-app", "--offline", "--locked", "-j1"], 42,
               members=("chosen-app",), links=1, apps=("chosen-app",))
        invoke("member-manifest-run", ["run", "--offline", "--locked", "-j1"], 42,
               members=("chosen-app",), links=1, apps=("chosen-app",), manifest_path=member_manifest)
        assert lock.read_bytes() == current_lock

        chosen_manifest = workspace / "chosen-app/cx.toml"
        original_manifest = chosen_manifest.read_bytes()
        source = workspace / "chosen-app/main.cpp"
        original_source = source.read_bytes()
        prior_app = executable.read_bytes()
        refused = {}
        for label, command, error, fragment in (
                ("unknown-member", ["run", "-p", "absent", "--offline", "--locked", "--json"], "member", "absent"),
                ("unsupported-target", ["run", "-p", "chosen-app", "--target", "windows-x64-gnu", "--offline", "--json"], "blocked", "windows-x64-gnu")):
            result, _ = invoke(label, command, None)
            refused[label] = require_error(result, error, fragment)
            assert executable.read_bytes() == prior_app and lock.read_bytes() == current_lock

        # A physically malformed lock is refused, not repaired or replaced.
        lock.write_bytes(b"{")
        malformed, _ = invoke("malformed-lock", ["run", "-p", "chosen-app", "--offline", "--locked", "--json"], None)
        refused["malformed-lock"] = require_error(malformed, "lock")
        assert lock.read_bytes() == b"{" and executable.read_bytes() == prior_app
        lock.write_bytes(current_lock)
        invoke("malformed-lock-restored", ["run", "-p", "chosen-app", "--offline", "--locked", "-j1"], 42,
               members=("chosen-app",), links=1, apps=("chosen-app",))

        # A same-path manifest version mutation invalidates the exact lock
        # context; it cannot silently rebuild or rewrite the lock.
        chosen_manifest.write_bytes(original_manifest.replace(b'0.1.0', b'0.2.0'))
        stale, _ = invoke("changed-lock-context", ["run", "-p", "chosen-app", "--offline", "--locked", "--json"], None)
        refused["changed-lock-context"] = require_error(stale, "locked")
        assert executable.read_bytes() == prior_app and lock.read_bytes() == current_lock
        chosen_manifest.write_bytes(original_manifest)
        invoke("lock-restored", ["run", "-p", "chosen-app", "--offline", "--locked", "-j1"], 42,
               members=("chosen-app",), links=1, apps=("chosen-app",))

        original_root_manifest = manifest.read_bytes()
        manifest.write_bytes(original_root_manifest.replace(b'chosen-app = "chosen-app"', b'chosen-app = "default-app"'))
        duplicate, _ = invoke("duplicate-member-location", ["project", "config", "--check", "--workspace", "--json"], None)
        refused["duplicate-member-location"] = require_model_error(duplicate, "alias", "same package")
        manifest.write_bytes(original_root_manifest)
        chosen_manifest.write_bytes(original_manifest.replace(b"cpp = 26", b'cpp = "invalid-edition"'))
        bad_model, _ = invoke("invalid-member-model", ["project", "config", "--check", "--workspace", "--json"], None)
        invalid_model = require_model_error(bad_model, "toml", "cpp")
        assert any(row.get("code") == "toml" and row.get("line") == 4 and
                   Path(row["file"]).resolve() == chosen_manifest
                   for row in invalid_model["diagnostics"]), invalid_model
        refused["invalid-member-model"] = invalid_model
        chosen_manifest.write_bytes(original_manifest)
        invoke("model-restored", ["run", "-p", "chosen-app", "--offline", "--locked", "-j1"], 42,
               members=("chosen-app",), links=1, apps=("chosen-app",))

        # Old flat route must not silently dispatch to the canonical action.
        legacy, _ = invoke("retired-flat-config", ["config", "--check", "--json"], None, explicit=False)
        refused["retired-flat-config"] = {"output": legacy.stdout + legacy.stderr}

        source.write_bytes((fixture / "changes/unsafe-chosen.cpp").read_bytes())
        unsafe, attempted = invoke("unsafe-source", ["run", "-p", "chosen-app", "--offline", "--locked", "--json", "-j1"],
                                   None, members=("chosen-app",))
        unsafe_doc = json.loads(unsafe.stdout)
        assert any(row["code"] == "CXN1003" and absolute(row["source"], workspace) == source and row["line"] == 4
                   for row in unsafe_doc["diagnostics"]), unsafe_doc
        assert not attempted["compiles"][0]["object"].exists() and not attempted["compiles"][0]["sidecar"].exists()
        assert executable.read_bytes() == prior_app and lock.read_bytes() == current_lock
        refused["unsafe-source"] = unsafe_doc
        source.write_bytes(original_source)
        invoke("source-restored", ["run", "-p", "chosen-app", "--offline", "--locked", "-j1"], 42,
               members=("chosen-app",), links=1, apps=("chosen-app",))

        def test_run(label, expect):
            result, _ = invoke(label, ["test", "-p", "unit-test", "--offline", "--locked", "--json", "-j1"],
                               0 if expect == 0 else 1, members=("unit-test",), links=1, apps=("unit-test",))
            report = json.loads(result.stdout)
            assert set(report["cases"]) == {"unit-test/scalar-contract"}, report
            assert report["cases"]["unit-test/scalar-contract"]["status"] == expect, report
            assert (report["passed"], report["failed"], report["skipped"]) == ((1, 0, 0) if expect == 0 else (0, 1, 0)), report
            return report

        test_good = test_run("test-selected", 0)
        test_src = workspace / "unit-test/main.cpp"
        original_test = test_src.read_bytes()
        test_src.write_bytes((fixture / "changes/failing-unit.cpp").read_bytes())
        test_bad = test_run("test-real-failure", 7)
        test_src.write_bytes(original_test)
        test_restored = test_run("test-restored", 0)
        assert lock.read_bytes() == current_lock

        output = {"modelWork": model_work, "memberModelWork": child_work, "lockModel": lock_model, "selectedPlan": model,
                  "refusals": refused, "test": {"accepted": test_good, "failed": test_bad, "restored": test_restored},
                  "actualDefaultExit": 17, "actualSelectedExit": 42, "elapsedSeconds": time.monotonic() - started,
                  "observedWork": {"steps": actions, **{key: sum(row[key] for row in actions)
                   for key in ("nativeCompiles", "internalLinks", "targetRuns")}}}
        if receipts:
            (receipts / "observation.json").write_text(json.dumps(output, indent=2))
        print(json.dumps(output, ensure_ascii=False))


if __name__ == "__main__":
    main()
