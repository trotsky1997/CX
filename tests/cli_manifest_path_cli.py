#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Real manifest selection from another working directory, no compiling."""
import argparse
import json
from pathlib import Path
import subprocess
import tempfile


def main():
    p=argparse.ArgumentParser()
    p.add_argument("--cx",type=Path,required=True)
    p.add_argument("--work",type=Path,required=True)
    args=p.parse_args()
    cx=args.cx.resolve(strict=True)
    with tempfile.TemporaryDirectory(dir=args.work) as tmp:
        root=Path(tmp)
        def run(*argv,status=0,cwd=root):
            r=subprocess.run([cx,*argv],cwd=cwd,capture_output=True,timeout=60)
            assert r.returncode==status,(argv,r.returncode,r.stdout,r.stderr)
            return r.stdout
        run("new","alpha")
        run("new","beta")
        run("new","work","--workspace")
        alpha, beta = root/"alpha", root/"beta"
        expected=run("project","config","--toml",cwd=alpha)
        assert run("--manifest-path",str(alpha/"cx.toml"),"project","config","--toml",cwd=beta)==expected
        assert run("project","config","--toml",cwd=beta)!=expected
        # Relative explicit manifest uses post--directory cwd regardless of ordering.
        for tokens in [
            ("--manifest-path=../alpha/cx.toml","-C","beta","--json","project","metadata"),
            ("-C","beta","--json","--manifest-path","../alpha/cx.toml","project","metadata"),
        ]:
            row=json.loads(run(*tokens))
            assert row["root"]==str(alpha.resolve()) and row["current"]=="alpha",row
        for selected, current in [
            ("work/cx.toml","app"),
            ("work/packages/core/cx.toml","core"),
        ]:
            row=json.loads(run("--manifest-path",selected,"project","metadata","--json"))
            assert row["root"]==str((root/"work").resolve()) and row["current"]==current,row
        (beta/"other.toml").write_text("[package]\nname='bad'\n")
        for selected in [str(beta),str(beta/"other.toml"),str(root/"missing"/"cx.toml")]:
            row=json.loads(run("--manifest-path",selected,"project","metadata","--json",status=1))
            assert row["error"]["code"]=="manifest-path"
        for argv in [
            ("--manifest-path=",),
            ("--manifest-path","--json"),
            ("--manifest-path","alpha/cx.toml","--manifest-path=beta/cx.toml"),
        ]:
            assert json.loads(run("--json",*argv,"project","metadata",status=114))["exitCode"]==114
        row=json.loads(run("--manifest-path","alpha/cx.toml","run","standalone.cpp","--json","--","--manifest-path","child",status=1))
        assert row["error"]["code"]=="manifest-path"
        row=json.loads(run("help","--format=json-v2"))
        field=next(f for f in row["globalOptions"] if f["name"]=="--manifest-path")
        assert field["supportedPaths"]==[["project","config"],["project","metadata"],["project","plan"],["build"],["run"],["check"],["test"],["lock"],["sync"],["add"],["remove"],["pkg","tree"],["update"],["pkg","why"]]
        print("manifest path read-only config/metadata and workspace selection passed")
if __name__=="__main__":
    main()
