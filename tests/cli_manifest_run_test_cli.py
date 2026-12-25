#!/usr/bin/env python3
"""Explicit project selection does not silently change caller or test cwd."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile
import unittest

class ManifestRunTest(unittest.TestCase):
    def test_selected_project_and_working_directories(self):
        with tempfile.TemporaryDirectory(prefix="cx-manifest-run-test-") as tmp:
            root = Path(tmp)
            caller, workspace = root/"caller", root/"workspace"
            caller.mkdir()
            (caller/"caller.txt").write_text("caller\n")
            def write(rel,text):
                p = workspace/rel
                p.parent.mkdir(parents=True,exist_ok=True)
                p.write_text(text)
            write("cx.toml",'[workspace]\ndefault="app"\n[workspace.members]\napp="app"\nunit="unit"\ncustom="custom"\nbad="bad"\n')
            for name, kind in (("app","app"),("unit","test"),("custom","test"),("bad","test")):
                label = 'label="unit"\n' if kind == "test" else ""
                directory = 'directory="custom-cwd"\n' if name == "custom" else ""
                write(f"{name}/cx.toml",f"""[package]
name="{name}"
version="0.1.0"
cpp=29
[toolchain]
compiler="cxc"
channel="preview"
[native]
kind="{kind}"
{label}{directory}modules=false
sources=["{name}/main.cpp"]
""")
            write("app/main.cpp", '#include <cstdio>\n#include <cstring>\nint main(int n,char** a){auto f=std::fopen("caller.txt","r"); if(!f)return 2; std::fclose(f); if(n!=3||std::strcmp(a[1],"--manifest-path")||std::strcmp(a[2],"child"))return 3;std::puts("caller");}\n')
            # Competing marker files distinguish actual cwd observably.
            test_source = r"""#include <cstdio>
int main(){auto f=std::fopen("unit.txt","r"); if(!f)return 8; char b[64]{};
if(std::fscanf(f,"%63s",b)!=1)return 9;
std::fclose(f);std::printf(R"(CX_RESULT {"cwd":"%s"})" "\n",b);return EXIT;}
"""
            for name, code in (("unit",0),("custom",0),("bad",7)):
                write(f"{name}/main.cpp",test_source.replace("EXIT",str(code)))
            write("unit.txt","workspace\n")
            write("unit/unit.txt","member\n")
            write("custom-cwd/unit.txt","configured\n")
            write("bad/unit.txt","failure-member\n")
            env={**os.environ,"NO_COLOR":"1"}
            def invoke(cwd,*args,code=0):
                p=subprocess.run([CX,*args],cwd=cwd,env=env,capture_output=True,text=True,timeout=120)
                self.assertEqual(p.returncode,code,p.stdout+p.stderr);return p
            # Separate lock contexts in the selected project, not in caller.
            invoke(caller,"--manifest-path",str(workspace/"cx.toml"),"lock","-p","app","--offline")
            invoke(root,"-C","caller","--manifest-path=../workspace/cx.toml","lock",
                   "-p","unit","--dev","--offline")
            for member in ("custom","bad"):
                invoke(caller,"--manifest-path",str(workspace/"cx.toml"),"lock",
                       "-p",member,"--dev","--offline")
            lock=workspace/"cx.lock"; original=lock.read_bytes()
            self.assertFalse((caller/"cx.lock").exists())
            invoke(caller,"--manifest-path",str(workspace/"cx.toml"),"check",
                   "-p","app","--offline","--locked","-j2")
            result=invoke(caller,"--manifest-path",str(workspace/"cx.toml"),"run",
                          "-p","app","--offline","--locked","--","--manifest-path","child")
            self.assertEqual(result.stdout.strip(),"caller")
            # Legacy no-prefix default remains workspace-relative even
            # when invoked from a member directory.
            legacy=invoke(workspace/"unit","--json","test","-p","unit",
                          "--offline","--locked","-j2")
            self.assertEqual(json.loads(legacy.stdout)["cases"]["unit/unit"]["observation"]["cwd"],"workspace")
            result=invoke(root,"--manifest-path=../workspace/cx.toml","-C","caller","--json",
                          "test","-p","unit","--offline","--locked","-j2")
            report=json.loads(result.stdout)
            self.assertEqual((report["passed"],report["failed"],report["skipped"]),(1,0,0))
            self.assertEqual(set(report["cases"]),{"unit/unit"})
            self.assertEqual(report["cases"]["unit/unit"]["observation"]["cwd"],"member")
            configured=invoke(caller,"--manifest-path",str(workspace/"cx.toml"),"--json",
                              "test","-p","custom","--offline","--locked","-j2")
            self.assertEqual(json.loads(configured.stdout)["cases"]["custom/unit"]["observation"]["cwd"],"configured")
            failure=invoke(caller,"--manifest-path",str(workspace/"cx.toml"),"--json",
                           "test","-p","bad","--offline","--locked","-j2",code=1)
            row=json.loads(failure.stdout)["cases"]["bad/unit"]
            self.assertEqual(row["status"],7)
            self.assertEqual(row["observation"]["cwd"],"failure-member")
            replay=row["replay"]
            self.assertEqual(replay["argv"][1:3],["--manifest-path",str(workspace/"cx.toml")])
            replayed=invoke(Path(replay["cwd"]),*replay["argv"][1:],code=1)
            row2=json.loads(replayed.stdout)["cases"]["bad/unit"]
            self.assertEqual((row2["status"],row2["observation"]["cwd"]),(7,"failure-member"))
            self.assertFalse((caller/".cx").exists())
            self.assertEqual(original,lock.read_bytes())
            denied=invoke(caller,"--manifest-path",str(workspace/"cx.toml"),"run",
                          "standalone.cpp","--json",code=1)
            self.assertEqual(json.loads(denied.stdout)["error"]["code"],"manifest-path")
            denied=invoke(caller,"--manifest-path",str(workspace/"cx.toml"),"check",
                          "standalone.cpp","--json",code=1)
            self.assertEqual(json.loads(denied.stdout)["error"]["code"],"manifest-path")

if __name__=="__main__":
    parser=argparse.ArgumentParser()
    parser.add_argument("--cx",required=True,type=Path)
    args,rest=parser.parse_known_args()
    CX=str(args.cx.resolve())
    unittest.main(argv=[__file__,*rest])
