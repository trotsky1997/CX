#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Exercise identical recorded queries through CX CLI, RPC and MCP."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import sqlite3
import subprocess
import tempfile


def check(ok, details):
    if not ok:
        raise RuntimeError(str(details)[:1800])


def put(path, text):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(text.encode("utf8"))
    return path


def inventory(root):
    records = {}
    for item in root.rglob("*"):
        relative = item.relative_to(root).as_posix()
        if item.is_symlink():
            records[relative] = "link"
        elif item.is_file():
            records[relative] = (hashlib.sha256(item.read_bytes()).hexdigest(),
                                 item.stat().st_mtime_ns)
        else:
            records[relative] = "directory"
    return records


def lines(messages):
    return "".join(json.dumps({"jsonrpc": "2.0", "id": n, "method": m, "params": p}) + "\n"
                   for n, (m, p) in enumerate(messages))


class Test:
    def __init__(self, cx, cwd, validate):
        self.cx, self.cwd = cx, cwd
        self.count = 0
        self.reports = []
        self.valid = None
        self.verified = []
        if validate:
            from jsonschema import Draft202012Validator
            schema = Path(__file__).resolve().parents[1] / "schema/automation.schema.json"
            parsed = json.loads(schema.read_bytes())
            Draft202012Validator.check_schema(parsed)
            self.valid = Draft202012Validator(parsed)

    def run(self, *args, stdin="", status=0, readonly=True):
        env = dict(os.environ, NO_COLOR="1", PYTHONDONTWRITEBYTECODE="1",
                   HTTPS_PROXY="http://127.0.0.1:1", ALL_PROXY="http://127.0.0.1:1")
        if readonly:
            for name in ("CX_CXC", "CX_GXX", "CX_CXX", "CX_SCANNER", "CX_CLANGXX", "CX_CLANG_SCAN_DEPS"):
                env[name] = str(self.cwd / "forbidden-compiler")
            env["GIT_TRACE"] = str(self.cwd / "unexpected-git.log")
        child = subprocess.run([self.cx, *args], cwd=self.cwd, capture_output=True, env=env,
                               input=stdin.encode("utf8"), timeout=420)
        self.count += 1
        check(child.returncode == status,
              (args, child.returncode, child.stderr[-650:], child.stdout[-850:]))
        check(not (self.cwd / "unexpected-git.log").exists(), "a cached query invoked Git")
        return child.stdout.decode("utf8")

    def record(self, response):
        if self.valid:
            error = next(self.valid.iter_errors(response), None)
            check(not error, (error.json_path, error.message[:500]) if error else "")
        self.reports.append(response)
        return response

    def fresh(self, *args, status=0):
        return json.loads(self.run(*args, "-j", "1", "--offline", "--json", status=status,
                                   readonly=False))

    def cached(self, kind, name, *args, stdin="", status=0):
        raw = self.run("inspect", "query", kind, name, "--cached", "--offline", "--json", *args,
                       stdin=stdin, status=status)
        return self.record(json.loads(raw))

    def rpc(self, method, params=None):
        request = lines([("cx/v1/" + method, params or {})])
        data = json.loads(self.run("ide", "serve", "--stdio", stdin=request))
        check("result" in data, data)
        return self.record(data["result"])

    def mcp(self, method, params):
        requests = lines([("initialize", {}), ("tools/list", {}),
                          ("tools/call", {"name": "cx_" + method, "arguments": params})])
        _, catalog, call = map(json.loads, self.run("ide", "mcp", "--stdio", stdin=requests).splitlines())
        tool = next(t for t in catalog["result"]["tools"] if t["name"] == "cx_query")
        kinds = tool["inputSchema"]["properties"]["kind"]["enum"]
        check("affected" in kinds and "importers" in kinds, kinds)
        check(not call["result"]["isError"], call)
        return self.record(call["result"]["structuredContent"])

    def compare(self, kind, name):
        params = {"kind": kind, "name": name}
        cli = self.cached(kind, name)
        rpc, mcp = self.rpc("query", params), self.mcp("query", params)
        check(cli == rpc == mcp, (cli, rpc, mcp))
        return cli


def graph(test):
    root = test.cwd
    config = put(root / "cx.toml", '[package]\nname="picture"\nversion="1.0.0"\n'
                 '[safety]\nmode="legacy"\n')
    put(root / "src/pixel.cppm", "export module pixel;\nexport int red(){return 42;}\n")
    put(root / "src/image.cppm", "export module image;\nimport pixel;\n"
         "export int value(){return red();}\n")
    header = put(root / "src/value.hpp", "inline int bonus(){return 0;}\n")
    main = put(root / "src/main.cpp", 'import pixel;\nimport image;\n#include "value.hpp"\n'
               'int main(){return value()+bonus()!=red();}\n')
    put(root / "tests/check.cpp", 'import image;\n#include "probe.hpp"\n'
        'int main(){return value()!=expected();}\n')
    test_input = put(root / "tests/probe.hpp", "inline int expected(){return 42;}\n")
    check(test.cached("affected", "pixel", status=1)["error"]["code"] == "unavailable", "no graph")
    check(not (root / ".cx").exists(), "reading an empty project initialized a cache")
    fresh = test.fresh("query", "importers", "pixel")
    before = inventory(root)
    current = test.compare("importers", "pixel")
    check(current["freshness"]["status"] == "recorded-inputs-match", current)
    check(current["data"]["rows"] == fresh and len(fresh) == 2, (fresh, current))
    check(test.cached("importers", "pixel", "--limit", "1")["data"]["truncated"], "no limit")
    check(test.cached("affected", "pixel", "--target", "linux-arm64", status=1)
          ["error"]["code"] == "arguments", "a cached query silently changed its target")
    check(before == inventory(root), "reading the recorded graph wrote project files")
    plain = test.run("query", "affected", "pixel", "--cached", "--require-match")
    check("recorded-inputs-match" in plain and "picture" in plain, plain)
    test.verified.append("cached-cli-rpc-mcp-parity")

    graph = test.fresh("build")
    check("sourceInputId" in graph and "recordedInputs" not in graph, graph.keys())
    before = inventory(root)
    for method in ("metadata", "graph"):
        state = test.rpc(method)["freshness"]
        check(state["sourceInputId"] == graph["sourceInputId"] and
              state["status"] == "recorded-inputs-match", state)
    check(before == inventory(root), "metadata or graph query wrote files")
    # Editing only a header was previously invisible to RPC. Keep size and
    # timestamps identical so a timestamp-only implementation cannot pass.
    original = header.read_bytes()
    times = header.stat()
    header.write_bytes(original.replace(b"0;", b"1;"))
    os.utime(header, ns=(times.st_atime_ns, times.st_mtime_ns))
    before = inventory(root)
    changed = test.compare("affected", "pixel")
    check(changed["freshness"]["status"] == "stale" and
          changed["freshness"]["changed"] == ["src/value.hpp"], changed)
    rejected = test.cached("affected", "pixel", "--require-match", status=1)
    check(rejected["data"] is None and not rejected["ok"] and rejected["exitCode"] == 1, rejected)
    check(before == inventory(root), "a stale query changed project files")
    header.write_bytes(original)
    test.cached("affected", "src/image.cppm", "--require-match")
    test.verified.append("same-size-header-rewrite")

    for file in (config, root / "cx.lock"):
        old = file.read_bytes()
        file.write_bytes(old + b"\n")
        different = test.rpc("graph")["freshness"]
        check(file.name in different["changed"] and different["status"] == "stale", different)
        file.write_bytes(old)
    added = put(root / "src/extra.cpp", "int extra(){return 1;}\n")
    state = test.cached("affected", "pixel")["freshness"]
    check(state["nameSetChanged"] and state["status"] == "stale", state)
    added.unlink()
    header.unlink()
    state = test.rpc("graph")["freshness"]
    check("src/value.hpp" in state["missing"], state)
    header.write_bytes(original)
    test.verified.append("manifest-lock-and-source-namespace")

    overlay = {"src/main.cpp": main.read_text() + "// in editor\n"}
    before = inventory(root)
    result = test.cached("affected", "pixel", "--overlay", "-", stdin=json.dumps(overlay))
    check(result == test.rpc("query", {"kind": "affected", "name": "pixel", "files": overlay}),
          result)
    check(result["freshness"]["unsaved"] == ["src/main.cpp"] and
          result["freshness"]["status"] == "stale", result)
    test.cached("affected", "pixel", "--overlay", "-",
                stdin=json.dumps({"../outside.cpp": "not permitted"}), status=1)
    check(before == inventory(root), "a read-only editor overlay wrote files")
    test.verified.append("editor-overlay")
    old = header.read_bytes()
    outside = put(root.parent / "external.hpp", old.decode())
    header.unlink()
    try:
        header.symlink_to(outside)
    except OSError as e:
        if os.name != "nt" or getattr(e, "winerror", 0) != 1314:
            raise
    else:
        result = test.cached("affected", "pixel", "--require-match", status=1)
        check("src/value.hpp" in result["freshness"]["unverified"], result)
        header.unlink()
        test.verified.append("refuse-linked-inputs")
    header.write_bytes(old)
    test.cached("affected", "pixel", "--require-match")

    tests = test.fresh("test")
    check(tests["passed"] == 1 and "recordedInputs" not in tests, tests)
    selected = test.rpc("tests")
    check(selected["freshness"]["sourceInputId"] == tests["sourceInputId"], selected)
    check("stdout" not in str(selected["data"]), "test output exposed")
    test.fresh("build")
    tested = test_input.read_bytes()
    test_input.write_bytes(tested.replace(b"42", b"41"))
    check(test.rpc("graph")["freshness"]["status"] == "recorded-inputs-match",
          "the selected application should not read test-only headers")
    previous = test.mcp("tests", {})
    check(previous["freshness"]["changed"] == ["tests/probe.hpp"] and
          previous["freshness"]["status"] == "stale", previous)
    test_input.write_bytes(tested)
    test.verified.append("test-inputs-independent-of-last-build")

    test.fresh("diagnostics")
    result = test.rpc("diagnostics")
    check(result["freshness"]["status"] == "recorded-inputs-match", result)
    main_body = main.read_bytes()
    main.write_bytes(main_body + b"\n#error submitted-broken-code\n")
    test.fresh("diagnostics", status=1)
    failed = test.rpc("diagnostics")
    check(failed["freshness"]["status"] == "incomplete" and failed["data"][0]["status"], failed)
    main.write_bytes(main_body)
    restored = test.rpc("diagnostics")
    check(restored["freshness"]["status"] == "stale" and
          "src/main.cpp" in restored["freshness"]["changed"], restored)
    test.verified.append("failed-check-has-independent-inputs")


def workspace(test):
    root = test.cwd
    put(root / "cx.toml", '[workspace]\ndefault="viewer"\n[workspace.members]\n'
        'codec="codec"\npaint="paint"\nviewer="viewer"\n')
    for name, dep, source in (
            ("codec", "", "export module codec;\nexport int one(){return 1;}\n"),
            ("paint", "codec", "export module paint;\nimport codec;\nexport int draw(){return one();}\n"),
            ("viewer", "paint", "import paint;\nint main(){return draw()!=1;}\n")):
        extra = '' if name == "viewer" else f'exports=["{name}"]\n'
        if dep:
            extra += f'[dependencies]\n{dep}="workspace"\n'
        put(root / name / "cx.toml", f'[package]\nname="{name}"\n' + extra +
            '[safety]\nmode="legacy"\n')
        put(root / name / ("src/main.cpp" if name == "viewer" else "src/lib.cppm"), source)
    fresh = test.fresh("query", "affected", "codec")
    result = test.compare("affected", "codec")
    check(fresh == result["data"]["rows"], (fresh, result))
    affected = {r["package"]: r for r in fresh}
    check(affected["viewer"]["path"] == ["codec", "paint", "viewer"], affected)
    direct = test.cached("importers", "codec")["data"]["rows"]
    check(len(direct) == 1 and direct[0]["package"] == "paint", direct)
    by_unit = test.cached("affected", "codec/src/lib.cppm")["data"]["rows"]
    expect = [{**row, "reason": "source-or-module"} if row["package"] == "codec" else row
              for row in fresh]
    check(by_unit == expect, (by_unit, expect))
    declaration = root / "paint/cx.toml"
    declaration.write_bytes(declaration.read_bytes() + b"\n")
    state = test.rpc("metadata")["freshness"]
    check(state["changed"] == ["paint/cx.toml"], state)
    test.verified.append("workspace-transitive-reasons")


def database(test):
    # Relocate a checkpoint to test UTF-8 paths, literal percent signs and
    # fragment delimiters in the read-only SQLite URI.
    root = test.cwd
    put(root / "cx.toml", '[package]\nname="probe"\n[safety]\nmode="legacy"\n')
    put(root / "src/main.cpp", "int main(){}\n")
    test.fresh("build")
    renamed = root.with_name("cache #100% 测试")
    root.rename(renamed)
    test.cwd = renamed
    before = inventory(renamed)
    first = test.cached("affected", "probe", "--require-match")
    check(inventory(renamed) == before, "reading a quiescent checkpoint created SQLite sidecars")
    db = renamed / ".cx/cache.sqlite3"
    conn = sqlite3.connect(db)
    try:
        conn.execute("PRAGMA journal_mode=WAL")
        row = conn.execute("SELECT value FROM records WHERE key='snapshot/build'").fetchone()[0]
        document = json.loads(row)

        def update():
            conn.execute("UPDATE records SET value=? WHERE key='snapshot/build'",
                         (json.dumps(document, ensure_ascii=False),))

        document["editorTest"] = "committed"
        update()
        conn.commit()
        live = test.cached("affected", "probe", "--require-match")
        check(first["snapshot"] != live["snapshot"], "missed a committed WAL frame")
        # A copied checkpoint with a pending WAL but no shared index must
        # never be opened as immutable or repaired by the editor.
        detached = root.with_name("offline-copy")
        put(detached / "cx.toml", (renamed / "cx.toml").read_text())
        clone = detached / ".cx"
        clone.mkdir()
        for suffix in ("", "-wal"):
            name = "cache.sqlite3" + suffix
            (clone / name).write_bytes((db.parent / name).read_bytes())
        pending = inventory(detached)
        test.cwd = detached
        try:
            unavailable = test.cached("affected", "probe", "--require-match", status=1)
            check(unavailable["error"]["code"] == "busy" and inventory(detached) == pending,
                  "a detached WAL returned a stale checkpoint or wrote sidecars")
        finally:
            test.cwd = renamed
        document["editorTest"] = "in progress"
        update()
        held = test.cached("affected", "probe", "--require-match")
        check(live["snapshot"] == held["snapshot"], "read an uncommitted WAL frame")
        conn.rollback()
        document["recordedInputs"]["files"]["src/main.cpp"] = "0" * 64
        update()
        conn.commit()
        check(test.cached("affected", "probe", status=1)["error"]["code"] == "evidence",
              "a damaged evidence checksum passed")
        del document["recordedInputs"]
        document.pop("sourceInputId")
        update()
        conn.commit()
        legacy = test.cached("affected", "probe", "--require-match", status=1)
        check(legacy["data"] is None and
              legacy["freshness"]["status"] in ("recorded-sources-match", "unchecked"),
              "cannot confirm a legacy source record")
    finally:
        conn.close()
    test.verified.extend(["quiescent-checkpoint", "committed-wal-only", "detached-wal",
                          "legacy-and-damage"])


def semantic(test):
    root = test.cwd
    put(root / "cx.toml", '[package]\nname="reader"\n[safety]\nmode="legacy"\n')
    put(root / "src/main.cpp", '#include "value.hpp"\nint choose(long a){return a+OFFSET;}\n'
        'int main(){return choose(0);}\n')
    header = put(root / "src/value.hpp", "#define OFFSET 2\n")
    report = test.fresh("inspect")
    check("sourceInputId" in report and "recordedInputs" not in report, report.keys())
    indexed = test.compare("calls", "choose")
    check(len(indexed["data"]["rows"]) == 1 and
          indexed["freshness"]["sourceInputId"] == report["sourceInputId"], indexed)
    put(header, "#define OFFSET 3\n")
    test.fresh("build", "--compiler", "clang")
    current = test.rpc("metadata")
    old = test.cached("calls", "choose", "--require-match", status=1)
    check(current["freshness"]["status"] == "recorded-inputs-match" and
          old["freshness"]["changed"] == ["src/value.hpp"], (current, old))
    test.verified.append("semantic-index-keeps-its-own-header-set")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cx", type=Path, required=True)
    parser.add_argument("--tmp", type=Path, required=True)
    parser.add_argument("--out", type=Path)
    parser.add_argument("--responses", type=Path)
    parser.add_argument("--semantic", action="store_true", help="also require a Clang worker")
    parser.add_argument("--validate", action="store_true")
    args = parser.parse_args()
    args.tmp.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=args.tmp, prefix="evidence scope ") as tmp:
        root = Path(tmp)
        test = Test(args.cx.resolve(strict=True), root, args.validate)
        for run in ([graph, workspace, database] + ([semantic] if args.semantic else [])):
            test.cwd = root / run.__name__
            run(test)
            print(f"Passed {run.__name__}", flush=True)
    summary = {"format": "cx-evidence-tests/1", "os": os.name, "calls": test.count,
               "reports": len(test.reports), "verified": test.verified}
    if args.out:
        args.out.write_text(json.dumps(summary, indent=2) + "\n", encoding="utf8")
    if args.responses:
        args.responses.write_text(json.dumps(test.reports), encoding="utf8")
    print(f"Passed {test.count} commands and {len(test.reports)} evidence responses on {os.name}")


if __name__ == "__main__":
    main()
