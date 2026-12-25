#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Check native Clang include, PCH, generated-header and volatile-input boundaries."""
import argparse
import hashlib
import importlib.util
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile

sys.dont_write_bytecode = True
_helper = importlib.util.spec_from_file_location(
    "_cx_analysis_headers_fixture", Path(__file__).with_name("analysis_headers.py"))
common = importlib.util.module_from_spec(_helper)
sys.modules[_helper.name] = common
_helper.loader.exec_module(common)


CASES = ("external-header", "include-shadow", "missing-header", "pch-header", "pch-binary", "generated-header")
HEADER_A = b"#pragma once\ninline int target(long){return 1;}\n"
HEADER_B = b"#pragma once\ninline int target(char){return 2;}\n"


def put(file, contents):
    file.parent.mkdir(parents=True, exist_ok=True)
    file.write_bytes(contents if isinstance(contents, bytes) else contents.encode())


def state(project):
    return {**common.records(project, "facts/%"), **common.records(project, "latest/semantic"),
            **common.records(project, "semantic/baseline")}


class Suite(common.Suite):
    def __init__(self, args, root, kind):
        super().__init__(args, root)
        self.kind, self.args = kind, args
        self.plan, self.events = self.control / "hook.json", self.control / "events.jsonl"
        self.backup = self.control / "backup"
        self.wrapper = self.control / "transparent-clang++"
        self.includes = [self.control / "early", self.control / "late"]
        for folder in self.includes:
            folder.mkdir()
        settings = {"compiler": str(self.clang), "project": str(self.project),
                    "control": str(self.control), "plan": str(self.plan),
                    "events": str(self.events), "backup": str(self.backup)}
        self.wrapper.write_text("#!/usr/bin/python3\n"
            "import hashlib,json,os,sqlite3,sys\nfrom pathlib import Path\n"
            "settings=" + repr(settings) + "\n"
            "args=sys.argv[1:]; plan=Path(settings['plan'])\n"
            "if args==['-print-resource-dir'] and plan.exists():\n"
            "    action=json.loads(plan.read_text()); plan.unlink()\n"
            "    project=Path(settings['project']); database=project/'.cx/cache.sqlite3'\n"
            "    with sqlite3.connect(database.as_uri()+'?mode=ro',uri=True) as conn:\n"
            "        row=conn.execute(\"SELECT value FROM records WHERE key='snapshot/build'\").fetchone()\n"
            "        build=json.loads(row[0]) if row else None\n"
            "    target=next((project/'.cx/generated').rglob('api.hpp')) if action['kind']=='generated-header' else Path(action['target'])\n"
            "    if action['kind']=='pch-binary':target=Path(build['precompiledHeaders'][0]['binary'])\n"
            "    allowed=[project.resolve(),Path(settings['control']).resolve()]\n"
            "    if target.is_symlink() or not any(target.parent.resolve().is_relative_to(p) for p in allowed):\n"
            "        raise RuntimeError('refusing non-private header mutation')\n"
            "    created=not target.exists(); old=b'' if created else target.read_bytes()\n"
            "    stat=None if created else target.stat(); Path(settings['backup']).write_bytes(old)\n"
            "    target.write_bytes(old+b'\\n' if action['kind']=='pch-binary' else bytes.fromhex(action['replacement']))\n"
            "    if stat:os.utime(target,ns=(stat.st_atime_ns,stat.st_mtime_ns))\n"
            "    event={'kind':action['kind'],'target':str(target),'created':created,'build':build,\n"
            "        'beforeSha256':hashlib.sha256(old).hexdigest(),\n"
            "        'afterSha256':hashlib.sha256(target.read_bytes()).hexdigest(),\n"
            "        'atimeNs':stat.st_atime_ns if stat else 0,'mtimeNs':stat.st_mtime_ns if stat else 0}\n"
            "    with open(settings['events'],'a') as out:out.write(json.dumps(event)+'\\n')\n"
            "os.execv(settings['compiler'],[settings['compiler'],*args])\n")
        self.wrapper.chmod(0o755)

    def run(self, *arguments, cached=False):
        env = {key: value for key, value in os.environ.items()
               if not key.startswith("CX_") and key not in ("CPATH", "CPLUS_INCLUDE_PATH", "C_INCLUDE_PATH")}
        env.update(CX_CXX=str(self.wrapper), PATH="/usr/bin:/bin", NO_COLOR="1",
                   CPATH=os.pathsep.join(map(str, self.includes)), PYTHONDONTWRITEBYTECODE="1")
        if cached:
            for name in ("CX_CXX", "CX_CXC", "CX_SCANNER"):
                env[name] = str(self.control / "forbidden-compiler")
        command = [self.cx, *arguments, "--offline", "--json"]
        if not cached:
            command += ["--compiler", "clang", "-j", "1"]
            if self.kind == "generated-header":
                command.append("--allow-tools")
        child = subprocess.run(command, cwd=self.project, env=env, capture_output=True,
                               text=True, timeout=300)
        try:
            response = json.loads(child.stdout)
        except ValueError:
            response = None
        result = {"arguments": list(arguments), "exitCode": child.returncode,
                  "response": response, "stdout": child.stdout, "stderr": child.stderr}
        self.commands.append(result)
        self.check(response is not None, "JSON response " + str(len(self.commands)), result)
        if self.validate:
            error = next(self.validate.iter_errors(response), None)
            self.check(error is None, "schema response " + str(len(self.commands)),
                       (error.json_path, error.message[:650]) if error else None)
        print(self.kind, len(self.commands), arguments, child.returncode, flush=True)
        return result

    def exercise(self):
        p = self.project
        config = '[package]\nname="headers"\ncpp=23\n[safety]\nmode="legacy"\n'
        native = self.kind != "volatile-module"
        if native:
            config += '[native]\nkind="static"\nsources=["main.cpp"]\n'
        header = self.control / "external.hpp"
        source = '#include ' + json.dumps(str(header)) + '\nint run(){return target(0);}\n'
        put(header, HEADER_A)
        target = header
        if self.kind == "include-shadow":
            target = self.includes[0] / "api.hpp"
            put(self.includes[1] / "api.hpp", HEADER_A)
            source = '#include <api.hpp>\nint run(){return target(0);}\n'
        elif self.kind == "missing-header":
            target = self.includes[0] / "optional.hpp"
            source = ('#if __has_include(<optional.hpp>)\n#include <optional.hpp>\n#else\n'
                      'inline int target(long){return 1;}\n#endif\nint run(){return target(0);}\n')
        elif self.kind.startswith("pch-"):
            put(p / "prefix.hpp", '#include ' + json.dumps(str(header)) + '\n')
            config += '[native.precompile]\nheaders=["prefix.hpp"]\n'
            source = 'int run(){return target(0);}\n'
        elif self.kind == "generated-header":
            config += ('[native.generate-header]\nprogram="python3"\nscript="generate.py"\n'
                       'output="api.hpp"\ncache=true\n')
            put(p / "generate.py", 'print(' + repr(HEADER_A.decode()) + ', end="")\n')
            source = '#include <api.hpp>\nint run(){return target(0);}\n'
        elif self.kind.startswith("volatile-"):
            source = 'const char* stamp=__TIME__;\nint main(){return 0;}\n'
        put(p / "cx.toml", config)
        put(p / ("main.cpp" if native else "src/main.cpp"), source)
        first = self.run("inspect", "ast", "--save", "baseline")
        if self.kind == "volatile-native":
            self.check(first["exitCode"] == 1 and
                       first["response"].get("error", {}).get("code") == "evidence" and
                       not common.records(p, "facts/%"),
                       "volatile native action does not invent a reusable dependency proof", first)
            self.observed = {"boundary": "native volatile inputs fail closed", "first": first}
            return
        self.check(first["exitCode"] == 0 and
                   first["response"].get("inputValidation", {}).get("factsProtocol") == 2,
                   "successful observations declare input protocol v2", first)
        if self.kind == "volatile-module":
            warm = self.run("inspect", "ast")
            cached = self.run("inspect", "query", "calls", "main", "--cached", "--require-match", cached=True)
            self.check(first["response"]["inputValidation"]["workspaceComplete"] is False and
                       warm["exitCode"] == 0 and warm["response"]["index"]["reused"] == 0 and
                       not common.records(p, "facts/%"),
                       "incomplete module observations are not reused as raw facts", warm)
            self.check(cached["exitCode"] == 1 and cached["response"].get("data") is None and
                       cached["response"].get("freshness", {}).get("status") == "incomplete",
                       "cached require-match refuses incomplete module observations", cached)
            self.observed = {"boundary": "module volatile results are observations without complete freshness",
                             "first": first, "warm": warm, "cached": cached}
            return
        self.check(common.signatures(first["response"]) == ["int (long)"] and
                   first["response"]["inputValidation"]["externalInputsChecked"] is True and
                   first["response"]["inputValidation"]["phase"] == "indexing",
                   "native header A is captured at index time", first)
        warm = self.run("inspect", "ast")
        self.check(warm["exitCode"] == 0 and warm["response"]["index"] == {"analyzed": 0, "reused": 1},
                   "unchanged native header facts are reusable", warm)
        before = state(p)
        put(self.plan, json.dumps({"kind": self.kind, "target": str(target),
                                   "replacement": HEADER_B.hex()}))
        changed = None
        try:
            failed = self.run("inspect", "ast")
            changed = json.loads(self.events.read_text().splitlines()[-1]) if self.events.exists() else None
            self.observed.update(failure=failed, event=changed)
            self.check(failed["exitCode"] == 1 and failed["response"].get("error", {}).get("code") == "stale",
                       "a changed actual header or include namespace is stale", failed)
            self.check(state(p) == before, "failed inspection preserves published evidence and raw fact cache")
        finally:
            if changed:
                target = Path(changed["target"])
                if changed["created"]:
                    target.unlink()
                else:
                    target.write_bytes(self.backup.read_bytes())
                    os.utime(target, ns=(changed["atimeNs"], changed["mtimeNs"]))
        self.check(changed is not None and changed["build"]["compiler"]["family"] == "clang" and
                   changed["beforeSha256"] != changed["afterSha256"],
                   "the transparent hook runs after the actual Clang build", changed)
        restored = self.run("inspect", "ast")
        self.check(restored["exitCode"] == 0 and restored["response"]["calls"] == warm["response"]["calls"],
                   "restoring the input yields the original facts", restored)
        if self.kind == "external-header":
            header.write_bytes(HEADER_B)
            try:
                cached = self.run("inspect", "query", "calls", "target", "--cached", "--require-match", cached=True)
                self.check(cached["exitCode"] == 0 and
                           cached["response"].get("freshness", {}).get("status") == "recorded-inputs-match" and
                           "external files" in cached["response"]["freshness"]["scope"] and
                           "not checked" in cached["response"]["freshness"]["scope"] and
                           cached["response"]["data"]["inputValidation"]["phase"] == "indexing",
                           "cached local matching explicitly excludes current external-file validation", cached)
                self.observed["cachedExternalBoundary"] = cached
            finally:
                header.write_bytes(HEADER_A)
        self.check(hashlib.sha256(self.cx.read_bytes()).hexdigest() == self.cx_sha,
                   "the CX tool remains unchanged")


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
    result = {"format": "cx.analysis-native-inputs-tests/1", "ok": False,
              "cxSha256": hashlib.sha256(args.cx.read_bytes()).hexdigest(), "cases": []}
    try:
        with tempfile.TemporaryDirectory(prefix="CX native input boundaries ", dir=args.work) as temporary:
            for kind in (*CASES, "volatile-native", "volatile-module"):
                root = Path(temporary) / kind
                root.mkdir()
                suite = Suite(args, root, kind)
                try:
                    suite.exercise()
                finally:
                    result["cases"].append({"case": kind, **suite.report(True)})
        result["ok"] = True
    except Exception as error:
        result["error"] = str(error)
        if result["cases"]:
            result["cases"][-1]["ok"] = False
        raise
    finally:
        if args.out:
            args.out.parent.mkdir(parents=True, exist_ok=True)
            args.out.write_text(json.dumps(result, indent=2) + "\n")
    print(f"Passed {sum(len(c['checks']) for c in result['cases'])} native input checks "
          f"in {sum(c['commands'] for c in result['cases'])} commands")


if __name__ == "__main__":
    main()
