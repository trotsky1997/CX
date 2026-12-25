#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Windows long-path source transfer and ordinary offline user build regression.

Creates its own indexed source package and offline bundle. The selected cache file
exceeds 260 characters in the long cases; shortening only the staging location is
not sufficient. All projects are ordinary, well-defined C++ programs. A baseline
mode records the known Windows restore rejection without exercising empty-path
deletion. POSIX can run the same source-transfer cases as an unchanged-platform
control; that does not validate the Windows API implementation.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import time


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def contents(root):
    return {p.relative_to(root).as_posix(): digest(p)
            for p in root.rglob("*") if p.is_file() and not p.is_symlink()}


def require(value, message):
    if not value:
        raise RuntimeError(message)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cx", type=Path, required=True)
    parser.add_argument("--cxc", type=Path, help="actual CXC used for cold user builds")
    parser.add_argument("--work", type=Path, help="new isolated arena, retained after the run")
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--schema", action="store_true")
    parser.add_argument("--expect-old-failure", action="store_true")
    parser.add_argument("--restore-only", action="store_true")
    parser.add_argument("--max-build-root-chars", type=int,
                        help="explicit build-only bound; source restore/check still covers every root")
    args = parser.parse_args()
    require(not args.expect_old_failure or os.name == "nt", "the baseline rejection is Windows-specific")
    cx = args.cx.resolve(strict=True)
    cxc = args.cxc.resolve(strict=True) if args.cxc else None
    require(args.restore_only or cxc is not None, "cold build checks need --cxc")
    if args.work:
        arena = args.work.resolve()
        require(not arena.exists(), "--work must be a new directory")
        arena.mkdir(parents=True)
    else:
        arena = Path(tempfile.mkdtemp(prefix="cx_longpaths_"))
    require(len(str(arena)) < 135, "use a short arena parent; long project roots are created explicitly")
    env = {k: os.environ[k] for k in ("SystemRoot", "WINDIR") if k in os.environ}
    private_tmp = arena / "tmp"
    private_tmp.mkdir()
    env.update(PATH=(str(Path(os.environ["SystemRoot"]) / "System32") if os.name == "nt" else "/usr/bin:/bin"), TEMP=str(private_tmp),
               TMP=str(private_tmp), TMPDIR=str(private_tmp), NO_COLOR="1",
               CX_SDK_STORE=str(arena / "sdks"), CX_TARGET_STORE=str(arena / "targets"),
               CX_INDEX=str(arena / "unavailable-index"),
               CX_SOURCE_ROOT=str(arena / "unavailable-sources"),
               HTTPS_PROXY="http://127.0.0.1:1", ALL_PROXY="http://127.0.0.1:1",
               SOURCE_DATE_EPOCH="1797120000", TZ="UTC", LC_ALL="C", LANG="C")
    if cxc:
        env["CX_CXC"] = str(cxc)
        if os.name != "nt":
            env["LD_LIBRARY_PATH"] = str(cxc.parents[1] / "lib64")
    producer_before = {str(p): digest(p) for p in [cx, *([cxc] if cxc else [])]}
    report = {"format": "cx.windows-long-path-tests/1", "ok": False, "platform": os.name, "arena": str(arena),
              "baselineMode": args.expect_old_failure, "restoreOnly": args.restore_only,
              "coldBuildRootLimitChars": args.max_build_root_chars,
              "producerBefore": producer_before, "calls": [], "checks": [], "cases": []}
    validator = None
    if args.schema:
        from jsonschema import Draft202012Validator
        source = Path(__file__).resolve().parents[1]
        schema = json.loads((source / "schema/automation.schema.json").read_bytes())
        Draft202012Validator.check_schema(schema)
        validator = Draft202012Validator(schema)

    def save():
        args.out.parent.mkdir(parents=True, exist_ok=True)
        args.out.write_text(json.dumps(report, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")

    def check(value, label):
        report["checks"].append({"name": label, "ok": bool(value)})
        save()
        require(value, label)

    def call(label, cwd, *argv, expected=0):
        command = [str(cx), *map(str, argv), "--json"]
        print(label, flush=True)
        started = time.monotonic()
        result = subprocess.run(command, cwd=cwd, env=env, capture_output=True,
                                text=True, encoding="utf-8", errors="strict", timeout=300)
        row = {"label": label, "argv": command, "cwd": str(cwd), "exitCode": result.returncode,
               "seconds": round(time.monotonic() - started, 3), "stdout": result.stdout,
               "stderr": result.stderr}
        report["calls"].append(row)
        try:
            row["response"] = json.loads(result.stdout)
            if validator:
                validator.validate(row["response"])
                row["schemaValidated"] = True
        finally:
            save()
        check(result.returncode == expected, label + " expected status")
        check("\\\\?\\" not in result.stdout and "//?/" not in result.stdout,
              label + " retains logical paths in public JSON")
        return row["response"]

    try:
        # Source inventory exactly follows the native index metadata + src protocol.
        snapshot = arena / "snapshot"
        package = snapshot / "sources/longlib"
        (package / "src/cx/core").mkdir(parents=True)
        (package / "cx.toml").write_text(
            '[package]\nname="longlib"\nversion="1.0.0"\ncpp=23\n'
            'consumer-cpp=[23,26,29]\nexports=["longlib"]\n[safety]\nmode="strict"\n',
            encoding="utf-8")
        (package / "LICENSE").write_text("Self-contained CX regression fixture.\n", encoding="utf-8")
        (package / "src/cx/core/bounded.hpp").write_text(
            '#pragma once\nnamespace longlib_detail { inline constexpr int answer=42; }\n',
            encoding="utf-8")
        (package / "src/longlib.cppm").write_text(
            'module;\n#include "cx/core/bounded.hpp"\nexport module longlib;\n'
            'export int longlib_value() { return longlib_detail::answer; }\n', encoding="utf-8")
        inventory = {p.relative_to(package).as_posix(): digest(p)
                     for p in package.rglob("*") if p.is_file()}
        source_sha = hashlib.sha256(json.dumps(inventory, sort_keys=True,
                                              separators=(",", ":")).encode()).hexdigest()
        index = {"format": "cx-index/1", "packages": {"longlib": {"owner": "cx", "versions": [{
            "version": "1.0.0", "source": {"project": "longlib", "path": ".", "sha256": source_sha},
            "dependencies": {}, "exports": ["longlib"], "cpp": 23,
            "metadataTarget": "windows-x64-gnu" if os.name == "nt" else "linux-x64"}]}}}
        (snapshot / "index.json").write_text(json.dumps(index, indent=2) + "\n", encoding="utf-8")
        origin = arena / "origin"
        (origin / "src").mkdir(parents=True)
        (origin / "cx.toml").write_text('[package]\nname="client"\nversion="1.0.0"\ncpp=29\n'
                                        '[safety]\nmode="strict"\n', encoding="utf-8")
        (origin / "src/main.cpp").write_text('import longlib;\nint main() { return longlib_value()==42 ? 0 : 1; }\n', encoding="utf-8")
        call("create-pinned-source-lock", origin, "add", "longlib", "--index-dir", snapshot, "--offline")
        lock_bytes = (origin / "cx.lock").read_bytes()
        bundle = arena / "bundle"
        exported = call("export-offline-source-bundle", origin, "pkg", "fetch", "--all-locked", "--offline", "--out", bundle)
        check(exported["bundleSha256"] == digest(bundle / "bundle.json"), "bundle record pin")
        bundle_before = contents(bundle)
        snapshot.rename(arena / "snapshot-disabled")
        check(not snapshot.exists(), "original registry snapshot unavailable before replay")
        report["sourceSha256"] = source_sha
        report["bundleSha256"] = digest(bundle / "bundle.json")

        for label, target_chars in [("ordinary", len(str(arena)) + 8), ("stage-long", 150),
                                     ("cache-long", 180), ("deeper-cache", 225)]:
            suffix = " 用户"
            leaf = "p" * (target_chars - len(str(arena)) - 1 - len(suffix)) + suffix
            app = arena / leaf
            check(len(str(app)) == target_chars and len(leaf) <= 255, label + " legal explicit project length")
            shutil.copytree(origin, app, ignore=shutil.ignore_patterns(".cx"))
            cache_file = app / ".cx/store" / source_sha / "src/cx/core/bounded.hpp"
            expected_staged = app / ".cx" / (".cx-locked-" + "n" * 24) / source_sha / "src/cx/core/bounded.hpp"
            item = {"name": label, "root": str(app), "rootChars": target_chars,
                    "cacheFileChars": len(str(cache_file)), "stagingFileChars": len(str(expected_staged))}
            report["cases"].append(item)
            old_failure = args.expect_old_failure and label != "ordinary"
            result = call(label + "-restore", app, "pkg", "fetch", "--all-locked", "--offline", "--from", bundle,
                          expected=1 if old_failure else 0)
            if old_failure:
                check(result.get("error", {}).get("code") == "index", label + " reproduces baseline index rejection")
                check(not cache_file.exists(), label + " baseline did not publish a partly restored store")
                item["baselineRejected"] = True
            else:
                check(result["counts"]["restored"] == 1, label + " source actually restored")
                check(contents(cache_file.parents[3]) == inventory, label + " exact source inventory restored")
                call(label + "-check", app, "pkg", "fetch", "--all-locked", "--offline", "--check")
                build_requested = not args.restore_only and (
                    args.max_build_root_chars is None or target_chars <= args.max_build_root_chars)
                item["coldBuildRequested"] = build_requested
                if build_requested:
                    built = call(label + "-cold-build", app, "build", "--locked", "--offline", "--rebuild", "-j1")
                    check(built["compiled"] == len(built["units"]) and built["compiled"] >= 2 and built["cached"] == 0,
                          label + " actual cold user and dependency compilation")
                    check(all("-std=c++29" in u["arguments"] and "-fcx-safety=strict" in u["arguments"] for u in built["units"]),
                          label + " actual C++29 Strict argv")
                    call(label + "-run", app, "run", "--locked", "--offline", "-j1")
                elif not args.restore_only:
                    item["coldBuildBoundary"] = "not requested beyond explicit root-character bound; no claim of deeper linker support"
                if label in {"cache-long", "deeper-cache"}:
                    replay_copy = arena / (label + "-reexport")
                    copied = call(label + "-copy-restored-source", app, "pkg", "fetch", "--all-locked", "--offline", "--out", replay_copy)
                    check(copied["bundleSha256"] == report["bundleSha256"] and contents(replay_copy) == bundle_before,
                          label + " actual copy from long restored cache reproduces exact source bundle")
                item["restored"] = True
            check((app / "cx.lock").read_bytes() == lock_bytes, label + " logical lock unchanged")

        if not args.expect_old_failure:
            check(report["cases"][2]["cacheFileChars"] > 260 and report["cases"][3]["cacheFileChars"] > 260,
                  "final source cache paths, not only temporary stages, exceed260")
            cold = arena / ("q" * (180 - len(str(arena)) - 1))
            shutil.copytree(origin, cold, ignore=shutil.ignore_patterns(".cx"))
            keep = cold / ".cx/store/unrelated/user-data.txt"
            keep.parent.mkdir(parents=True)
            keep.write_text("keep independent user bytes\n", encoding="utf-8")
            bad = arena / "bad-bundle"
            shutil.copytree(bundle, bad)
            damaged = bad / "store" / source_sha / "src/cx/core/bounded.hpp"
            damaged.write_bytes(damaged.read_bytes() + b"// changed transfer\n")
            old_state = contents(cold)
            blocked = call("damaged-transfer-atomic-rejection", cold, "pkg", "fetch", "--all-locked", "--offline", "--from", bad, expected=1)
            check(blocked["status"] == "blocked" and blocked["counts"]["damaged"] == 1,
                  "damaged transfer is structured blocked")
            check(contents(cold) == old_state, "rejected transfer preserves old store and lock byte-for-byte")
            good = call("valid-transfer-into-existing-store", cold, "pkg", "fetch", "--all-locked", "--offline", "--from", bundle)
            check(good["counts"]["restored"] == 1 and keep.read_text() == "keep independent user bytes\n",
                  "valid long-path insertion preserves unrelated existing state")
            target = cold / ".cx/store" / source_sha / "src/cx/core/bounded.hpp"
            target.write_bytes(target.read_bytes() + b"// local modification\n")
            old_state = contents(cold)
            blocked = call("damaged-existing-cache-atomic-rejection", cold, "pkg", "fetch", "--all-locked", "--offline", "--from", bundle, expected=1)
            check(blocked["status"] == "blocked" and contents(cold) == old_state,
                  "damaged existing cache is never silently replaced")

        check(contents(bundle) == bundle_before, "input bundle unchanged")
        report["producerAfter"] = {p: digest(Path(p)) for p in producer_before}
        check(report["producerAfter"] == producer_before, "producers unchanged")
        report["ok"] = True
    except BaseException as error:
        report["failure"] = repr(error)
        raise
    finally:
        report["callCount"] = len(report["calls"])
        report["checkCount"] = len(report["checks"])
        save()
    print(json.dumps({k: report[k] for k in ("ok", "baselineMode", "callCount", "checkCount", "arena")}, ensure_ascii=False))


if __name__ == "__main__":
    main()
