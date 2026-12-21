#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copied from outputs/CX/tests/analysis_headers_upgrade.py; source SHA-256 be76e0e8ca8fb12ba44531562d8105fdc3573c759c3f7db9ef518ea73e0fe702.
"""Reject legacy header-poisoned facts after switching to a repaired CX binary."""
import argparse
import hashlib
import importlib.util
import json
from pathlib import Path
import sys
import tempfile
from types import SimpleNamespace

sys.dont_write_bytecode = True
_helper = importlib.util.spec_from_file_location(
    "_cx_analysis_headers_fixture", Path(__file__).with_name("analysis_headers.py"))
headers = importlib.util.module_from_spec(_helper)
sys.modules[_helper.name] = headers
_helper.loader.exec_module(headers)


def digest(file):
    return hashlib.sha256(file.read_bytes()).hexdigest()


class PoisonRetained(Exception):
    """Stop before the old fixture's forced control would repair its cache."""


class Upgrade(headers.Suite):
    def __init__(self, args, root):
        # Historical v1 responses cannot satisfy the repaired v2 schema. The
        # poison stage checks its declared shape and actual behavior below.
        old = SimpleNamespace(cx=args.poison_with, clang=args.clang, validate=False)
        super().__init__(old, root)
        self.validate_new = args.validate
        self.final_cx = args.cx.resolve(strict=True)
        self.poison_cx = self.cx
        self.poison_sha = self.cx_sha
        self.capture = True
        self.poison = None
        self.upgrade_response = None
        self.first_cached_response = None
        self.before_upgrade = 0

    def run(self, *arguments, **kwargs):
        if self.capture and "--rebuild" in arguments:
            raise PoisonRetained()
        if self.capture and not self.commands and arguments[0] == "inspect":
            arguments = ("inspect", "--save", "legacy", *arguments[1:])
        return super().run(*arguments, **kwargs)

    def upgrade(self):
        # Reuse the exact ordinary-header fixture, stopping after its natural
        # warm false hit. Do not insert or fabricate cache records ourselves.
        try:
            super().exercise()
        except PoisonRetained:
            pass
        else:
            raise AssertionError("old poison capture did not reach the retention point")
        self.check(len(self.commands) == 4, "legacy tool produced the four expected poison stages")
        first, during, cached, warm = self.commands
        self.check(first["response"].get("schema") == 1 and
                   first["response"].get("contextSchema") == 1 and
                   "inputValidation" not in first["response"],
                   "legacy capture declares the historical protocol without claiming v2 validation")
        old_build = headers.record(self.project, "build")
        event = self.observed["firstEvents"][0]
        original_key = next(unit["key"] for unit in event["build"]["units"]
                            if unit["source"].endswith("/main.cpp"))
        warm_key = next(unit["key"] for unit in old_build["units"]
                        if unit["source"].endswith("/main.cpp"))
        self.check(first["exitCode"] == 0 and headers.signatures(first["response"]) == ["int (char)"]
                   and cached["exitCode"] == 0 and
                   headers.cached_signatures(cached["response"]) == ["int (char)"] and
                   cached["response"].get("freshness", {}).get("status") == "recorded-inputs-match"
                   and warm["exitCode"] == 0 and headers.signatures(warm["response"]) == ["int (char)"]
                   and warm["response"].get("index") == {"analyzed": 0, "reused": 1}
                   and original_key == warm_key,
                   "legacy CX naturally retains header B facts under the header A action")
        self.check(digest(self.project / "api.hpp") == self.observed["headerASha256"] and
                   digest(self.project / "main.cpp") == self.observed["originalSourceSha256"],
                   "the poisoned project is restored to header A before changing binaries")
        self.poison = {
            "format": "cx.header-poison-capture/1", "cxSha256": self.poison_sha,
            "confirmed": True, "responses": list(self.commands),
            "facts": headers.records(self.project, "facts/%"),
            "semantic": headers.record(self.project, "latest/semantic"),
            "baseline": headers.record(self.project, "semantic/legacy"),
            "originalActionKey": original_key, "retainedActionKey": warm_key,
            "headerASha256": self.observed["headerASha256"],
            "headerBSha256": self.observed["headerBSha256"],
            "sourceSha256": self.observed["originalSourceSha256"],
        }
        worker = "cx-clang-worker.exe" if sys.platform == "win32" else "cx-clang-worker"
        self.check(digest(self.poison_cx.parent / worker) == digest(self.final_cx.parent / worker),
                   "the upgrade comparison keeps the same Clang worker identity")
        self.capture = False
        self.before_upgrade = len(self.commands)
        self.cx, self.cx_sha = self.final_cx, digest(self.final_cx)
        if self.validate_new:
            from jsonschema import Draft202012Validator
            schema = json.loads((headers.ROOT / "schema/automation.schema.json").read_bytes())
            Draft202012Validator.check_schema(schema)
            self.validate = Draft202012Validator(schema)
        # Keep the project, wrapper, source, flags and worker identity exactly
        # the same. A rebuild flag would hide a broken upgrade transition.
        blocked = self.run("query", "calls", "target", "--cached", "--require-match", cached=True)
        self.first_cached_response = blocked
        self.check(blocked["exitCode"] == 1 and
                   blocked["response"].get("error", {}).get("code") == "inspect" and
                   "Refresh" in blocked["response"]["error"]["message"] and
                   headers.cached_signatures(blocked["response"]) == [],
                   "upgraded cached query requires refresh before exposing legacy B facts", blocked)
        fresh = self.run("inspect", "--compiler", "clang", "-j", "1")
        self.upgrade_response = fresh
        self.check(fresh["exitCode"] == 0 and headers.signatures(fresh["response"]) == ["int (long)"]
                   and fresh["response"].get("index", {}).get("analyzed") == 1,
                   "upgraded CX recollects header A instead of accepting legacy B facts", fresh)
        self.check(fresh["response"].get("inputValidation", {}).get("factsProtocol") == 2,
                   "new observations declare validated-input protocol v2", fresh)
        baseline = self.run("diff", "--semantic", "--since", "legacy",
                            "--compiler", "clang", "-j", "1")
        self.check(baseline["exitCode"] == 1 and
                   baseline["response"].get("error", {}).get("code") == "diff" and
                   "Recapture" in baseline["response"]["error"]["message"] and
                   headers.record(self.project, "semantic/legacy") == self.poison["baseline"],
                   "legacy named baseline requests recapture without being overwritten", baseline)
        cached = self.run("query", "calls", "target", "--cached", "--require-match", cached=True)
        self.check(cached["exitCode"] == 0 and
                   headers.cached_signatures(cached["response"]) == ["int (long)"],
                   "cached queries after upgrade return newly established A facts", cached)
        warm = self.run("inspect", "--compiler", "clang", "-j", "1")
        self.check(warm["exitCode"] == 0 and headers.signatures(warm["response"]) == ["int (long)"]
                   and warm["response"].get("index") == {"analyzed": 0, "reused": 1},
                   "new evidence can be reused without resurrecting the old B cache", warm)
        self.check(digest(self.poison_cx) == self.poison_sha and digest(self.final_cx) == self.cx_sha,
                   "both CX tool binaries remained unchanged")

    def result(self, ok, error=None):
        return {"format": "cx.analysis-header-upgrade-tests/1", "ok": ok, "error": error,
                "cxSha256": self.cx_sha, "poisonCxSha256": self.poison_sha,
                "commands": len(self.commands), "checks": self.checks,
                "schemaValidated": self.validate is not None,
                "schemaValidationScope": "new CX responses only; historical responses are checked structurally",
                "historicalSchemaValidated": False,
                "poison": self.poison, "firstUpgradedResponse": self.upgrade_response,
                "firstUpgradedCachedResponse": self.first_cached_response,
                "upgradeResponses": self.commands[self.before_upgrade:] if self.before_upgrade else [],
                "project": str(self.project), "sameProjectAndCompilerWrapper": True}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cx", type=Path, required=True, help="repaired CX under test")
    parser.add_argument("--poison-with", type=Path, required=True, help="legacy CX that reproduces the bug")
    parser.add_argument("--clang", type=Path, default=Path("/usr/bin/clang++"))
    parser.add_argument("--work", type=Path)
    parser.add_argument("--out", type=Path)
    parser.add_argument("--validate", action="store_true")
    args = parser.parse_args()
    if args.work:
        args.work.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="CX semantic header upgrade ", dir=args.work) as temporary:
        suite = Upgrade(args, Path(temporary).resolve())
        try:
            suite.upgrade()
        except Exception as error:
            if args.out:
                args.out.parent.mkdir(parents=True, exist_ok=True)
                args.out.write_text(json.dumps(suite.result(False, str(error)), indent=2) + "\n")
            raise
        if args.out:
            args.out.parent.mkdir(parents=True, exist_ok=True)
            args.out.write_text(json.dumps(suite.result(True), indent=2) + "\n")
        print(f"Passed {len(suite.checks)} legacy cache upgrade checks in {len(suite.commands)} commands")


if __name__ == "__main__":
    main()
