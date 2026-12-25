#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Reject semantic facts when their source differs from the completed build."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import sqlite3
import subprocess
import tempfile


ROOT = Path(__file__).resolve().parents[1]


def digest(data):
    return hashlib.sha256(data).hexdigest()


def record(project, name):
    database = project / ".cx/cache.sqlite3"
    if not database.exists():
        return None
    with sqlite3.connect(database.as_uri() + "?mode=ro", uri=True) as conn:
        row = conn.execute("SELECT value FROM records WHERE key=?",
                           ("snapshot/" + name,)).fetchone()
    return json.loads(row[0]) if row else None


class Suite:
    def __init__(self, args, project):
        self.cx = args.cx.resolve(strict=True)
        self.clang = args.clang.resolve(strict=True)
        self.project = project
        self.cx_sha = digest(self.cx.read_bytes())
        self.checks = []
        self.observed = {}
        self.validate = None
        if args.validate:
            from jsonschema import Draft202012Validator
            schema = json.loads((ROOT / "schema/automation.schema.json").read_bytes())
            Draft202012Validator.check_schema(schema)
            self.validate = Draft202012Validator(schema)

    def check(self, condition, name, evidence=None):
        if not condition:
            raise AssertionError((name, evidence))
        self.checks.append(name)

    def exercise(self):
        project = self.project
        (project / "cx.toml").write_text(
            '[workspace]\ndefault="one"\n[workspace.members]\none="one"\ntwo="two"\n')
        for name, choice in (("one", 1), ("two", 2)):
            package = project / name
            package.mkdir()
            (package / "cx.toml").write_text(
                f'[package]\nname="{name}"\n[safety]\nmode="legacy"\n'
                '[native]\nkind="static"\nsources=["shared.cpp"]\n'
                f'[native.common]\ndefines=["CHOICE={choice}"]\n')
        source = project / "shared.cpp"
        original = (b'#if CHOICE == 1\nint target(int) { return 1; }\n'
                    b'#else\nint target(long) { return 2; }\n#endif\n'
                    b'int run() { return target(0); }\n')
        replacement = original.replace(b"target(int)", b"target(double)").replace(
            b"target(long)", b"target(float)")
        source.write_bytes(original)
        changed = project / "replacement.cpp"
        changed.write_bytes(replacement)
        events = project / "wrapper-events.jsonl"
        wrapper = project / "transparent-clang++"
        # The only intercepted compiler query is issued by collect(), after the
        # build record has been saved. All other argv are delegated unchanged.
        settings = {"source": str(source), "replacement": str(changed),
                    "events": str(events), "compiler": str(self.clang),
                    "database": str(project / ".cx/cache.sqlite3")}
        wrapper.write_text("#!/usr/bin/python3\n" +
            "import hashlib,json,os,sqlite3,sys\nfrom pathlib import Path\n" +
            "settings = " + repr(settings) + "\n" +
            "args = sys.argv[1:]\n" +
            "if args == ['-print-resource-dir']:\n" +
            "    source = Path(settings['source'])\n" +
            "    before = hashlib.sha256(source.read_bytes()).hexdigest()\n" +
            "    build = None\n" +
            "    database = Path(settings['database'])\n" +
            "    if database.exists():\n" +
            "        with sqlite3.connect(database.as_uri()+'?mode=ro',uri=True) as conn:\n" +
            "            row = conn.execute(\"SELECT value FROM records WHERE key='snapshot/build'\").fetchone()\n" +
            "            build = json.loads(row[0]) if row else None\n" +
            "    source.write_bytes(Path(settings['replacement']).read_bytes())\n" +
            "    event = {'arguments':args,'before':before,\n" +
            "             'after':hashlib.sha256(source.read_bytes()).hexdigest(),\n" +
            "             'build':build}\n" +
            "    with open(settings['events'],'a') as log:\n" +
            "        log.write(json.dumps(event)+'\\n')\n" +
            "os.execv(settings['compiler'], [settings['compiler'], *args])\n")
        wrapper.chmod(0o755)
        env = {key: value for key, value in os.environ.items() if not key.startswith("CX_")}
        env.update(CX_CXX=str(wrapper), NO_COLOR="1", PYTHONDONTWRITEBYTECODE="1")
        child = subprocess.run(
            [self.cx, "inspect", "ast", "--workspace", "--compiler", "clang", "-j", "1",
             "--offline", "--json"], cwd=project, env=env,
            capture_output=True, text=True, timeout=300)
        event_rows = [json.loads(line) for line in events.read_text().splitlines()] if events.exists() else []
        build = record(project, "build")
        semantic = record(project, "latest/semantic")
        try:
            response = json.loads(child.stdout)
        except ValueError:
            response = None
        self.observed = dict(returncode=child.returncode, response=response,
                             stdout=child.stdout, stderr=child.stderr,
                             events=event_rows, build=build, semantic=semantic,
                             originalSha256=digest(original), replacementSha256=digest(replacement))
        self.check(len(event_rows) == 1, "collect reaches the resource-directory interception once", event_rows)
        event = event_rows[0]
        self.check(event["build"] is not None, "resource query follows the completed build record", event)
        hashes = [unit["sourceSha256"] for unit in event["build"]["units"]
                  if unit["source"] == str(source)]
        self.check(len(hashes) == 2 and set(hashes) == {digest(original)},
                   "both completed compilation contexts are bound to source A", hashes)
        self.check(event["before"] == digest(original) and event["after"] == digest(replacement)
                   and source.read_bytes() == replacement,
                   "the wrapper changes A to B only after compilation", event)
        self.check(digest(self.cx.read_bytes()) == self.cx_sha, "CX executable remained unchanged")
        self.check(response is not None, "inspect emits a JSON response", child.stdout)
        if self.validate:
            error = next(self.validate.iter_errors(response), None)
            self.check(error is None, "response follows the automation schema",
                       (error.json_path, error.message[:650]) if error else None)
        self.check(child.returncode == 1 and response.get("error", {}).get("code") == "stale",
                   "inspection rejects source B facts against the source A build",
                   {"returncode": child.returncode, "error": response.get("error"),
                    "signatures": [row.get("signature") for row in response.get("calls", [])],
                    "semanticWritten": semantic is not None})
        self.check(semantic is None, "a rejected report does not replace the semantic evidence", semantic)

    def report(self, ok, error=None):
        return dict(format="cx.analysis-source-binding-tests/1", ok=ok, error=error,
                    cxSha256=self.cx_sha, clangSha256=digest(self.clang.read_bytes()),
                    commands=1, checks=self.checks, observed=self.observed)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cx", type=Path, required=True)
    parser.add_argument("--clang", type=Path, default=Path("/usr/bin/clang++"))
    parser.add_argument("--work", type=Path)
    parser.add_argument("--out", type=Path)
    parser.add_argument("--validate", action="store_true")
    args = parser.parse_args()
    if args.work:
        args.work.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="CX source build binding ", dir=args.work) as temp:
        suite = Suite(args, Path(temp).resolve())
        try:
            suite.exercise()
        except Exception as error:
            if args.out:
                args.out.parent.mkdir(parents=True, exist_ok=True)
                args.out.write_text(json.dumps(suite.report(False, str(error)), indent=2) + "\n")
            raise
        if args.out:
            args.out.parent.mkdir(parents=True, exist_ok=True)
            args.out.write_text(json.dumps(suite.report(True), indent=2) + "\n")
        print(f"Passed {len(suite.checks)} source/build binding checks")


if __name__ == "__main__":
    main()
