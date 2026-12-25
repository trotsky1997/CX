#!/usr/bin/env python3
"""Actual local application staging closure, refresh and failed-copy retention."""
import argparse
import json
from pathlib import Path
import subprocess
import tempfile
import unittest


class NativeResourceStage(unittest.TestCase):
    def test_real_linked_application_resource_lifecycle(self):
        with tempfile.TemporaryDirectory(prefix="cx-app-resource-stage-") as tmp:
            root=Path(tmp)
            def write(rel,text):
                path=root/rel
                path.parent.mkdir(parents=True,exist_ok=True)
                path.write_text(text)
                return path
            write("cx.toml","""[workspace]
default="app"
[workspace.members]
app="app"
library="library"
unrelated="unrelated"
""")
            for name,kind,resource in [("app","app","theme/default.txt"),
                                        ("library","static","data/value.txt"),
                                        ("unrelated","static","other/absent.txt")]:
                dependency='[dependencies]\nlibrary="workspace"\n' if name=="app" else ""
                opt='[native.resource-stage]\ndirectory="resources"\n' if name=="app" else ""
                write(f"{name}/cx.toml",f"""[package]
name="{name}"
cpp=29
[toolchain]
compiler="cxc"
channel="preview"
{dependency}
[native]
kind="{kind}"
modules=false
sources=["{name}/main.cpp"]
{opt}
[[native.resource-outputs]]
package="{name}"
resource="{resource}"
kind="data"
path="assets/input.txt"
""")
            write("app/main.cpp","""#include <fstream>
#include <filesystem>
#include <iostream>
#include <string>
int local_value();
int main(int argc,char** argv){
  if(argc<1 || local_value()!=42) return 1;
  auto root=std::filesystem::absolute(argv[0]).parent_path()/"resources";
  std::ifstream theme(root/"theme/default.txt"), value(root/"data/value.txt");
  std::string a,b; std::getline(theme,a); std::getline(value,b);
  if(a.empty()||b.empty()) return 2;
  std::cout<<a<<":"<<b<<"\\n";
}
""")
            write("library/main.cpp","int local_value(){return 42;}\n")
            write("unrelated/main.cpp","#error unrelated package must not compile\n")
            theme=write("app/assets/input.txt","light\n")
            value=write("library/assets/input.txt","42\n")
            def call(*args,status=0):
                process=subprocess.run([CX,"--json",*args,"-p","app","--offline"],cwd=root,
                                       capture_output=True,text=True,timeout=150)
                self.assertEqual(process.returncode,status,process.stdout+process.stderr)
                return json.loads(process.stdout)
            call("lock")
            saved=(root/"cx.lock").read_bytes()
            plan=call("project", "plan","--locked")
            pending,=plan["resourceStaging"]["applications"]
            self.assertEqual(pending["state"],"awaiting-linked-output")
            self.assertEqual({row["consumer"] for row in pending["outputs"]},{"app","library"})
            self.assertNotIn("directory",pending)
            report=call("build","--locked","-j2")
            stage,=report["resourceStaging"]["applications"]
            self.assertEqual(stage["state"],"committed")
            self.assertEqual({row["consumer"] for row in stage["stage"]["copies"]},{"app","library"})
            self.assertEqual(next(a for a in report["artifactReport"]["artifacts"] if a["node"]=="app")["resourceStaging"],stage)
            exe=Path(report["outputs"]["app"])
            if not exe.is_absolute():
                exe=root/exe
            staged=exe.parent/"resources"
            self.assertEqual((staged/"theme/default.txt").read_text(),"light\n")
            self.assertEqual((staged/"data/value.txt").read_text(),"42\n")
            def run(expected):
                proc=subprocess.run([str(exe)],cwd=root,text=True,capture_output=True,timeout=20,check=True)
                self.assertEqual(proc.stdout.strip(),expected)
            run("light:42")
            theme.write_text("dark\n")
            refreshed=call("build","--locked","-j2")
            self.assertEqual(refreshed["compiled"],0,refreshed)
            self.assertEqual(refreshed["resourceStaging"]["applications"][0]["state"],"committed")
            run("dark:42")
            value.unlink()
            denied=call("build","--locked","-j2",status=1)
            self.assertEqual(denied["error"]["code"],"native-resource-stage")
            self.assertEqual((staged/"theme/default.txt").read_text(),"dark\n")
            self.assertEqual((staged/"data/value.txt").read_text(),"42\n")
            run("dark:42")
            self.assertEqual((root/"cx.lock").read_bytes(),saved)
            print("app/library stage selected; real executable light:42 then dark:42 without compile; missing resource failed and prior committed stage remained",flush=True)


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cx",type=Path,required=True)
    args=parser.parse_args()
    CX=str(args.cx.resolve(strict=True))
    unittest.main(argv=[__file__])
