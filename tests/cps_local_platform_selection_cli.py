#!/usr/bin/env python3
"""Actual local CPS platform selection: mismatch vs invalid descriptor."""
import argparse
import json
import os
import platform
from pathlib import Path
import subprocess
import tempfile
import unittest


class LocalPlatformSelection(unittest.TestCase):
    cx: Path

    def test_platform_mismatch_can_skip_but_malformed_candidate_cannot(self):
        if platform.system() != "Linux" or platform.machine().lower() not in ("x86_64","amd64"):
            self.skipTest("Linux x86-64 native platform fixture")
        with tempfile.TemporaryDirectory(prefix="cx-cps-platform-") as temporary:
            root=Path(temporary)
            project=root/"consumer"
            project.mkdir()

            def descriptor(prefix,provided,value):
                path=root/prefix/"lib/cps/Portable/Portable.cps"
                path.parent.mkdir(parents=True,exist_ok=True)
                includes=root/prefix/"include"
                includes.mkdir(exist_ok=True)
                (includes/"portable.hpp").write_text(
                    f"#pragma once\ninline int selected_value(){{return {value};}}\n",encoding="utf-8")
                path.write_text(json.dumps({
                    "cps_version":"0.15","name":"Portable","version":"1.0.0",
                    "cps_path":"@prefix@/lib/cps/Portable","platform":provided,
                    "default_components":["headers"],"components":{"headers":{
                        "type":"interface","includes":{"cpp":["@prefix@/include"]}}}
                }),encoding="utf-8")
                return path

            unsuitable=descriptor("unsuitable",{"isa":"arm64","kernel":"linux"},9)
            compatible=descriptor("compatible",{"isa":"amd64","kernel":"LINUX"},42)
            (project/"cx.toml").write_text("""
[package]
name="portable-consumer"
version="1.0.0"
cpp=29
[toolchain]
compiler="cxc"
channel="preview"
[dependencies]
portable={cps="Portable",version="1.0.0",exact=true,prefixes=["../unsuitable","../compatible"],components=["headers"]}
[native]
kind="app"
modules=false
sources=["main.cpp"]
""",encoding="utf-8")
            (project/"main.cpp").write_text(r"""
#include <portable.hpp>
#include <cstdio>
int main(){std::printf("%d\n",selected_value());}
""",encoding="utf-8")

            def call(*args,status=0):
                process=subprocess.run([str(self.cx),"--json",*args,"--offline"],cwd=project,
                    env={**os.environ,"NO_COLOR":"1"},capture_output=True,text=True,timeout=150)
                self.assertEqual(process.returncode,status,process.stdout+process.stderr)
                return json.loads(process.stdout)

            call("lock")
            lock=project/"cx.lock"
            saved=lock.read_bytes()
            graph=call("pkg", "tree","--locked")
            materials=[node["config"]["installedCps"] for node in graph["packages"].values()
                       if "installedCps" in node["config"]]
            self.assertEqual(len(materials),1,graph)
            self.assertEqual(Path(materials[0]["descriptor"]).resolve(),compatible.resolve())
            result=call("run","--locked","-j2")
            self.assertTrue(result["ok"] and result["exitCode"]==0)
            self.assertEqual(result["stdout"].strip(),"42")
            self.assertEqual(lock.read_bytes(),saved)
            print("incompatible ARM candidate skipped; AMD64/LINUX alias selected: actual output 42",flush=True)

            for provided,message in [({"isa":"arm64","kernel":7},"kernel"),
                                     ({"isa":"arm64","kernel":"linux","vendor":"unreported"},"vendor")]:
                descriptor("unsuitable",provided,9)
                self.assertTrue(unsuitable.is_file())
                invalid=call("pkg", "tree",status=1)
                self.assertEqual(invalid["error"]["code"],"cps",invalid)
                self.assertIn(message,invalid["error"]["message"])
                self.assertEqual(lock.read_bytes(),saved)
                print("invalid candidate rejected:",invalid["error"]["message"],flush=True)

            descriptor("unsuitable",{"isa":"arm64","kernel":"linux"},9)
            recovered=call("pkg", "tree","--locked")
            selected=[node["config"]["installedCps"] for node in recovered["packages"].values()
                      if "installedCps" in node["config"]]
            self.assertEqual(Path(selected[0]["descriptor"]).resolve(),compatible.resolve())
            self.assertEqual(lock.read_bytes(),saved)
            print("locked selection usable after restoring valid nonmatching declaration",flush=True)


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cx",type=Path,required=True)
    args=parser.parse_args()
    LocalPlatformSelection.cx=args.cx.resolve(strict=True)
    unittest.main(argv=[__file__])
