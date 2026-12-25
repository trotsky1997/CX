#!/usr/bin/env python3
"""Actual offline native consumption of explicitly ordered local CPS candidates."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile
import unittest


class LocalVersionPrecedence(unittest.TestCase):
    cx: Path

    def test_prefix_order_exact_selection_and_locked_refusal(self):
        with tempfile.TemporaryDirectory(prefix="cx-cps-version-order-") as temporary:
            root=Path(temporary)
            project=root/"consumer"
            project.mkdir()
            for folder,version,value in [("older","1.2.0",12),("newer","1.5.0",15)]:
                prefix=root/folder
                descriptor=prefix/"lib/cps/Versioned/Versioned.cps"
                descriptor.parent.mkdir(parents=True)
                (prefix/"include/core").mkdir(parents=True)
                (prefix/"include/extra").mkdir()
                (prefix/"include/core/versioned.hpp").write_text(
                    f"#pragma once\ninline int versioned_value(){{return {value};}}\n",encoding="utf-8")
                (prefix/"include/extra/extra.hpp").write_text("#pragma once\n",encoding="utf-8")
                descriptor.write_text(json.dumps({
                    "cps_version":"0.15","name":"Versioned","version":version,
                    "compat_version":"1.0.0","cps_path":"@prefix@/lib/cps/Versioned",
                    "default_components":["core"],"components":{
                        "core":{"type":"interface","includes":{"cpp":["@prefix@/include/core"]}},
                        "extra":{"type":"interface","includes":{"cpp":["@prefix@/include/extra"]}}
                    }}),encoding="utf-8")
            manifest=project/"cx.toml"
            (project/"main.cpp").write_text(r"""
#include <versioned.hpp>
#include <cstdio>
#if __has_include(<extra.hpp>)
#error Unselected component leaked into selected compile usage
#endif
int main(){std::printf("%d\n",versioned_value());}
""",encoding="utf-8")

            def select(prefixes,version="1.0.0",exact=False):
                manifest.write_text(f"""
[package]
name="consumer"
version="1.0.0"
cpp=29
[toolchain]
compiler="cxc"
channel="preview"
[dependencies]
material={{cps="Versioned",prefixes={json.dumps(["../"+p for p in prefixes])},
version="{version}",exact={str(exact).lower()},components=["core"]}}
[native]
kind="app"
modules=false
sources=["main.cpp"]
""".replace(',\nversion=', ', version='),encoding="utf-8")

            def call(*args,status=0):
                process=subprocess.run([str(self.cx),"--json",*args,"--offline"],cwd=project,
                    env={**os.environ,"NO_COLOR":"1"},capture_output=True,text=True,timeout=150)
                self.assertEqual(process.returncode,status,process.stdout+process.stderr)
                return json.loads(process.stdout)

            lock=project/"cx.lock"
            def resolve_and_run(expected_prefix,expected_version,expected_value):
                call("lock")
                saved=lock.read_bytes()
                report=call("pkg", "tree","--locked")
                installed=[row for row in report["packages"].values()
                           if row["config"].get("installedCps")]
                self.assertEqual(len(installed),1,report)
                material=installed[0]["config"]["installedCps"]
                self.assertEqual(installed[0]["selectedVersion"],expected_version)
                self.assertEqual(Path(material["prefix"]).resolve(),root/expected_prefix)
                self.assertIn(str(root/expected_prefix/"include/core"),material["usage"]["includes"])
                self.assertNotIn(str(root/expected_prefix/"include/extra"),material["usage"]["includes"])
                result=call("run","--locked","-j2")
                self.assertTrue(result["ok"] and result["exitCode"]==0,result)
                self.assertEqual(result["stdout"].strip(),str(expected_value))
                self.assertEqual(lock.read_bytes(),saved)
                print(f"selected {expected_prefix} {expected_version}: output {expected_value}",flush=True)
                return saved

            select(["older","newer"])
            first=resolve_and_run("older","1.2.0",12)
            select(["newer","older"])
            stale=call("run","--locked",status=1)
            self.assertIn("retained",stale["error"]["message"].lower(),stale)
            self.assertEqual(lock.read_bytes(),first)
            resolve_and_run("newer","1.5.0",15)

            # An exact request rejects an earlier compatible-but-different candidate.
            select(["older","newer"],"1.5.0",True)
            exact=resolve_and_run("newer","1.5.0",15)
            select(["older","newer"],"9.0.0",True)
            missing=call("pkg", "tree",status=1)
            self.assertIn("satisfies Versioned",missing["error"]["message"],missing)
            self.assertEqual(lock.read_bytes(),exact)
            print("prefix order preserved; exact version bypassed earlier candidate; stale lock and missing version refused",flush=True)


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cx",type=Path,required=True)
    args=parser.parse_args()
    LocalVersionPrecedence.cx=args.cx.resolve(strict=True)
    unittest.main(argv=[__file__])
