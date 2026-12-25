#!/usr/bin/env python3
"""Actual native local CPS component configuration consumption, no registry."""
import argparse
import json
from pathlib import Path
import subprocess
import tempfile
import unittest


class ConfigurationConsumer(unittest.TestCase):
    def test_configuration_selects_real_usage_and_refuses_unavailable(self):
        with tempfile.TemporaryDirectory(prefix="cx-cps-local-config-") as tmp:
            root=Path(tmp)
            prefix=root/"prefix"
            descriptor=prefix/"lib/cps/Configurable/Configurable.cps"
            descriptor.parent.mkdir(parents=True)
            configs={}
            for variant,number in [("Debug",13),("Release",29)]:
                directory=prefix/"include"/variant
                directory.mkdir(parents=True)
                (directory/"selected.hpp").write_text(
                    f"#pragma once\ninline int selected_value(){{return {number};}}\n")
                (directory/(variant+".hpp")).write_text("#pragma once\n")
                configs[variant]={"includes":{"cpp":[f"@prefix@/include/{variant}"]},
                                  "definitions":{"cpp":{"SELECTED":str(number)}}}
            declared={"cps_version":"0.15","name":"Configurable","version":"1.0.0",
                      "cps_path":"@prefix@/lib/cps/Configurable",
                      "configurations":["Debug","Release","Unused"],
                      "default_components":["core"],
                      "components":{"core":{"type":"interface","configurations":configs}}}
            descriptor.write_text(json.dumps(declared))
            project=root/"consumer"
            project.mkdir()
            manifest=project/"cx.toml"
            (project/"main.cpp").write_text(r"""
#include <selected.hpp>
#include <cstdio>
#if SELECTED == 13
#if !__has_include(<Debug.hpp>) || __has_include(<Release.hpp>)
#error Debug usage does not isolate includes
#endif
#elif SELECTED == 29
#if !__has_include(<Release.hpp>) || __has_include(<Debug.hpp>)
#error Release usage does not isolate includes
#endif
#else
#error Missing selected configuration definition
#endif
int main(){ if(selected_value()!=SELECTED) return 1; std::printf("%d\n",SELECTED); }
""")
            def select(variant):
                manifest.write_text(f"""[package]
name="consumer"
version="1.0.0"
cpp=29
[toolchain]
compiler="cxc"
channel="preview"
[dependencies]
material={{cps="Configurable", descriptor="../prefix/lib/cps/Configurable/Configurable.cps", version="1.0.0", exact=true, components=["core"], configuration="{variant}"}}
[native]
kind="app"
modules=false
sources=["main.cpp"]
""")
            def call(*args,status=0):
                proc=subprocess.run([CX,"--json",*args,"--offline"],cwd=project,
                                    capture_output=True,text=True,timeout=120)
                self.assertEqual(proc.returncode,status,proc.stdout+proc.stderr)
                return json.loads(proc.stdout)
            lock=project/"cx.lock"
            select("Debug")
            call("lock")
            def prove(variant,other,value):
                saved=lock.read_bytes()
                graph=call("pkg", "tree","--locked")
                material=next(row["config"]["installedCps"] for row in graph["packages"].values()
                              if "installedCps" in row["config"])
                self.assertIn(str(prefix/"include"/variant),material["usage"]["includes"])
                self.assertNotIn(str(prefix/"include"/other),material["usage"]["includes"])
                result=call("run","--locked","-j2")
                self.assertEqual(result["stdout"].strip(),str(value))
                self.assertEqual(lock.read_bytes(),saved)
                print(f"real {variant} component output {value}",flush=True)
                return saved
            debug=prove("Debug","Release",13)
            select("Release")
            stale=call("run","--locked",status=1)
            self.assertEqual(stale["error"]["code"],"cps")
            self.assertIn("retained",stale["error"]["message"].lower(),stale)
            self.assertEqual(lock.read_bytes(),debug)
            call("lock")
            release=prove("Release","Debug",29)
            select("Unused")
            rejected=call("pkg", "tree",status=1)
            self.assertIn("Unused",rejected["error"]["message"])
            self.assertEqual(lock.read_bytes(),release)
            select("Release")
            self.assertEqual(call("run","--locked","-j2")["stdout"].strip(),"29")
            self.assertEqual(lock.read_bytes(),release)
            print("locked switch refused; declared but unavailable component configuration rejected; retained Release usable",flush=True)


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cx",type=Path,required=True)
    args=parser.parse_args()
    CX=str(args.cx.resolve(strict=True))
    unittest.main(argv=[__file__])
