#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Real project-directory and child argv regression for the linked CX host."""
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
        (root/"working area").mkdir()
        directory=root/"working area"
        def run(*argv,status=0,cwd=root):
            r=subprocess.run([cx,*argv],cwd=cwd,capture_output=True,timeout=120)
            assert r.returncode==status,(argv,r.returncode,r.stdout,r.stderr)
            return r.stdout
        assert b"COMMANDS" in run("-C",str(directory),"--help")
        v1=run("--help","--json",cwd=directory)
        assert run("--json","--directory=working area","--help")==v1
        manifest=json.loads(run("-C",str(directory),"help","--format=json-v2"))
        assert any(o["name"]=="--directory" and o["scope"]=="global-prefix" for o in manifest["globalOptions"])
        run("-Cworking area","new","sample")
        assert (directory/"sample"/"cx.toml").is_file()
        assert not (root/"sample").exists()
        direct=run("project","config","--toml",cwd=directory/"sample")
        assert run("--directory=working area/sample","project","config","--toml")==direct
        # Existing Command validation treats conflicts by option presence:
        # --json=false keeps human output, but the explicitly supplied option
        # still conflicts with --toml. Preserve this legacy behavior.
        assert run("--json=false","project", "config","--toml",cwd=directory/"sample",status=108)==b""
        assert run("--json=false","--directory=working area/sample","project","config","--toml",status=108)==b""
        assert run("--json=false","--directory=working area","--help")==run("--help",cwd=directory)
        row=json.loads(run("--json","-C","absent","project","config",status=1))
        assert row["error"]["code"]=="directory"
        for invalid in [("-C","--json"),("--directory=","--json"),
                        ("-C","working area","--directory=working area","--json")]:
            assert json.loads(run(*invalid,"--help",status=114))["exitCode"]==114
        # Only prefix options are accepted; the leaf parser owns the rest.
        run("project","config","-C","working area",status=109)
        # Compile/run an actual standalone source with the configured CXC SDK.
        # CLI cwd is selected before project/file discovery; child --cwd
        # remains command-specific and -- preserves all child options.
        (directory/"print.cpp").write_text(
            'import std;\n'
            'int main(int argc,char**argv){std::println("DIR:{}",std::filesystem::current_path().filename().string());'
            'for(int i=1;i<argc;++i)std::println("ARG:{}",argv[i]);}\n')
        child=run("-C","working area","run","print.cpp","--compiler","cxc",
                  "--","-C","--json","--directory=child")
        for expected in (b"DIR:working area",b"ARG:-C",b"ARG:--json",b"ARG:--directory=child"):
            assert expected in child,(expected,child)
        print("global-prefix directory workflow and child argv passed")
if __name__=="__main__":
    main()
