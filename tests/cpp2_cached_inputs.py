#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Require cached Cpp2 facts to track the original .cpp2 and nested .h2 files."""
import argparse
import json
import importlib.util
import os
from pathlib import Path
import sys
import tempfile

sys.dont_write_bytecode = True
_helper = importlib.util.spec_from_file_location(
    "_cx_cpp2_replay_fixture", Path(__file__).with_name("cpp2_index_replay.py"))
replay = importlib.util.module_from_spec(_helper)
sys.modules[_helper.name] = replay
_helper.loader.exec_module(replay)


class Prepared(Exception):
    pass


class Suite(replay.Suite):
    def __init__(self, args, root):
        super().__init__(args, root)
        self.prepare = True

    def run(self, *arguments, **kwargs):
        result = super().run(*arguments, **kwargs)
        if self.prepare and kwargs.get("cached"):
            self.prepare = False
            raise Prepared()
        return result

    def cached_inputs(self):
        # Share the real copied-prefix setup and its cold/warm positive cases;
        # stop before its unrelated mutation matrix.
        try:
            super().exercise()
        except Prepared:
            pass
        else:
            raise AssertionError("Cpp2 setup did not reach the cached positive case")
        self.check(len(self.commands) == 3, "real cold/warm/cached Cpp2 setup completed")
        semantic = replay.snapshots(self.project, "latest/semantic")["snapshot/latest/semantic"]
        self.check(semantic.get("inputValidation", {}).get("factsProtocol") == 2,
                   "the saved semantic evidence uses validated-input protocol v2")
        observed = semantic["recordedInputs"]["files"]
        for name in ("value.cpp2", "offset.h2"):
            file = self.project / name
            original, metadata = file.read_bytes(), file.stat()
            self.check(observed.get(name) == replay.digest(file),
                       "original translation input is recorded: " + name, observed)
            try:
                file.write_bytes(original + b"\n")
                os.utime(file, ns=(metadata.st_atime_ns, metadata.st_mtime_ns))
                stale = self.run("query", "calls", "target", "--cached", "--require-match",
                                 status=1, cached=True)
                self.check(stale.get("data") is None and
                           stale.get("freshness", {}).get("status") == "stale" and
                           name in stale["freshness"]["changed"],
                           "cached facts reject a changed original input: " + name, stale)
            finally:
                file.write_bytes(original)
                os.utime(file, ns=(metadata.st_atime_ns, metadata.st_mtime_ns))
            recovered = self.run("query", "calls", "target", "--cached", "--require-match", cached=True)
            self.check(recovered["freshness"]["status"] == "recorded-inputs-match" and
                       recovered["data"]["inputValidation"]["factsProtocol"] == 2,
                       "restoring the original input recovers cached local matching: " + name, recovered)
        self.check(all(replay.digest(file) == self.source_digests[name]
                       for name, file in self.source_tools.items()), "original tool executables stayed unchanged")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cx", type=Path, required=True)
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
    if args.work:
        args.work.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="CX Cpp2 cached original inputs ", dir=args.work) as temporary:
        suite = Suite(args, Path(temporary).resolve())
        try:
            suite.cached_inputs()
        except Exception as error:
            if args.out:
                args.out.parent.mkdir(parents=True, exist_ok=True)
                result = suite.report(False, str(error))
                result["format"] = "cx.cpp2-cached-inputs-tests/1"
                args.out.write_text(json.dumps(result, indent=2) + "\n")
            raise
        if args.out:
            args.out.parent.mkdir(parents=True, exist_ok=True)
            result = suite.report(True)
            result["format"] = "cx.cpp2-cached-inputs-tests/1"
            args.out.write_text(json.dumps(result, indent=2) + "\n")
        print(f"Passed {len(suite.checks)} cached Cpp2 source checks in {len(suite.commands)} commands")


if __name__ == "__main__":
    main()
