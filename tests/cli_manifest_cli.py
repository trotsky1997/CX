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
    p.add_argument("--work", type=Path, required=True)
    args = p.parse_args()
    new = args.cx.resolve(strict=True)
    with tempfile.TemporaryDirectory(dir=args.work) as cwd:
        def run(exe, *argv):
            r = subprocess.run([exe, *argv], cwd=cwd, capture_output=True, timeout=60)
            assert r.returncode == 0, (argv,r.returncode,r.stderr)
            assert not r.stderr, (argv,r.stderr)
            return r.stdout
        v2 = json.loads(run(new,"help","--format=json-v2"))
        assert v2 == json.loads(run(new,"--help","--json"))
        assert v2["format"] == "cx-cli/2" and v2["schema"] == 2
        paths = {tuple(x["path"]):x for x in v2["commands"]}
        assert len(paths) == len(v2["commands"])
        assert ("sync",) in paths and ("pkg","info") in paths and ("show",) not in paths
        for path, entry in paths.items():
            assert entry["aliases"] == [] and "legacyHandler" not in entry
            assert entry["category"] == (path[0] if len(path)>1 else "root")
            leaf_help = json.loads(run(new,*path,"--json","--help"))
            assert leaf_help["commands"] == [entry], path
        for group in {path[0] for path in paths if len(path)>1}:
            found=json.loads(run(new,group,"--json","--help"))["commands"]
            assert {tuple(e["path"]) for e in found} == {p for p in paths if len(p)>1 and p[0]==group}
        assert paths[("ide","lsp")]["output"]["dedicatedStream"]
        assert next(x for x in paths[("build",)]["options"] if x["name"]=="--jobs")["validation"]["kind"] == "range"
        assert not list(Path(cwd).iterdir())
    print("canonical-only cx-cli/2 discovery passed")

if __name__ == "__main__":
    main()
