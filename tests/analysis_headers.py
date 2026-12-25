#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
# Copied from outputs/CX/tests/analysis_headers.py; source SHA-256 2eaf0d89d970f941c0047c2d5be6659b3a1c3aee13b17577127027e81875ad78.
"""Bind ordinary C++ semantic facts to the headers in the completed build."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import sqlite3
import subprocess
import tempfile


ROOT = Path(__file__).resolve().parents[1]


def sha(data):
    return hashlib.sha256(data).hexdigest()


def records(project, pattern):
    file = project / ".cx/cache.sqlite3"
    if not file.exists():
        return {}
    with sqlite3.connect(file.as_uri() + "?mode=ro", uri=True) as conn:
        rows = conn.execute("SELECT key,value FROM records WHERE key LIKE ? ORDER BY key",
                            ("snapshot/" + pattern,)).fetchall()
    return {key: json.loads(value) for key, value in rows}


def record(project, name):
    return records(project, name).get("snapshot/" + name)


def signatures(response):
    if not isinstance(response, dict):
        return []
    return sorted(row.get("signature") for row in response.get("calls", [])
                  if row.get("qualified") == "target")


def cached_signatures(response):
    data = response.get("data") if isinstance(response, dict) else None
    return signatures({"calls": data.get("rows", [])}) if isinstance(data, dict) else []


class Suite:
    def __init__(self, args, root):
        self.cx, self.clang = args.cx.resolve(strict=True), args.clang.resolve(strict=True)
        self.project, self.control = root / "project", root / "control"
        self.project.mkdir()
        self.control.mkdir()
        self.cx_sha = sha(self.cx.read_bytes())
        self.checks, self.commands, self.observed = [], [], {}
        self.validate = None
        if args.validate:
            from jsonschema import Draft202012Validator
            schema = json.loads((ROOT / "schema/automation.schema.json").read_bytes())
            Draft202012Validator.check_schema(schema)
            self.validate = Draft202012Validator(schema)

    def check(self, ok, name, evidence=None):
        if not ok:
            raise AssertionError((name, evidence))
        self.checks.append(name)

    def run(self, *arguments, cached=False):
        env = {key: value for key, value in os.environ.items() if not key.startswith("CX_")}
        env.update(CX_CXX=str(self.wrapper), NO_COLOR="1", PYTHONDONTWRITEBYTECODE="1")
        if cached:
            for name in ("CX_CXX", "CX_CXC", "CX_SCANNER", "CX_GXX",
                         "CX_CLANGXX", "CX_CLANG_SCAN_DEPS"):
                env[name] = str(self.control / "forbidden-compiler")
        child = subprocess.run([self.cx, *arguments, "--offline", "--json"],
                               cwd=self.project, env=env, capture_output=True,
                               text=True, timeout=300)
        try:
            response = json.loads(child.stdout)
        except ValueError:
            response = None
        row = {"arguments": list(arguments), "exitCode": child.returncode,
               "response": response, "stdout": child.stdout, "stderr": child.stderr}
        self.commands.append(row)
        self.check(response is not None, "JSON response " + str(len(self.commands)), child.stdout)
        if self.validate:
            error = next(self.validate.iter_errors(response), None)
            self.check(error is None, "response schema " + str(len(self.commands)),
                       (error.json_path, error.message[:650]) if error else None)
        return row

    def exercise(self):
        project = self.project
        (project / "cx.toml").write_text(
            '[package]\nname="headerprobe"\n[safety]\nmode="legacy"\n'
            '[native]\nkind="static"\nsources=["main.cpp"]\n')
        source, header = project / "main.cpp", project / "api.hpp"
        original_source = b'#include "api.hpp"\nint run(){return target(0);}\n'
        original = b'#pragma once\ninline int target(long){return 1;}\n'
        replacement = b'#pragma once\ninline int target(char){return 2;}\n'
        source.write_bytes(original_source)
        header.write_bytes(original)
        metadata = header.stat()
        replacement_file = self.control / "replacement.hpp"
        replacement_file.write_bytes(replacement)
        events, marker = self.control / "events.jsonl", self.control / "swapped"
        self.wrapper = self.control / "transparent-clang++"
        settings = {"header": str(header), "replacement": str(replacement_file),
                    "source": str(source), "events": str(events), "marker": str(marker),
                    "compiler": str(self.clang), "database": str(project / ".cx/cache.sqlite3")}
        # No control files enter the project filename set. All other compiler
        # argv are passed through unchanged, and only the first collect query
        # swaps bytes after a successful build has already been recorded.
        self.wrapper.write_text("#!/usr/bin/python3\n"
            "import hashlib,json,os,sqlite3,sys\nfrom pathlib import Path\n"
            "settings=" + repr(settings) + "\n"
            "args=sys.argv[1:]\n"
            "if args == ['-print-resource-dir']:\n"
            "    header=Path(settings['header']); source=Path(settings['source'])\n"
            "    before=hashlib.sha256(header.read_bytes()).hexdigest()\n"
            "    stat=header.stat(); build=None; database=Path(settings['database'])\n"
            "    if database.exists():\n"
            "        with sqlite3.connect(database.as_uri()+'?mode=ro',uri=True) as conn:\n"
            "            row=conn.execute(\"SELECT value FROM records WHERE key='snapshot/build'\").fetchone()\n"
            "            build=json.loads(row[0]) if row else None\n"
            "    mutate=not Path(settings['marker']).exists()\n"
            "    if mutate:\n"
            "        header.write_bytes(Path(settings['replacement']).read_bytes())\n"
            "        os.utime(header,ns=(stat.st_atime_ns,stat.st_mtime_ns))\n"
            "        Path(settings['marker']).write_text('once')\n"
            "    event={'arguments':args,'mutated':mutate,'before':before,\n"
            "        'after':hashlib.sha256(header.read_bytes()).hexdigest(),\n"
            "        'sourceSha256':hashlib.sha256(source.read_bytes()).hexdigest(),\n"
            "        'beforeSize':stat.st_size,'afterSize':header.stat().st_size,\n"
            "        'beforeMtimeNs':stat.st_mtime_ns,'afterMtimeNs':header.stat().st_mtime_ns,\n"
            "        'build':build}\n"
            "    with open(settings['events'],'a') as log:log.write(json.dumps(event)+'\\n')\n"
            "os.execv(settings['compiler'],[settings['compiler'],*args])\n")
        self.wrapper.chmod(0o755)
        first = self.run("inspect", "ast", "--compiler", "clang", "-j", "1")
        event_rows = [json.loads(line) for line in events.read_text().splitlines()] if events.exists() else []
        first_semantic = record(project, "latest/semantic")
        first_facts = records(project, "facts/%")
        self.observed.update(originalSourceSha256=sha(original_source), headerASha256=sha(original),
                             headerBSha256=sha(replacement), first=first, firstEvents=event_rows,
                             firstSemantic=first_semantic, firstFacts=first_facts)
        self.check(len(event_rows) == 1 and event_rows[0]["mutated"],
                   "only the first collect resource query mutates the header", event_rows)
        event = event_rows[0]
        self.check(event["build"] is not None, "the header swap follows the completed build", event)
        build = event["build"]
        units = [unit for unit in build["units"] if unit["source"] == str(source)]
        self.check(len(units) == 1 and units[0]["sourceSha256"] == sha(original_source),
                   "the completed source bytes remain unchanged", units)
        self.check(build["recordedInputs"]["files"]["api.hpp"] == sha(original),
                   "the completed build recorded header A", build.get("recordedInputs"))
        self.check(event["before"] == sha(original) and event["after"] == sha(replacement)
                   and event["beforeSize"] == event["afterSize"]
                   and event["beforeMtimeNs"] == event["afterMtimeNs"],
                   "header A becomes equal-sized B without changing metadata", event)
        during_b = self.run("inspect", "query", "calls", "target", "--cached", "--require-match", cached=True)
        header.write_bytes(original)
        os.utime(header, ns=(metadata.st_atime_ns, metadata.st_mtime_ns))
        cached_a = self.run("inspect", "query", "calls", "target", "--cached", "--require-match", cached=True)
        warm = self.run("inspect", "ast", "--compiler", "clang", "-j", "1")
        warm_build, warm_semantic = record(project, "build"), record(project, "latest/semantic")
        control = self.run("inspect", "ast", "--compiler", "clang", "--rebuild", "-j", "1")
        warm_units = [unit for unit in warm_build["units"] if unit["source"] == str(source)]
        warm_same_action = len(warm_units) == 1 and warm_units[0]["key"] == units[0]["key"]
        cached_response = cached_a["response"]
        pollution = (first["exitCode"] == 0 and signatures(first["response"]) == ["int (char)"]
                     and cached_a["exitCode"] == 0 and cached_signatures(cached_response) == ["int (char)"]
                     and cached_response.get("freshness", {}).get("status") == "recorded-inputs-match"
                     and warm["exitCode"] == 0 and signatures(warm["response"]) == ["int (char)"]
                     and warm["response"].get("index") == {"analyzed": 0, "reused": 1}
                     and warm_same_action and signatures(control["response"]) == ["int (long)"])
        self.observed.update(duringHeaderB=during_b, cachedAfterRestoreA=cached_a,
                             warmAfterRestoreA=warm, warmBuild=warm_build, warmSemantic=warm_semantic,
                             forcedHeaderAControl=control, warmReusesOriginalBuildAction=warm_same_action,
                             cachePollutionConfirmed=pollution,
                             events=[json.loads(line) for line in events.read_text().splitlines()])
        self.check(source.read_bytes() == original_source and header.read_bytes() == original,
                   "all five queries retain the source and finish with header A")
        self.check(signatures(control["response"]) == ["int (long)"],
                   "forced analysis independently confirms restored header A", control)
        self.check(sha(self.cx.read_bytes()) == self.cx_sha, "CX executable remained unchanged")
        # Evaluate the desired behavior only after retaining all diagnostic
        # stages, so an old implementation's false warm reuse is visible.
        self.check(first["exitCode"] == 1 and first["response"].get("error", {}).get("code") == "stale",
                   "inspect rejects header B facts against the header A build",
                   {"exitCode": first["exitCode"], "signatures": signatures(first["response"]),
                    "cachePollutionConfirmed": pollution})
        self.check(first_semantic is None,
                   "rejected header facts do not replace the published semantic evidence")
        self.check(warm["exitCode"] == 0 and signatures(warm["response"]) == ["int (long)"],
                   "restoring header A cannot reuse header B facts", warm)

    def report(self, ok, error=None):
        return {"format": "cx.analysis-header-binding-tests/1", "ok": ok, "error": error,
                "cxSha256": self.cx_sha, "clangSha256": sha(self.clang.read_bytes()),
                "commands": len(self.commands), "schemaValidated": self.validate is not None,
                "checks": self.checks, "responses": self.commands, "observed": self.observed}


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
    with tempfile.TemporaryDirectory(prefix="CX semantic header binding ", dir=args.work) as temp:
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
        print(f"Passed {len(suite.checks)} semantic header/build binding checks")


if __name__ == "__main__":
    main()
