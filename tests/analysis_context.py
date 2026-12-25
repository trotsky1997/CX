#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Keep separate semantic facts for a shared source compiled by two packages."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import sqlite3
import subprocess
import tempfile


ROOT = Path(__file__).resolve().parents[1]


class Suite:
    def __init__(self, args, project):
        self.cx = args.cx.resolve(strict=True)
        self.project = project
        self.digest = hashlib.sha256(self.cx.read_bytes()).hexdigest()
        self.commands = 0
        self.checks = []
        self.responses = []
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

    def run(self, *args, status=0, stdin=None, cached=False):
        env = {k: v for k, v in os.environ.items() if not k.startswith("CX_")}
        env.update(NO_COLOR="1", PYTHONDONTWRITEBYTECODE="1")
        if cached:
            for name in ("CX_CXC", "CX_GXX", "CX_CXX", "CX_SCANNER", "CX_CLANGXX", "CX_CLANG_SCAN_DEPS"):
                env[name] = str(self.project / "forbidden-compiler")
        child = subprocess.run([self.cx, *map(str, args)], cwd=self.project,
                               env=env, input=stdin, capture_output=True, text=True, timeout=300)
        self.commands += 1
        self.check(child.returncode == status, "command status " + str(self.commands),
                   (args, child.returncode, child.stdout[-1600:], child.stderr[-1600:]))
        return child.stdout

    def data(self, *args, status=0, cached=False):
        data = json.loads(self.run(*args, "--offline", "--json", status=status, cached=cached))
        if self.validate:
            error = next(self.validate.iter_errors(data), None)
            self.check(error is None, "response schema " + str(self.commands),
                       (error.json_path, error.message[:650]) if error else None)
        self.responses.append(data)
        return data

    def fresh(self, *args, status=0):
        return self.data(*args, "--workspace", "--compiler", "clang", "-j", "2", status=status)

    def package(self, name, choice):
        package = self.project / name
        package.mkdir(exist_ok=True)
        (package / "cx.toml").write_text(
            f'[package]\nname="{name}"\n[safety]\nmode="legacy"\n'
            '[native]\nkind="static"\nsources=["shared.cpp"]\n'
            f'[native.common]\ndefines=["CHOICE={choice}"]\n', encoding="utf8")

    def replace_record(self, key):
        with sqlite3.connect(self.project / ".cx/cache.sqlite3") as conn:
            value = conn.execute("SELECT value FROM records WHERE key=?", (key,)).fetchone()
            self.check(value is not None, "record exists " + key)
            data = json.loads(value[0])
            del data["contextSchema"]
            conn.execute("UPDATE records SET value=? WHERE key=?", (json.dumps(data), key))

    def exercise(self):
        (self.project / "cx.toml").write_text(
            '[workspace]\ndefault="one"\n[workspace.members]\none="one"\ntwo="two"\n')
        self.package("one", 1)
        self.package("two", 2)
        source = self.project / "shared.cpp"
        source.write_text('#include "value.hpp"\n'
                          'int common(int n) { return n + OFFSET; }\n'
                          '#if CHOICE == 1\nint target(int) { return 1; }\n'
                          '#else\nint target(long) { return 2; }\n#endif\n'
                          'int run() { return common(target(0)); }\n')
        header = self.project / "value.hpp"
        header.write_text('#define OFFSET 0\n')
        original = source.read_bytes()
        before = self.fresh("inspect", "--save", "base")
        self.check(before["index"]["analyzed"] == 2,
                   "both compiler contexts are analyzed", before.get("index"))
        self.check(before["contextSchema"] == 1 and len(before["contexts"]) == 2,
                   "context identities are recorded")
        calls = {row["package"]: row for row in before["calls"] if row["qualified"] == "target"}
        self.check(set(calls) == {"one", "two"}, "both packages retain target call facts", calls)
        self.check(calls["one"]["signature"] == "int (int)" and
                   calls["two"]["signature"] == "int (long)",
                   "different macro definitions preserve different bindings", calls)
        contexts = {row["package"]: key for key, row in before["contexts"].items()}
        for field in ("symbols", "calls", "references"):
            self.check(all(row["context"] == contexts[row["package"]] and
                           row["group"] == row["package"] for row in before[field]),
                       field + " retain their owning compilation context")
        warm = self.fresh("inspect")
        self.check(warm["index"] == {"reused": 2, "analyzed": 0} and
                   warm["calls"] == before["calls"], "warm facts reuse both contexts", warm["index"])
        overloads = self.fresh("query", "overloads", "target")
        self.check(len(overloads) == 2 and all(
            not row["candidateSetComplete"] and len(row["indexedDeclarations"]) == 1 and
            row["indexedDeclarations"][0]["context"] == row["context"] for row in overloads),
            "declaration hints do not mix incompatible macro contexts", overloads)
        callers = self.fresh("query", "callers", "common")
        self.check(len(callers) == 2 and {row["context"] for row in callers} == set(contexts.values())
                   and all(len(row["sites"]) == 1 for row in callers),
                   "identical caller USRs stay separate across contexts", callers)
        cached = self.data("query", "calls", "target", "--cached", "--require-match", cached=True)
        self.check(cached["freshness"]["status"] == "recorded-inputs-match" and
                   cached["data"]["contexts"] == warm["contexts"] and
                   cached["data"]["rows"] == list(calls.values()),
                   "cached query retains both contexts without invoking a compiler", cached)
        request = {"jsonrpc": "2.0", "id": 1, "method": "cx/v1/query",
                   "params": {"kind": "calls", "name": "target"}}
        rpc = json.loads(self.run("ide", "serve", "--stdio", stdin=json.dumps(request) + "\n", cached=True))
        service = rpc.get("result", {})
        self.check(service.get("data") == cached["data"] and
                   service.get("snapshot") == cached["snapshot"] and
                   service.get("freshness") == cached["freshness"],
                   "project service matches cached CLI evidence", rpc)

        self.package("one", 2)
        self.package("two", 1)
        changes = self.fresh("diff", "--semantic", "--since", "base")
        bindings = [row for row in changes if row["kind"] == "calls" and row["anchor"][2] == "target(0)"]
        self.check(len(bindings) == 2 and all(row["status"] == "changed" for row in bindings),
                   "signature swaps are attributed to their own context", bindings)
        by_context = {row["anchor"][3]: row for row in bindings}
        for package, first, second in (("one", "int (int)", "int (long)"),
                                        ("two", "int (long)", "int (int)")):
            row = by_context[contexts[package]]
            self.check(row["before"][0]["signature"] == first and
                       row["after"][0]["signature"] == second,
                       package + " has the correct binding transition", row)
        after = self.fresh("inspect")
        self.check(set(after["contexts"]) == set(before["contexts"]) and all(
            row["unitKey"] != before["contexts"][key]["unitKey"] for key, row in after["contexts"].items()),
            "context identity is stable while compiler action evidence changes")
        self.check(source.read_bytes() == original, "binding transitions did not change the shared source")
        header.write_text('#define OFFSET 1\n')
        stale = self.data("query", "calls", "target", "--cached", "--require-match", status=1, cached=True)
        self.check(stale["data"] is None and stale["freshness"]["changed"] == ["value.hpp"],
                   "a header edit invalidates cached evidence for the selection", stale)
        self.replace_record("snapshot/semantic/base")
        legacy = self.fresh("diff", "--semantic", "--since", "base", status=1)
        self.check(legacy["error"]["code"] == "diff" and "Recapture" in legacy["error"]["message"],
                   "an old baseline requests recapture instead of inventing a comparison", legacy)
        self.replace_record("snapshot/latest/semantic")
        legacy = self.data("query", "calls", "target", "--cached", status=1, cached=True)
        self.check(legacy["error"]["code"] == "inspect" and "Refresh" in legacy["error"]["message"],
                   "a legacy index requests refresh instead of omitting a context", legacy)
        self.check(hashlib.sha256(self.cx.read_bytes()).hexdigest() == self.digest,
                   "CX executable remained unchanged")

    def report(self, ok, error=None):
        return dict(format="cx.analysis-context-tests/1", ok=ok, error=error,
                    cxSha256=self.digest, commands=self.commands, checks=self.checks,
                    schemaChecks=len(self.responses) if self.validate else 0,
                    responses=self.responses)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cx", type=Path, required=True)
    parser.add_argument("--work", type=Path)
    parser.add_argument("--out", type=Path)
    parser.add_argument("--validate", action="store_true")
    args = parser.parse_args()
    if args.work:
        args.work.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="CX semantic contexts ", dir=args.work) as temp:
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
        print(f"Passed {len(suite.checks)} context checks over {suite.commands} commands")


if __name__ == "__main__":
    main()
