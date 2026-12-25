#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Exercise the real CX executable: discovery only, no workspace mutations."""
import argparse
import json
import subprocess
import tempfile
from pathlib import Path

def main():
    p = argparse.ArgumentParser()
    p.add_argument("--cx", type=Path, required=True)
    p.add_argument("--reference", type=Path, required=True)
    p.add_argument("--work", type=Path, required=True)
    args = p.parse_args()
    new, old = args.cx.resolve(strict=True), args.reference.resolve(strict=True)
    with tempfile.TemporaryDirectory(dir=args.work) as cwd:
        def run(exe, *argv):
            r = subprocess.run([exe, *argv], cwd=cwd, capture_output=True, timeout=60)
            assert r.returncode == 0, (argv,r.returncode,r.stderr)
            assert not r.stderr, (argv,r.stderr)
            return r.stdout
        v1_raw = run(new,"--help","--json")
        assert v1_raw == run(old,"--help","--json")
        v1 = json.loads(v1_raw)
        v2 = json.loads(run(new,"help","--format=json-v2"))
        assert v2["format"] == "cx-cli/2" and v2["schema"] == 2
        assert v2["version"] == v1["version"]
        old_commands = {x["name"]:x for x in v1["commands"]}
        paths = {tuple(x["path"]):x for x in v2["commands"]}
        assert len(paths) == len(v2["commands"]) == len(old_commands)-1
        covered = set()
        for path, entry in paths.items():
            assert path and entry["category"] == (path[0] if len(path)>1 else "root")
            handler = entry["legacyHandler"]
            covered.add(handler)
            previous = old_commands[handler]
            assert {tuple(o["names"]) for o in entry["options"]} == {tuple(o["names"]) for o in previous["options"]}
            assert entry["output"]["json"] == previous["json"]
            assert entry["output"]["jsonLines"] == previous["jsonLines"]
            assert entry["output"]["dedicatedStream"] != previous["json"]
            for alias in entry["aliases"]:
                assert len(alias) == 1 and alias[0] in old_commands
                covered.add(alias[0])
            # Canonical path is actually accepted and resolves to the same v1 record.
            leaf_help = json.loads(run(new,*path,"--json","--help"))
            assert leaf_help["commands"] == [previous], path
        assert covered == set(old_commands)
        assert paths[("pkg","info")]["aliases"] == [["info"],["show"]]
        assert not ("sync",) in paths
        assert paths[("ide","lsp")]["output"]["dedicatedStream"]
        assert next(x for x in paths[("build",)]["options"] if x["name"]=="--jobs")["validation"]["kind"] == "range"
        assert not list(Path(cwd).iterdir())
    print("cx-cli/2 discovery and cx-cli/1 compatibility passed")

if __name__ == "__main__":
    main()
