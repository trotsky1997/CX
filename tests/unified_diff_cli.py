#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Real AST/Tidy previews and verified edits with no diff executable on PATH."""
import argparse
import hashlib
import importlib.util
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location("cx_unified_diff_tests", Path(__file__).with_name("unified_diff.py"))
component = importlib.util.module_from_spec(spec)
spec.loader.exec_module(component)


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def put(path, data):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(data.encode() if isinstance(data, str) else data)


class Suite:
    def __init__(self, args, root):
        self.args, self.root = args, root
        self.checks, self.responses, self.tools = [], [], {}
        tools = root / "tools"
        tools.mkdir()
        for name, source in {"ast-grep": args.ast_grep, "clang++": args.clang,
                             "clang-tidy": args.tidy,
                             "clang-scan-deps": Path("/usr/bin/clang-scan-deps")}.items():
            (tools / name).symlink_to(source)
            self.tools[name] = {"path": str(source), "sha256": sha(source)}
        for name in ("clang", "ar", "llvm-ar", "ranlib", "ld", "ld.lld", "as"):
            source = Path("/usr/bin") / name
            if source.exists():
                (tools / name).symlink_to(source)
                self.tools[name] = {"path": str(source.resolve()), "sha256": sha(source)}
        self.env = {key: value for key, value in os.environ.items()
                    if not key.startswith("CX_") and key not in
                    ("CC", "CXX", "CPATH", "CPLUS_INCLUDE_PATH", "C_INCLUDE_PATH", "COMPILER_PATH",
                     "LIBRARY_PATH", "GCC_EXEC_PREFIX", "LD_LIBRARY_PATH", "LD_PRELOAD")}
        self.env.update(PATH=str(tools), CX_CXX=str(args.clang), NO_COLOR="1")
        self.check(shutil.which("diff", path=str(tools)) is None, "PATH contains no diff executable")
        for name, program in (("ast-grep", args.ast_grep), ("clang++", args.clang), ("clang-tidy", args.tidy)):
            trial = subprocess.run([program, "--version"], env=self.env, capture_output=True, text=True, check=True)
            self.tools[name]["version"] = trial.stdout.strip()
        self.check("0.45.1" in self.tools["ast-grep"]["version"], "fixed ast-grep 0.45.1")
        self.check("22.1.6" in self.tools["clang++"]["version"] and
                   "22.1.6" in self.tools["clang-tidy"]["version"], "matching Clang/Tidy 22.1.6")
        self.tools["cx"] = {"path": str(args.cx), "sha256": sha(args.cx)}
        if args.before_cx:
            self.tools["beforeCx"] = {"path": str(args.before_cx), "sha256": sha(args.before_cx)}
        self.validator = None
        self.validation_schema = None
        if args.validate:
            self.validation_schema = {"path": str(args.schema), "sha256": sha(args.schema)}
            from jsonschema import Draft202012Validator
            self.validator = Draft202012Validator(json.loads(args.schema.read_text()))

    def check(self, condition, label, evidence=None):
        if not condition:
            raise AssertionError((label, evidence))
        self.checks.append(label)

    def project(self, name, files):
        project = self.root / name
        project.mkdir()
        sources = ["src/" + name for name in files]
        put(project / "cx.toml", '[package]\nname="preview"\ncpp=23\n[safety]\nmode="legacy"\n'
            '[native]\nkind="static"\nsources=' + json.dumps(sources) + '\n')
        for name, data in files.items():
            put(project / "src" / name, data)
        return project

    def run(self, project, arguments, expected=0, before=False):
        cx = self.args.before_cx if before else self.args.cx
        files = sorted((project / "src").iterdir())
        original = {str(f.relative_to(project)): sha(f) for f in files}
        command = [cx, *arguments, "--compiler", "clang", "--json"]
        if arguments[0] == "fix":
            command += ["-j1", "--offline"]
        trial = subprocess.run(command, env=self.env, cwd=project, capture_output=True, text=True, timeout=240)
        try:
            data = json.loads(trial.stdout)
        except ValueError:
            data = None
        row = {"project": project.name, "arguments": list(arguments), "before": before,
               "exitCode": trial.returncode, "response": data, "stdout": trial.stdout,
               "stderr": trial.stderr, "sourceSha256Before": original,
               "sourceBytes": {str(f.relative_to(project)): f.stat().st_size for f in files},
               "sourceSha256After": {str(f.relative_to(project)): sha(f) for f in files}}
        self.responses.append(row)
        self.check(data is not None and trial.returncode == expected, "JSON exit " + str(len(self.responses)), row)
        if self.validator:
            error = next(self.validator.iter_errors(data), None)
            self.check(error is None, "response schema " + str(len(self.responses)),
                       (error.json_path, error.message[:500]) if error else None)
        print(project.name, arguments, trial.returncode, flush=True)
        return row

    def exercise(self):
        for kind, source in (("ast", "int twice(int n){return n+n;}\nint sample(){return twice(1);}\n"),
                             ("fix", "int sample(){int* n=0; return n == nullptr ? 0 : 1;}\n")):
            project = self.project(kind, {"main.cpp": source})
            arguments = ["ast", "twice($X)", "src", "--rewrite", "twice($X + 0)"] if kind == "ast" else ["fix"]
            if kind == "ast":
                for pattern, matched in (("twice($X)", True), ("missing_call($X)", False)):
                    query = self.run(project, ["ast", pattern, "src"])
                    self.check(bool(query["response"]["matches"]) == matched and
                               query["response"]["patch"] == "" and not query["response"]["applied"] and
                               query["sourceSha256Before"] == query["sourceSha256After"],
                               "ordinary AST search preserves source: " + pattern, query)
            if self.args.before_cx:
                red = self.run(project, [*arguments, *([] if kind == "ast" else ["--preview"])], 1, True)
                self.check(red["response"].get("error", {}).get("code") == "tool" and
                           "diff" in red["response"]["error"]["message"] and
                           red["sourceSha256Before"] == red["sourceSha256After"], "old real no-diff failure: " + kind, red)
            preview = self.run(project, [*arguments, *([] if kind == "ast" else ["--preview"])])
            after, _ = component.replay(source.encode(), preview["response"]["patch"].encode(), b"src/main.cpp")
            self.check(after != source.encode() and not preview["response"]["applied"] and
                       preview["sourceSha256Before"] == preview["sourceSha256After"], "preview patch round trip without source edits: " + kind)
            applied = self.run(project, [*arguments, "--apply"])
            self.check(applied["response"]["applied"] and (project / "src/main.cpp").read_bytes() == after,
                       "real verified apply preserves proposed bytes: " + kind, applied)
        # Each individual patch is below 16 MiB; their aggregate exceeds it.
        for kind in ("ast", "fix"):
            files = {}
            for index in range(2):
                tail = ("int twice(int n){return n+n;} int f" + str(index) + "(){return twice(1);}\n" if kind == "ast"
                        else "int f" + str(index) + "(){int* n=0;return n==nullptr ? 0:1;}\n")
                files[str(index) + ".cpp"] = b"/*" + b"x" * (9 << 19) + b"*/ " + tail.encode()
            self.check(all(2 * len(data) + 1024 < component.OUTPUT_LIMIT for data in files.values()) and
                       sum(2 * len(data) for data in files.values()) > component.OUTPUT_LIMIT,
                       "individually bounded replacements exceed the aggregate cap: " + kind)
            project = self.project(kind + "-aggregate", files)
            arguments = ["ast", "twice($X)", "src", "--rewrite", "twice($X + 0)"] if kind == "ast" else ["fix"]
            for apply in (False, True):
                flags = ["--apply"] if apply else [] if kind == "ast" else ["--preview"]
                failure = self.run(project, [*arguments, *flags], 1)
                self.check(failure["response"].get("error", {}).get("code") == kind and
                           "16 MiB" in failure["response"]["error"]["message"] and
                           "across files" in failure["response"]["error"]["message"] and
                           failure["sourceSha256Before"] == failure["sourceSha256After"],
                           "aggregate cap rejects before source edits: " + kind + str(apply), failure)
        self.check(all(sha(Path(row["path"])) == row["sha256"] for row in self.tools.values()),
                   "original tool executables remained unchanged")

    def report(self, ok, error=None):
        return {"format": "cx.unified-diff-cli-tests/1", "ok": ok, "error": error,
                "tools": self.tools, "path": self.env["PATH"], "externalDiffAvailable": False,
                "schemaValidated": self.validator is not None, "validationSchema": self.validation_schema,
                "sourceSha256": {name: sha(ROOT / name) for name in
                    ("src/ast.cpp", "src/lint.cpp", "src/unified_diff.hpp",
                     "tests/unified_diff.cpp", "tests/unified_diff.py", "tests/unified_diff_cli.py")},
                "checks": self.checks,
                "commands": len(self.responses), "responses": self.responses,
                "scope": "Real ast-grep/Clang22/Tidy22 native static projects, absent diff, previews and verified apply, 16MiB aggregate cap; hosted compiler tools explicitly provided."}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cx", type=Path, required=True)
    parser.add_argument("--before-cx", type=Path)
    parser.add_argument("--ast-grep", type=Path, default=Path("/usr/local/bin/ast-grep"))
    parser.add_argument("--clang", type=Path, default=Path("/usr/bin/clang++"))
    parser.add_argument("--tidy", type=Path, default=Path("/usr/bin/clang-tidy"))
    parser.add_argument("--out", type=Path)
    parser.add_argument("--validate", action="store_true")
    parser.add_argument("--schema", type=Path, default=ROOT / "schema/automation.schema.json")
    args = parser.parse_args()
    for name in ("cx", "before_cx", "ast_grep", "clang", "tidy"):
        if getattr(args, name):
            setattr(args, name, getattr(args, name).resolve(strict=True))
    with tempfile.TemporaryDirectory(prefix="CX internal diff no PATH dependency ", dir="/tmp") as tmp:
        suite = Suite(args, Path(tmp))
        try:
            suite.exercise()
        except Exception as error:
            if args.out:
                args.out.write_text(json.dumps(suite.report(False, str(error)), indent=2) + "\n")
            raise
        if args.out:
            args.out.write_text(json.dumps(suite.report(True), indent=2) + "\n")
        print(f"Passed {len(suite.checks)} real diff CLI checks in {len(suite.responses)} commands")


if __name__ == "__main__":
    main()
