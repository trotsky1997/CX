#!/usr/bin/env python3
"""Actual two-archive local CPS link-only dependency installation and consumption."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile
import unittest


class ActualLinkClosure(unittest.TestCase):
    cx: Path

    def test_two_observed_archives_and_link_only_usage(self):
        with tempfile.TemporaryDirectory(prefix="cx-cps-link-closure-") as temporary:
            root=Path(temporary)
            producer=root/"producer"
            consumer=root/"consumer"
            prefix=root/"prefix"
            producer.mkdir()
            consumer.mkdir()
            (producer/"cx.toml").write_text("""
[workspace]
default="front"
[workspace.members]
front="front"
back="back"
""",encoding="utf-8")
            for name in ("front","back"):
                package=producer/name
                package.mkdir()
                dependency='[dependencies]\nback="workspace"\n' if name=="front" else ""
                (package/"cx.toml").write_text(f"""
[package]
name="{name}"
version="1.0.0"
cpp=29
[toolchain]
compiler="cxc"
channel="preview"
{dependency}
[native]
kind="static"
modules=false
output="lib{name}.a"
sources=["{name}/{name}.cpp"]
""",encoding="utf-8")
                (package/f"{name}.hpp").write_text(f"#pragma once\nint {name}_value();\n",encoding="utf-8")
            (producer/"back/back.cpp").write_text("int back_value(){return 40;}\n",encoding="utf-8")
            (producer/"front/front.cpp").write_text(
                "int back_value();\nint front_value(){return back_value()+2;}\n",encoding="utf-8")

            def call(cwd,*args,status=0):
                process=subprocess.run([str(self.cx),"--json",*args],cwd=cwd,
                    env={**os.environ,"NO_COLOR":"1"},capture_output=True,text=True,timeout=150)
                self.assertEqual(process.returncode,status,process.stdout+process.stderr)
                return json.loads(process.stdout)

            report=call(producer,"build","-p","front","--offline","-j2")
            actual=report["artifactReport"]
            self.assertEqual(actual["format"],"cx-build-artifacts/1")
            self.assertTrue(actual["ok"])
            artifacts={item["package"]:item for item in actual["artifacts"]}
            self.assertEqual(set(artifacts),{"front","back"},actual)
            for artifact in artifacts.values():
                self.assertEqual(artifact["kind"],"static")
                self.assertEqual(artifact["role"],"target")
                self.assertTrue(Path(artifact["path"]).is_file())
            report_path=root/"build-report.json"
            report_path.write_text(json.dumps(report),encoding="utf-8")
            packages=[]
            for name in ("front","back"):
                artifact=artifacts[name]
                component=artifact["component"]
                attrs={"type":"interface"}
                desc={"cps_version":"0.15","name":name,"version":"1.0.0",
                      "default_components":[component],"components":{component:attrs}}
                if name=="front":
                    desc["requires"]={"back":{"version":"1.0.0"}}
                    attrs["link_requires"]=["back:"+artifacts["back"]["component"]]
                packages.append({"package":name,"version":"1.0.0","sourceRoot":str(producer/name),
                    "descriptor":f"lib/cps/{name}/{name}.cps","description":desc,
                    "configurations":[{"sourceConfiguration":artifact["configuration"],
                        "configuration":"Debug","artifacts":[{"node":artifact["node"],
                        "destination":f"lib/lib{name}.a"}]}],
                    "publicHeaders":[{"component":component,"sourceRoot":str(producer/name),
                        "installInclude":f"include/{name}","headers":[f"{name}.hpp"]}]})
            layout=root/"layout.json"
            layout.write_text(json.dumps({"format":"cx-cps-native-package-layout/1","packages":packages}),encoding="utf-8")
            result=call(root,"interop", "cps","install-package","--installation",str(layout),
                        "--artifacts",str(report_path),"--destination",str(prefix))
            self.assertTrue(result["ok"] and result["materialized"],result)
            for name in ("front","back"):
                self.assertTrue((prefix/f"lib/lib{name}.a").is_file())
                self.assertTrue((prefix/f"include/{name}/{name}.hpp").is_file())
            moved=root/"moved"
            prefix.rename(moved)
            producer.rename(root/"retired-producer")
            front=moved/"lib/cps/front/front.cps"
            back=moved/"lib/cps/back/back.cps"
            selected=artifacts["front"]["component"]
            usage=call(root,"interop", "cps","offline-usage","--from",str(front),"--name","front",
                       "--component",selected,"--configuration","Debug","--package-file",str(back))
            self.assertFalse(usage["fetched"])
            self.assertFalse(usage["dependencySearchPerformed"])
            self.assertEqual(usage["usage"]["linkLibraries"],[str(moved/"lib/libfront.a"),
                                                               str(moved/"lib/libback.a")],usage)
            self.assertIn(str(moved/"include/front"),usage["usage"]["includes"])
            self.assertNotIn(str(moved/"include/back"),usage["usage"]["includes"])

            (consumer/"cx.toml").write_text(f"""
[package]
name="consumer"
version="1.0.0"
cpp=29
[toolchain]
compiler="cxc"
channel="preview"
[dependencies]
front={{cps="front",descriptor="../moved/lib/cps/front/front.cps",version="1.0.0",exact=true,components=["{selected}"],configuration="Debug"}}
[native]
kind="app"
modules=false
sources=["main.cpp"]
""",encoding="utf-8")
            (consumer/"main.cpp").write_text(r"""
#include <front.hpp>
#include <cstdio>
#if __has_include(<back.hpp>)
#error Link-only dependency header must not be exposed to the consumer
#endif
int main(){std::printf("%d\n",front_value());}
""",encoding="utf-8")
            call(consumer,"lock","--offline")
            lock=(consumer/"cx.lock").read_bytes()
            run=call(consumer,"run","--locked","--offline","-j2")
            self.assertEqual(run["exitCode"],0)
            self.assertEqual(run["stdout"].strip(),"42")
            self.assertEqual((consumer/"cx.lock").read_bytes(),lock)
            print("actual producer archive closure:",sorted(artifacts),flush=True)
            print("relocated link order:",[Path(item).name for item in usage["usage"]["linkLibraries"]],flush=True)
            print("front header exposed, back link-only header withheld; actual locked consumer output 42",flush=True)


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cx",type=Path,required=True)
    args=parser.parse_args()
    ActualLinkClosure.cx=args.cx.resolve(strict=True)
    unittest.main(argv=[__file__])
