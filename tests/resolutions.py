#!/usr/bin/env python3
"""Keep the caller unchanged while lookup, ranking and imports change."""
from argparse import ArgumentParser
import hashlib
import json
import os
from pathlib import Path
import sqlite3
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
CONFIG = """[package]
name = "choices"
version = "0.1.0"
[safety]
mode = "legacy"
"""
DECLS = """namespace image { struct Pixel { operator long() const { return 1; } }; }
inline int decode(long) { return 1; }
inline int decode(int,int) { return 0; }
"""
NEW = """inline int decode(int) { return 2; }
namespace image { inline int decode(Pixel) { return 3; } }
"""
BODY = """int main() {
    auto a = decode(1);
    auto b = decode(image::Pixel{});
    return (a==1 && b==1) || (a==2 && b==3) ? 0 : 1;
}
"""


def write(file, text):
    file.parent.mkdir(exist_ok=True, parents=True)
    file.write_text(text, encoding="utf-8", newline="\n")


def require(condition, details):
    if not condition:
        raise RuntimeError(str(details)[:1400])


def selected(rows):
    return [c for r in rows if r["kind"] == "resolution"
            for c in r["candidates"] if c["selected"]]


def named(rows, name):
    return [e for e in rows if e["kind"] == "lookup" and any(
        s.get("name") == name for s in e["searched"])]


def exercise(args, folder):
    env = dict(os.environ, CX_CXC=str(args.cxc), NO_COLOR="1")
    reports = []
    commands = 0

    def run(*args_, status=0, human=False, cached=False, overlay=None):
        nonlocal commands
        commands += 1
        argv = [args.cx, *args_]
        if not cached:
            argv += ["--offline", "-j", "2"]
        if not human:
            argv += ["--json"]
        runenv = dict(env, CX_CXC=str(folder/"missing-compiler")) if cached else env
        p = subprocess.run(argv, cwd=cwd, capture_output=True, env=runenv, timeout=420,
                           input=json.dumps(overlay).encode() if overlay is not None else None)
        require(p.returncode == status, (args_, p.returncode, p.stdout[-720:], p.stderr[-620:]))
        if human:
            return p.stdout.decode()
        data = json.loads(p.stdout)
        if data.get("format") in {"cx-overload-decisions/1", "cx-evidence/1"}:
            reports.append(data)
        return data

    def query(*params, **kw):
        return run("query", "resolutions", "decode", *params, **kw)

    def cached(*params, **kw):
        return query("--cached", "--require-match", *params, cached=True, **kw)

    def obs(report):
        rows = report["rows"]
        winners = selected(rows)
        require(len(winners) == 2, rows)
        return rows, winners

    summaries = []
    for modules in (False, True):
        name = "module" if modules else "native"
        cwd = folder / name
        caller = cwd/"src/main.cpp"
        decls = cwd/("src/codec.cppm" if modules else "src/codec.hpp")
        pre = "export module codec;\nexport {\n" if modules else ""
        post = "}\n" if modules else ""
        write(cwd/"cx.toml", CONFIG + ("" if modules else
              '[native]\nkind = "app"\nsources = ["src/main.cpp", "src/other.cpp", "src/helper.c"]\n'))
        if not modules:
            write(cwd/"src/other.cpp", "int other() { return 9; }\n")
            write(cwd/"src/helper.c", "int helper(void) { return 4; }\n")
        write(decls, pre+DECLS+post)
        write(caller, ("import codec;\n" if modules else '#include "codec.hpp"\n')+BODY)
        contents = caller.read_bytes()
        run("build")
        old = query("--save", "before")
        first, picks = obs(old)
        require(old["index"] == {"analyzed": 2, "reused": 0}, old["index"])
        if not modules:
            require(any(x["reason"] == "c" for x in old["excluded"]), old["excluded"])
        require(all("long" in f["signature"] for f in picks), picks)
        adl, = named(first, "image")
        require(len(adl["ordinary"]) == len(adl["combined"]), adl)
        require(any(c.get("reason") == "arity" for r in first for c in r.get("candidates", [])), first)
        second = query("--since", "before")
        require(second["changes"] == [] and first == second["rows"], second.get("changes"))
        require(second["index"] == {"analyzed": 0, "reused": 2}, second["index"])
        service = cached("--limit", "1")
        require(service["data"]["truncated"] and service["data"]["rows"] == first[:1], service)
        require(cached()["data"]["rows"] == first, "cached event drift")
        modified = {"src/main.cpp": contents.decode() + "// pending edit\n"}
        edited = cached("--overlay", "-", overlay=modified, status=1)
        require(edited["data"] is None and edited["freshness"]["status"] == "stale", edited)
        require("src/main.cpp" in edited["freshness"]["unsaved"], edited["freshness"])
        require(cached()["data"]["rows"] == first and caller.read_bytes() == contents,
                "overlay changed saved evidence or files")
        exact = run("query", "resolutions", picks[0]["signature"], "--cached",
                    "--require-match", cached=True)
        require(selected(exact["data"]["rows"]) == picks, exact)
        require("decode" in query(human=True), "missing human presentation")
        # Moving a declaration and adding a nonviable candidate must not
        # produce a false claim that an unchanged caller now selects another function.
        inactive = "inline int decode(int, int, int) { return 4; }\n"
        write(decls, pre+"// declaration moved\n"+DECLS+inactive+post)
        delta = query("--since", "before")
        stable = [c["selection"] for c in delta["changes"] if c["site"]["kind"] == "resolution"]
        require(len(stable) == 2 and all(s["status"] == "same-signatures" and
                s["before"] == s["after"] == [picks[0]["signature"]] for s in stable), stable)
        require("selected signatures unchanged" in query("--since", "before", human=True),
                "a losing candidate was reported as a changed selection")
        write(decls, pre+DECLS+NEW+post)
        stale = cached(status=1)
        require(stale["data"] is None and stale["freshness"]["status"] == "stale", stale)
        new = query("--since", "before")
        rows, picks = obs(new)
        signatures = sorted(c["signature"] for c in picks)
        exact = "int decode@codec(int)" if modules else "int decode(int)"
        require(exact in signatures and any("image::decode" in s for s in signatures), signatures)
        changed, = named(rows, "image")
        require(len(changed["combined"]) > len(changed["ordinary"]), changed)
        changed_bindings = [c for c in new["changes"] if c["site"]["kind"] == "resolution"]
        require(len(changed_bindings) == 2 and all(c["change"] == "changed" for c in changed_bindings),
                changed_bindings)
        require(all(c["selection"]["status"] == "changed-signatures" and
                    c["selection"]["before"] != c["selection"]["after"]
                    for c in changed_bindings), changed_bindings)
        require(sorted(x for c in changed_bindings for x in c["selection"]["after"]) == signatures,
                changed_bindings)
        require("selected signatures changed" in query("--since", "before", human=True),
                "missing selection delta")
        require(new["index"]["reused"] == (0 if modules else 1), new["index"])
        require(caller.read_bytes() == contents, "caller changed")
        require(cached()["data"]["rows"] == rows, "stale evidence after recompile")
        db = cwd/".cx/cache.sqlite3"
        with sqlite3.connect(db) as conn:
            r = conn.execute("UPDATE records SET value='{}' WHERE key LIKE 'snapshot/resolutions/%'")
            require(r.rowcount >= 2, "missing action-scoped receipts")
        conn.close()
        repaired = query()
        require(repaired["rows"] == rows and repaired["index"]["analyzed"] == 2, repaired["index"])
        require(run("build")["compiled"] == 0, "analysis poisoned the object cache")
        run("run", human=True)
        require(query("--since", "missing", status=1)["error"]["code"] == "resolutions", "baseline")
        require(run("query", "resolutions", "unrelated")["rows"] == [], "false match")
        require(query("--cached", "--save", "bad", status=1, cached=True)["error"]["code"] == "arguments",
                "cached mode wrote a baseline")
        summaries.append({"workflow":name, "beforeEvents":len(first), "afterEvents":len(rows),
                          "callerSha256":hashlib.sha256(contents).hexdigest(),
                          "changedSites":len(changed_bindings), "selected":signatures,
                          "unchangedDespiteNewCandidate":len(stable),
                          "reused":new["index"]["reused"]})
        print("Passed", name, "binding changes, caching and stale inputs", flush=True)
    if args.responses:
        write(args.responses, json.dumps(reports))
    if args.validate:
        from jsonschema import Draft202012Validator
        validator = Draft202012Validator(json.loads((ROOT/"schema/automation.schema.json").read_bytes()))
        for report in reports:
            validator.validate(report)
    return {"format":"cx.overload-checks/1", "host":os.name, "commands":commands,
            "reports":len(reports), "schemaChecks":len(reports) if args.validate else 0,
            "workflows":summaries}


if __name__ == "__main__":
    p = ArgumentParser(description=__doc__)
    p.add_argument("--cx", type=Path, required=True)
    p.add_argument("--cxc", type=Path, required=True)
    p.add_argument("--tmp", type=Path, required=True)
    p.add_argument("--out", type=Path)
    p.add_argument("--validate", action="store_true")
    p.add_argument("--responses", type=Path)
    args = p.parse_args()
    args.cx = args.cx.resolve(strict=True)
    args.cxc = args.cxc.resolve(strict=True)
    args.tmp.mkdir(exist_ok=True, parents=True)
    with tempfile.TemporaryDirectory(dir=args.tmp, prefix="cx bindings ") as td:
        result = exercise(args, Path(td))
    if args.out:
        write(args.out, json.dumps(result, indent=2)+"\n")
    print("Passed", result["commands"], "commands,", result["schemaChecks"], "schema checks")
