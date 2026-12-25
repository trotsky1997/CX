#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Exercise sealed native Cpp2 replay with real, privately copied tool prefixes."""
import argparse
import hashlib
import json
import os
import runpy
from pathlib import Path
import shutil
import sqlite3
import subprocess
import tempfile


ROOT = Path(__file__).resolve().parents[1]
CASES = ("source", "generated", "h2", "generated-header", "source-map", "local-header",
         "external-header", "support-header", "component-manifest", "cxc-sdk-manifest", "translator",
         "cxc-driver", "cxc-frontend", "latest-and-generated", "generated-shadow")


def digest(file):
    return hashlib.sha256(file.read_bytes()).hexdigest()


def put(file, contents):
    file.parent.mkdir(parents=True, exist_ok=True)
    file.write_bytes(contents if isinstance(contents, bytes) else contents.encode())


def snapshots(project, pattern):
    database = project / ".cx/cache.sqlite3"
    if not database.exists():
        return {}
    with sqlite3.connect(database.as_uri() + "?mode=ro", uri=True) as conn:
        rows = conn.execute("SELECT key,value FROM records WHERE key LIKE ? ORDER BY key",
                            ("snapshot/" + pattern,)).fetchall()
    return {key: json.loads(value) for key, value in rows}


def semantic_state(project):
    return {**snapshots(project, "latest/semantic"), **snapshots(project, "semantic/baseline"),
            **snapshots(project, "facts/%")}


def resolve_tools(args):
    for name in ("cx", "cxc", "cxc_root", "clang"):
        setattr(args, name, getattr(args, name).resolve(strict=True))
    expected = args.cxc_root / "bin" / ("cxc.exe" if os.name == "nt" else "cxc")
    if not expected.is_file() or not args.cxc.samefile(expected):
        raise ValueError("--cxc must be the driver in --cxc-root")


class Suite:
    def __init__(self, args, root):
        self.args, self.root = args, root
        self.project, self.control = root / "project", root / "control"
        self.project.mkdir()
        self.control.mkdir()
        self.checks, self.commands, self.cases, self.setup_commands = [], [], [], []
        self.validator = None
        if args.validate:
            from jsonschema import Draft202012Validator
            schema = json.loads((ROOT / "schema/automation.schema.json").read_bytes())
            Draft202012Validator.check_schema(schema)
            self.validator = Draft202012Validator(schema)
        expected = args.cxc_root / "bin" / args.cxc.name
        self.check(args.cxc.samefile(expected), "driver and frontend use one source CXC SDK")
        source_sdk = json.loads((args.cxc_root / "share/cxc/sdk.json").read_bytes())
        component_api = runpy.run_path(str(ROOT / "tools/cxc_cpp2.py"))
        component_api["inspect"](args.cxc_root, source_sdk["host"], source_sdk)
        self.source_tools = {"cx": args.cx, "clang": args.clang, "cxc": args.cxc,
                             "cppfront": args.cxc_root / "libexec/cxc/cppfront",
                             "cxcFrontend": args.cxc_root / source_sdk["frontend"],
                             "cxcSdkManifest": args.cxc_root / "share/cxc/sdk.json",
                             "componentManifest": args.cxc_root / "share/cxc/cpp2.json"}
        component = json.loads(self.source_tools["componentManifest"].read_bytes())
        self.component_files = component["files"]
        self.source_tools.update({"component/" + name: args.cxc_root / name for name in self.component_files})
        self.source_digests = {name: digest(file) for name, file in self.source_tools.items()}
        self.cxc_root = root / "cxc-prefix"
        shutil.copytree(args.cxc_root, self.cxc_root, symlinks=True)
        self.cxc = self.cxc_root / "bin" / args.cxc.name
        self.component_executable = self.cxc_root / component["executable"]
        self.component_include = self.cxc_root / component["include"]
        self.cx_root = root / "cx-prefix"
        (self.cx_root / "bin").mkdir(parents=True)
        self.cx = self.cx_root / "bin" / args.cx.name
        shutil.copy2(args.cx, self.cx)
        worker = args.cx.parent / ("cx-clang-worker.exe" if os.name == "nt" else "cx-clang-worker")
        shutil.copy2(worker, self.cx_root / "bin" / worker.name)
        for name in ("lib", "share", "include", "sdk"):
            source = args.cx.parent.parent / name
            if source.is_dir():
                (self.cx_root / name).symlink_to(source, target_is_directory=True)
        self.plan, self.events = self.control / "hook.json", self.control / "events.jsonl"
        self.backup = self.control / "mutation-original.bin"
        self.wrapper = self.control / "transparent-clang++"
        self.env = {key: value for key, value in os.environ.items()
                    if not key.startswith("CX_") and key not in {
                        "CC", "CXX", "CPATH", "CPLUS_INCLUDE_PATH", "C_INCLUDE_PATH", "LIBRARY_PATH",
                        "COMPILER_PATH", "GCC_EXEC_PREFIX", "LD_LIBRARY_PATH", "LD_PRELOAD"}}
        self.env.update(PATH="/usr/bin:/bin", CX_CXC=str(self.cxc), CX_CXX=str(self.wrapper),
                        NO_COLOR="1", PYTHONDONTWRITEBYTECODE="1")
        frontend = subprocess.run([self.cxc, "-print-prog-name=cc1plus"], env=self.env,
                                  capture_output=True, text=True, check=True, timeout=30).stdout.strip()
        self.frontend = Path(frontend).resolve(strict=True)
        self.check(self.frontend.is_relative_to(self.cxc_root),
                   "the copied CXC resolves its private frontend", str(self.frontend))
        settings = {"compiler": str(args.clang), "project": str(self.project),
                    "plan": str(self.plan), "events": str(self.events), "backup": str(self.backup),
                    "cxcRoot": str(self.cxc_root), "cxc": str(self.cxc), "frontend": str(self.frontend),
                    "external": str(self.control / "external.hpp"), "control": str(self.control)}
        self.wrapper.write_text("#!/usr/bin/python3\n" +
            "import json,os,sqlite3,sys,hashlib\nfrom pathlib import Path\n" +
            "settings=" + repr(settings) + "\n" +
            "args=sys.argv[1:]\n" +
            "plan=Path(settings['plan'])\n" +
            "if args == ['-print-resource-dir'] and plan.exists():\n" +
            "    action=json.loads(plan.read_text()); plan.unlink()\n" +
            "    database=Path(settings['project'])/'.cx/cache.sqlite3'\n" +
            "    with sqlite3.connect(database.as_uri()+'?mode=rw',uri=True) as conn:\n" +
            "        row=conn.execute(\"SELECT value FROM records WHERE key='snapshot/build'\").fetchone()\n" +
            "        build=json.loads(row[0]) if row else None\n" +
            "        case=action['case']; target=None; changed_latest=False\n" +
            "        if case in ('latest-only','latest-and-generated'):\n" +
            "            fake={'untrustedMutableLatest':True,'sourceInputId':'0'*64}\n" +
            "            conn.execute(\"UPDATE records SET value=? WHERE key='snapshot/build'\",(json.dumps(fake),))\n" +
            "            changed_latest=True\n" +
            "    unit=next(u for u in build['units'] if 'generatedSource' in u)\n" +
            "    front=unit['frontend']; nested=next(i for i in front['inputs'] if i['source'].endswith('.h2'))\n" +
            "    targets={'source':unit['source'],'generated':unit['generatedSource'],\n" +
            "        'h2':nested['source'],'generated-header':nested['generated'],\n" +
            "        'source-map':next(i['sourceMap'] for i in front['inputs'] if i['source']==unit['source']),\n" +
            "        'local-header':str(Path(settings['project'])/'api.hpp'),\n" +
            "        'external-header':settings['external'],\n" +
            "        'support-header':str(Path(settings['cxcRoot'])/'include/cxc/cpp2/cpp2util.h'),\n" +
            "        'component-manifest':front['componentManifest'],'cxc-sdk-manifest':front['cxcSdkManifest'],\n" +
            "        'translator':front['path'],\n" +
            "        'cxc-driver':settings['cxc'],'cxc-frontend':settings['frontend'],\n" +
            "        'latest-and-generated':unit['generatedSource'],\n" +
            "        'generated-shadow':str(Path(unit['generatedSource']).parent/'api.hpp')}\n" +
            "    event={'case':case,'build':build,'latestChanged':changed_latest}\n" +
            "    if case in targets:\n" +
            "        target=Path(targets[case]); created=case=='generated-shadow'\n" +
            "        resolved=target.parent.resolve(strict=True)/target.name if created else target.resolve(strict=True)\n" +
            "        allowed=[Path(settings[x]).resolve() for x in ('project','cxcRoot','control')]\n" +
            "        allowed.append(Path(settings['cxc']).parent.parent.resolve())\n" +
            "        if target.is_symlink() or not any(resolved.is_relative_to(p) for p in allowed):\n" +
            "            raise RuntimeError('refusing to mutate a non-private path')\n" +
            "        if created:\n" +
            "            if target.exists():raise RuntimeError('shadow fixture path already exists')\n" +
            "            target.write_text('#pragma once\\ninline int target(char){return 7;}\\n')\n" +
            "            event.update(target=str(target),created=True,beforeSha256=None,\n" +
            "                afterSha256=hashlib.sha256(target.read_bytes()).hexdigest())\n" +
            "        else:\n" +
            "            old=target.read_bytes(); stat=target.stat(); Path(settings['backup']).write_bytes(old)\n" +
            "            target.write_bytes(old+b'\\n')\n" +
            "            event.update(target=str(target),created=False,beforeSha256=hashlib.sha256(old).hexdigest(),\n" +
            "                afterSha256=hashlib.sha256(target.read_bytes()).hexdigest(),\n" +
            "                beforeAtimeNs=stat.st_atime_ns,beforeMtimeNs=stat.st_mtime_ns)\n" +
            "    with open(settings['events'],'a') as out:out.write(json.dumps(event)+'\\n')\n" +
            "os.execv(settings['compiler'],[settings['compiler'],*args])\n")
        self.wrapper.chmod(0o755)
        request = [self.cx, "tool", "cppfront", "info", "--json"]
        info = subprocess.run(request, cwd=self.control, env=self.env, capture_output=True,
                              text=True, timeout=args.timeout)
        data = json.loads(info.stdout)
        self.setup_commands.append({"argv": list(map(str, request)), "exitCode": info.returncode,
                                    "response": data, "stdout": info.stdout, "stderr": info.stderr})
        self.check(info.returncode == 0 and data["provider"] == "cxc" and data["builtin"] is True
                   and Path(data["cxcRoot"]) == self.cxc_root and Path(data["path"]) == self.component_executable,
                   "info JSON selects the same complete private CXC SDK", data)
        self.check(data["componentFiles"] == self.component_files
                   and Path(data["componentManifest"]) == self.cxc_root / "share/cxc/cpp2.json"
                   and data["componentManifestSha256"] == digest(Path(data["componentManifest"]))
                   and data["cxcSdkManifestSha256"] == digest(Path(data["cxcSdkManifest"])),
                   "info JSON binds both inventories and builtin files", data)
        if self.validator:
            error = next(self.validator.iter_errors(data), None)
            self.check(error is None, "info JSON schema", (error.json_path, error.message) if error else None)

    def check(self, ok, name, evidence=None):
        if not ok:
            raise AssertionError((name, evidence))
        self.checks.append(name)

    def event_rows(self):
        return [json.loads(line) for line in self.events.read_text().splitlines()] if self.events.exists() else []

    def run(self, *arguments, status=0, cached=False):
        env = dict(self.env)
        if cached:
            for name in ("CX_CXX", "CX_CXC", "CX_SCANNER"):
                env[name] = str(self.control / "forbidden-compiler")
        # Only the explicitly requested historical prototype needs a direct
        # executable/include adapter. It still uses this single copied SDK;
        # current CX receives no CPPFRONT override and no independent root.
        if getattr(self, "historical", False):
            env.update(CX_CPPFRONT=str(self.legacy_frontend),
                       CX_CPPFRONT_INCLUDE=str(self.legacy_include))
        command = [self.cx, *arguments, "--offline", "--json"]
        if not cached:
            command += ["--compiler", "clang", "-j", "1", "-v"]
        child = subprocess.run(command, cwd=self.project, env=env, capture_output=True,
                               text=True, timeout=self.args.timeout)
        try:
            response = json.loads(child.stdout)
        except ValueError:
            response = None
        row = {"arguments": list(arguments), "exitCode": child.returncode,
               "response": response, "stdout": child.stdout, "stderr": child.stderr}
        self.commands.append(row)
        self.check(response is not None, "JSON response " + str(len(self.commands)), row)
        if self.validator:
            error = next(self.validator.iter_errors(response), None)
            self.check(error is None, "response schema " + str(len(self.commands)),
                       (error.json_path, error.message[:650]) if error else None)
        self.check(child.returncode == status, "exit status " + str(len(self.commands)), row)
        print(f"{len(self.commands):02} {' '.join(arguments)} {child.returncode}", flush=True)
        return response

    def arm(self, case):
        put(self.plan, json.dumps({"case": case}))

    def restore(self, start):
        events = self.event_rows()[start:]
        for event in events:
            if "target" in event:
                target = Path(event["target"])
                if event.get("created"):
                    target.unlink()
                    self.check(not target.exists(), "private shadow removed: " + event["case"])
                else:
                    target.write_bytes(self.backup.read_bytes())
                    os.utime(target, ns=(event["beforeAtimeNs"], event["beforeMtimeNs"]))
                    self.check(digest(target) == event["beforeSha256"], "private input restored: " + event["case"])
            if event["latestChanged"]:
                with sqlite3.connect(self.project / ".cx/cache.sqlite3") as conn:
                    conn.execute("UPDATE records SET value=? WHERE key='snapshot/build'",
                                 (json.dumps(event["build"]),))
        return events

    def exercise(self):
        p = self.project
        put(p / "cx.toml", '[package]\nname="replay"\ncpp=23\n[safety]\nmode="strict"\n'
            '[cppfront]\nmode="mixed"\n[native]\nkind="static"\n'
            'sources=["value.cpp2","ordinary.cpp"]\n')
        put(p / "value.cpp2", '#include "offset.h2"\n#include "api.hpp"\n'
            'value: () -> int = target(0) + offset();\n')
        put(p / "offset.h2", 'offset: () -> int = 41;\n')
        put(p / "api.hpp", '#pragma once\ninline int target(long){return 1;}\n')
        put(self.control / "external.hpp", '#pragma once\ninline int external_value(){return 42;}\n')
        put(p / "ordinary.cpp", '#include ' + json.dumps(str(self.control / "external.hpp")) +
            '\nint ordinary(){return external_value();}\n')
        baseline = self.run("inspect", "ast", "--save", "baseline")
        proof = baseline.get("sourceVerification", {})
        self.check(proof.get("format") == "cx-cpp2-index-replay/1" and
                   proof.get("compiler", {}).get("family") == "cxc" and
                   baseline["compiler"]["family"] == "clang",
                   "report separates CXC acceptance from Clang observations", baseline)
        if not getattr(self, "historical", False):
            build = snapshots(p, "build")["snapshot/build"]
            front = next(u["frontend"] for u in build["units"] if u.get("language") == "cpp2")
            self.check(front["provider"] == "cxc" and Path(front["cxcRoot"]) == self.cxc_root
                       and Path(front["cxcDriver"]) == self.cxc
                       and Path(front["path"]) == self.component_executable
                       and Path(front["include"]) == self.component_include,
                       "production and replay use the same complete CXC SDK", front)
            self.check(front["componentFiles"] == self.component_files
                       and Path(front["componentManifest"]) == self.cxc_root / "share/cxc/cpp2.json"
                       and digest(Path(front["componentManifest"])) == front["componentManifestSha256"]
                       and digest(Path(front["cxcSdkManifest"])) == front["cxcSdkManifestSha256"],
                       "sealed evidence binds component files and both SDK inventories", front)
        self.check(baseline["index"]["analyzed"] == 2,
                   "mixed ordinary and Cpp2 actions are indexed", baseline["index"])
        cpp2_rows = [row for field in ("symbols", "calls", "references") for row in baseline[field]
                     if row.get("generatedLocation", {}).get("logicalLabel") == "value.cpp2"]
        self.check(cpp2_rows and all(row.get("locationPrecision") in ("line", "generated")
                   and "generatedLocation" in row for row in cpp2_rows),
                   "Cpp2 facts retain physical generated positions and explicit precision", cpp2_rows)
        self.check(all((row["source"] == str(p / "value.cpp2") and row["line"] == 3 and
                        row["column"] == 1 and "offset" not in row and "endOffset" not in row)
                       if row["locationPrecision"] == "line" else
                       (row["source"] == row["generatedLocation"]["file"] and
                        row["line"] == row["generatedLocation"]["line"])
                       for row in cpp2_rows),
                   "line maps do not invent Cpp2 byte offsets or map synthetic generated lines", cpp2_rows)
        warm = self.run("inspect", "ast")
        self.check(warm["index"] == {"analyzed": 0, "reused": 2} and
                   warm["sourceVerification"]["proof"] == proof["proof"],
                   "warm indexing reuses facts with the same sealed proof", warm)
        selected_frontend = self.legacy_frontend if getattr(self, "historical", False) else self.component_executable
        self.check(sum(str(selected_frontend) + " -cx-version" in line
                       for line in self.commands[-1]["stderr"].splitlines()) == 1 and
                   "Cppfront  " not in self.commands[-1]["stderr"],
                   "warm replay does not run the translator a second time")
        cached = self.run("inspect", "query", "calls", "target", "--cached", "--require-match", cached=True)
        self.check(cached["data"]["sourceVerification"] == warm["sourceVerification"],
                   "cached CLI preserves sealed provenance", cached)
        before = semantic_state(p)
        start = len(self.event_rows())
        self.arm("latest-only")
        try:
            independent = self.run("inspect", "ast")
            self.check(independent["sourceVerification"]["proof"] == proof["proof"],
                       "mutable latest build is not needed to authorize replay", independent)
        finally:
            latest_events = self.restore(start)
        self.check(len(latest_events) == 1 and latest_events[0]["latestChanged"],
                   "the latest-only fixture actually replaced the build snapshot", latest_events)
        self.check(snapshots(p, "semantic/baseline") == {key: value for key, value in before.items()
                   if key == "snapshot/semantic/baseline"}, "named baseline survived unrelated latest replacement")
        for case in self.args.case or CASES:
            before = semantic_state(p)
            start = len(self.event_rows())
            self.arm(case)
            failure = None
            try:
                flags = ["--rebuild"] if case == "generated-shadow" else []
                failure = self.run("inspect", "ast", *flags, status=1)
                self.check(failure.get("error", {}).get("code") == "stale",
                           "changed sealed input is rejected: " + case, failure)
                self.check(semantic_state(p) == before,
                           "failed replay preserves facts/latest/named baseline: " + case)
            finally:
                changed = self.restore(start)
            self.check(len(changed) == 1 and "target" in changed[0] and
                       changed[0]["beforeSha256"] != changed[0]["afterSha256"],
                       "mutation occurred after a completed CXC build: " + case, changed)
            recovered = self.run("inspect", "ast")
            self.check(recovered["calls"] == warm["calls"] and
                       recovered["sourceVerification"]["compiler"] == proof["compiler"],
                       "restoring the sealed input cannot reuse changed facts: " + case, recovered)
            self.cases.append({"case": case, "event": changed[0], "failure": failure,
                               "recoveryIndex": recovered["index"]})
        original = (p / "ordinary.cpp").read_bytes()
        before = semantic_state(p)
        start = len(self.event_rows())
        put(p / "ordinary.cpp", "int ordinary(){return missing_symbol();}\n")
        try:
            rejected = self.run("inspect", "ast", status=1)
            self.check(rejected.get("error", {}).get("code") in ("compiler", "safety"),
                       "failed production compilation remains a CXC failure", rejected)
            self.check(len(self.event_rows()) == start and semantic_state(p) == before,
                       "failed CXC compilation does not start or publish the Clang index")
        finally:
            put(p / "ordinary.cpp", original)
        self.check(all(digest(path) == self.source_digests[name]
                       for name, path in self.source_tools.items()), "original tool executables remained unchanged")

    def report(self, ok, error=None):
        return {"format": "cx.cpp2-index-replay-tests/1", "ok": ok, "error": error,
                "cxSha256": self.source_digests["cx"], "toolDigests": self.source_digests,
                "toolInputs": {name: {"path": str(file), "sha256": self.source_digests[name]}
                               for name, file in self.source_tools.items()},
                "privateTools": {"cx": str(self.cx), "cxc": str(self.cxc),
                                 "cxcFrontend": str(self.frontend), "cxcRoot": str(self.cxc_root),
                                 "cppfront": str(self.component_executable),
                                 "componentManifest": str(self.cxc_root / "share/cxc/cpp2.json"),
                                 "clangWrapper": str(self.wrapper)},
                "schemaValidated": self.validator is not None, "checks": self.checks,
                "commands": len(self.commands), "responses": self.commands, "cases": self.cases,
                "setupCommands": len(self.setup_commands), "setupResponses": self.setup_commands,
                "totalCommands": len(self.commands) + len(self.setup_commands),
                "scope": "native static, mixed Cpp2/h2 and ordinary C++; no PCH/generators/modules/pure replay"}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cx", type=Path, required=True)
    parser.add_argument("--cxc", type=Path, required=True)
    parser.add_argument("--cxc-root", type=Path, required=True, help="complete host CXC SDK, including built-in Cpp2")
    parser.add_argument("--clang", type=Path, default=Path("/usr/bin/clang++"))
    parser.add_argument("--work", type=Path)
    parser.add_argument("--out", type=Path)
    parser.add_argument("--timeout", type=int, default=720)
    parser.add_argument("--case", choices=CASES, action="append")
    parser.add_argument("--validate", action="store_true")
    args = parser.parse_args()
    try:
        resolve_tools(args)
    except (ValueError, OSError) as error:
        parser.error(str(error))
    if args.work:
        args.work.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="CX Cpp2 sealed replay ", dir=args.work) as temporary:
        suite = Suite(args, Path(temporary).resolve())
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
        print(f"Passed {len(suite.checks)} sealed replay checks in {len(suite.commands)} commands")


if __name__ == "__main__":
    main()
