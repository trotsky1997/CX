#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Compare warm producer output and AST facts after a pre-existing include shadow."""
import argparse
import json
import os
import importlib.util
import re
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

sys.dont_write_bytecode = True
_helper = importlib.util.spec_from_file_location(
    "_cx_cpp2_replay_fixture", Path(__file__).with_name("cpp2_index_replay.py"))
replay = importlib.util.module_from_spec(_helper)
sys.modules[_helper.name] = replay
_helper.loader.exec_module(replay)


def receipt(file):
    lines = file.read_text().splitlines()
    return dict(zip(("id", "directories", "key", "outputSha256", "checksum"), lines[:5]),
                dependencies=lines[5:])


class Prepared(Exception):
    pass


class Suite(replay.Suite):
    def __init__(self, args, root):
        super().__init__(args, root)
        self.preparing = True
        self.observations = []
        self.reference = Path("/usr/bin/g++").resolve(strict=True)
        self.historical = args.legacy_cx is not None
        self.legacy_digests = None
        if self.historical:
            legacy_worker = args.legacy_cx.parent / "cx-clang-worker"
            self.check(replay.digest(legacy_worker) == replay.digest(self.cx.parent / legacy_worker.name),
                       "legacy and current snapshots use the same worker executable")
            self.legacy_digests = {"path": str(args.legacy_cx),
                                   "cxSha256": replay.digest(args.legacy_cx),
                                   "workerSha256": replay.digest(legacy_worker)}
            # The old binary requires its old manifest/layout to seal replay.
            # Make a historical hardlink view of this ONE verified private SDK;
            # no source SDK or current discovery contract is changed.
            legacy = self.cxc_root / "legacy-cpp2-view"
            component = json.loads((self.cxc_root / "share/cxc/cpp2.json").read_bytes())
            inputs = {"bin/cppfront": self.component_executable,
                      "LICENSE": self.cxc_root / "share/cxc/licenses/cppfront-LICENSE"}
            inputs.update({"include/" + file.name: file for file in self.component_include.iterdir() if file.is_file()})
            files = {}
            for name, original in inputs.items():
                target = legacy / name
                target.parent.mkdir(parents=True, exist_ok=True)
                os.link(original, target)
                files[name] = replay.digest(target)
            replay.put(legacy / "extension.json", json.dumps({"format": "cx-cppfront-extension/2",
                "language": component["language"], "revision": component["revision"], "files": files}))
            self.legacy_frontend = legacy / "bin/cppfront"
            self.legacy_include = legacy / "include"
            self.legacy_digests["historicalView"] = str(legacy)
            self.legacy_digests["frontendSha256"] = replay.digest(self.legacy_frontend)
            self.check(replay.digest(self.legacy_frontend) == replay.digest(self.component_executable),
                       "historical view hardlinks the same verified builtin frontend bytes")
            shutil.copy2(args.legacy_cx, self.cx)

    def run(self, *arguments, **kwargs):
        validator = self.validator
        if self.historical:
            self.validator = None
        try:
            result = super().run(*arguments, **kwargs)
        finally:
            self.validator = validator
        self.commands[-1]["historical"] = self.historical
        if self.preparing and kwargs.get("cached"):
            self.preparing = False
            raise Prepared()
        return result

    def observe(self, name, report):
        build = replay.snapshots(self.project, "build")["snapshot/build"]
        cxc = next(u for u in build["units"] if u.get("language") == "cpp2")
        database = json.loads((self.project / ".cx/compile_commands.json").read_text())
        objects = []
        for item in database:
            arguments = item.get("arguments", [])
            if "-o" not in arguments:
                continue
            obj = Path(arguments[arguments.index("-o") + 1])
            if not obj.is_absolute():
                obj = Path(item["directory"]) / obj
            stamp = Path(str(obj) + ".inputs")
            objects.append({"file": item.get("file"), "arguments": arguments,
                            "object": str(obj), "sha256": replay.digest(obj),
                            "receipt": receipt(stamp) if stamp.exists() else None})
        original = Path(cxc["object"])
        preserved = self.control / (name + ".cxc.o")
        shutil.copy2(original, preserved)
        source = self.control / "consumer.cpp"
        replay.put(source, "int value(); int main(){return value();}\n")
        exe = self.control / (name + ".consumer")
        child = subprocess.run([self.reference, source, preserved, "-o", exe],
                               env=self.env, capture_output=True, text=True, timeout=60)
        self.check(child.returncode == 0, "reference links actual CXC object: " + name,
                   {"stdout": child.stdout, "stderr": child.stderr})
        actual = subprocess.run([exe], env=self.env, capture_output=True, text=True, timeout=30)
        signature = [r["signature"] for r in report.get("calls", []) if r["name"] == "target"]
        observation = {"name": name, "report": report, "cxcBuild": build,
                       "clangCompileDatabase": objects, "productionExitCode": actual.returncode,
                       "productionObjectSha256": replay.digest(preserved),
                       "targetSignatures": signature,
                       "cxcReceipt": receipt(Path(str(original) + ".inputs")),
                       "producerSummaries": [{"compiled": int(a), "cached": int(b)}
                           for a, b in re.findall(r"Finished\s+(\d+) compiled, (\d+) cached",
                                                  self.commands[1 if name == "warm-A" else -1]["stderr"])]}
        self.observations.append(observation)
        return observation

    def exercise_boundary(self):
        try:
            super().exercise()
        except Prepared:
            pass
        else:
            raise AssertionError("real Cpp2 positive setup did not stop at cached query")
        baseline = self.observe("warm-A", self.commands[1]["response"])
        self.check(baseline["productionExitCode"] == 42 and
                   baseline["targetSignatures"] == ["int (long)"],
                   "warm A production and facts agree", baseline)
        unit = next(u for u in baseline["cxcBuild"]["units"] if u.get("language") == "cpp2")
        shadow = Path(unit["generatedSource"]).parent / "api.hpp"
        self.check(not shadow.exists() and shadow.is_relative_to(self.project),
                   "shadow belongs only to this private generated namespace", str(shadow))
        replay.put(shadow, "#pragma once\ninline int target(char){return 7;}\n")
        self.shadow = {"path": str(shadow), "sha256": replay.digest(shadow)}
        if self.historical:
            old = self.run("inspect")
            poisoned = self.observe("legacy-preexisting-B-no-rebuild", old)
            self.check(poisoned["productionExitCode"] == 42 and
                       poisoned["targetSignatures"] == ["int (char)"] and
                       old.get("inputSchema") is None,
                       "legacy prototype naturally retains A output with B facts and no inputSchema", poisoned)
            self.legacy_pollution = True
            named = replay.snapshots(self.project, "semantic/baseline")
            shutil.copy2(self.args.cx, self.cx)
            self.historical = False
            blocked = self.run("query", "calls", "target", "--cached", "--require-match",
                               status=1, cached=True)
            self.check(blocked.get("error", {}).get("code") == "inspect" and
                       "Refresh" in blocked["error"]["message"] and blocked.get("data") is None,
                       "new cached retrieval refuses unversioned prototype B facts", blocked)
        fresh = self.run("inspect")
        if self.args.legacy_cx:
            current_build = replay.snapshots(self.project, "build")["snapshot/build"]
            current_unit = next(u for u in current_build["units"] if u.get("language") == "cpp2")
            current_shadow = Path(current_unit["generatedSource"]).parent / "api.hpp"
            if current_shadow != shadow:
                # Moving from the historical layout to the builtin component
                # changes frontend identity and therefore its generated namespace.
                # First require clean A facts/production in that new namespace,
                # then repeat the SAME pre-existing-shadow boundary there.
                separated = self.observe("current-namespace-A", fresh)
                self.check(separated["productionExitCode"] == 42
                           and separated["targetSignatures"] == ["int (long)"]
                           and not current_shadow.exists() and current_shadow.is_relative_to(self.project),
                           "new builtin namespace rejects the old poisoned facts", separated)
                self.check(shadow.is_file() and replay.digest(shadow) == self.shadow["sha256"],
                           "historical shadow is retained only in the old namespace")
                replay.put(current_shadow, "#pragma once\ninline int target(char){return 7;}\n")
                self.shadow = {"path": str(current_shadow), "sha256": replay.digest(current_shadow),
                               "historicalPath": str(shadow)}
                fresh = self.run("inspect")
        changed = self.observe("preexisting-B-no-rebuild", fresh)
        self.check(changed["productionExitCode"] == 48 and
                   changed["targetSignatures"] == ["int (char)"],
                   "unforced fresh inspection updates production and facts to B", changed)
        self.check(fresh.get("inputSchema") == 2,
                   "new observations declare semantic input schema 2", fresh)
        if self.args.legacy_cx:
            warm = self.run("inspect")
            self.check(warm["index"] == {"analyzed": 0, "reused": 2} and
                       warm["calls"] == fresh["calls"] and warm.get("inputSchema") == 2,
                       "new B observations can be reused after the prototype cache was refused", warm)
            baseline = self.run("diff", "--semantic", "--since", "baseline", status=1)
            self.check(baseline.get("error", {}).get("code") == "diff" and
                       "Recapture" in baseline["error"]["message"] and
                       replay.snapshots(self.project, "semantic/baseline") == named,
                       "prototype named baseline requests recapture without overwrite", baseline)
        forced = self.run("inspect", "--rebuild")
        control = self.observe("preexisting-B-forced", forced)
        self.check(control["productionExitCode"] == 48 and
                   control["targetSignatures"] == ["int (char)"],
                   "forced B production and facts agree", control)
        self.mismatch = changed["productionExitCode"] != control["productionExitCode"] and \
                        changed["targetSignatures"] == control["targetSignatures"]
        self.check(all(replay.digest(file) == self.source_digests[name]
                       for name, file in self.source_tools.items()),
                   "original tool executables remained unchanged")
        self.check(not self.mismatch,
                   "a fresh inspection cannot pair old producer output with new shadow facts",
                   {"production": changed["productionExitCode"],
                    "facts": changed["targetSignatures"],
                    "forcedProduction": control["productionExitCode"]})

    def report(self, ok, error=None):
        result = super().report(ok, error)
        result.update(format="cx.cpp2-preexisting-shadow-tests/1",
                      observations=self.observations,
                      legacyTools=self.legacy_digests,
                      legacyFrontendAdapter="historical old-layout hardlink view of the same private builtin CXC SDK, old binary stage only" if self.args.legacy_cx else None,
                      legacyPollutionConfirmed=getattr(self, "legacy_pollution", False),
                      schemaValidationScope="current-version responses only; legacy prototype recorded as historical",
                      shadow=getattr(self, "shadow", None),
                      producerFactsMismatchConfirmed=getattr(self, "mismatch", False),
                      referenceLinker={"path": str(self.reference),
                                       "sha256": replay.digest(self.reference)},
                      scope="real native static Cpp2 objects linked by an explicit reference harness; generated include shadow exists before fresh inspect")
        return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cx", type=Path, required=True)
    parser.add_argument("--legacy-cx", type=Path,
                        help="optional fixed 6e33 prototype for a natural poisoned-cache upgrade")
    parser.add_argument("--cxc", type=Path, required=True)
    parser.add_argument("--cxc-root", type=Path, required=True, help="complete host CXC SDK, including built-in Cpp2")
    parser.add_argument("--clang", type=Path, default=Path("/usr/bin/clang++"))
    parser.add_argument("--work", type=Path)
    parser.add_argument("--out", type=Path)
    parser.add_argument("--timeout", type=int, default=720)
    parser.add_argument("--validate", action="store_true")
    args = parser.parse_args()
    try:
        replay.resolve_tools(args)
    except (ValueError, OSError) as error:
        parser.error(str(error))
    if args.legacy_cx:
        args.legacy_cx = args.legacy_cx.resolve(strict=True)
    with tempfile.TemporaryDirectory(prefix="CX preexisting shadow ", dir=args.work) as temporary:
        suite = Suite(args, Path(temporary).resolve())
        try:
            suite.exercise_boundary()
        except Exception as error:
            result = suite.report(False, str(error))
            if args.out:
                args.out.write_text(json.dumps(result, indent=2) + "\n")
            raise
        if args.out:
            args.out.write_text(json.dumps(suite.report(True), indent=2) + "\n")
        print(f"Passed {len(suite.checks)} pre-existing shadow checks in {len(suite.commands)} commands")


if __name__ == "__main__":
    main()
