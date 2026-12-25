#!/usr/bin/env python3
"""Install and relocate a real CX built archive with its explicit public header."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile
import unittest


class ActualArchiveInstallation(unittest.TestCase):
    cx: Path

    def test_real_producer_install_and_offline_consumer(self):
        with tempfile.TemporaryDirectory(prefix="cx-cps-archive-") as temporary:
            root = Path(temporary)
            producer = root / "producer"
            consumer = root / "consumer"
            producer.mkdir()
            consumer.mkdir()
            prefix = root / "prefix"
            moved = root / "moved"
            (producer / "cx.toml").write_text("""
[package]
name="archive-demo"
version="1.0.0"
cpp=29
[toolchain]
compiler="cxc"
channel="preview"
[native]
kind="static"
modules=false
output="libarchive-demo.a"
sources=["answer.cpp"]
""", encoding="utf-8")
            (producer / "answer.cpp").write_text("int local_archive_answer(){return 42;}\n", encoding="utf-8")
            (producer / "answer.hpp").write_text("#pragma once\nint local_archive_answer();\n", encoding="utf-8")
            (producer / "private.hpp").write_text("#pragma once\n", encoding="utf-8")

            def invoke(cwd, *args, status=0):
                process = subprocess.run([str(self.cx), "--json", *args], cwd=cwd,
                    env={**os.environ, "NO_COLOR":"1"}, capture_output=True, text=True, timeout=150)
                self.assertEqual(process.returncode,status,process.stdout+process.stderr)
                return json.loads(process.stdout)

            produced = invoke(producer,"build","--offline","-j2")
            actual = produced["artifactReport"]
            self.assertEqual(actual["format"],"cx-build-artifacts/1")
            self.assertTrue(actual["ok"])
            self.assertEqual(len(actual["artifacts"]),1)
            artifact = actual["artifacts"][0]
            self.assertEqual(artifact["package"],"archive-demo")
            self.assertEqual(artifact["kind"],"static")
            self.assertEqual(artifact["role"],"target")
            self.assertTrue(Path(artifact["path"]).is_file())
            component = artifact["component"]
            report_path = root / "build-report.json"
            # Consume the real build report; do not fabricate an artifact record.
            report_path.write_text(json.dumps(produced), encoding="utf-8")
            layout_path = root / "layout.json"
            layout = {"format":"cx-cps-native-package-layout/1","packages":[{
                "package":artifact["package"],"version":artifact["version"],
                "descriptor":"lib/cps/archive-demo/archive-demo.cps",
                "sourceRoot":str(producer),
                "description":{"cps_version":"0.15","name":artifact["package"],"version":artifact["version"],
                               "default_components":[component],"components":{component:{"type":"interface"}}},
                "configurations":[{"sourceConfiguration":artifact["configuration"],"configuration":"Debug",
                                   "artifacts":[{"node":artifact["node"],"destination":"lib/libarchive-demo.a"}]}],
                "publicHeaders":[{"component":component,"sourceRoot":str(producer),
                                  "installInclude":"include/archive-demo","headers":["answer.hpp"]}],
            }]}
            layout_path.write_text(json.dumps(layout), encoding="utf-8")
            installation = invoke(root,"interop", "cps","install-package","--installation",str(layout_path),
                                  "--artifacts",str(report_path),"--destination",str(prefix))
            self.assertTrue(installation["ok"] and installation["materialized"], installation)
            self.assertTrue((prefix/"lib/libarchive-demo.a").is_file())
            self.assertTrue((prefix/"include/archive-demo/answer.hpp").is_file())
            self.assertFalse(any(prefix.rglob("private.hpp")))
            prefix.rename(moved)
            producer.rename(root/"retired-producer")
            self.assertFalse(Path(artifact["path"]).exists())
            descriptor = moved/"lib/cps/archive-demo/archive-demo.cps"
            usage = invoke(root,"interop", "cps","offline-usage","--from",str(descriptor),
                           "--name","archive-demo","--component",component,"--configuration","Debug")
            self.assertFalse(usage["fetched"])
            self.assertFalse(usage["dependencySearchPerformed"])
            self.assertIn(str(moved/"lib/libarchive-demo.a"),usage["usage"]["linkLibraries"])
            self.assertIn(str(moved/"include/archive-demo"),usage["usage"]["includes"])

            (consumer/"cx.toml").write_text(f"""
[package]
name="archive-consumer"
version="1.0.0"
cpp=29
[toolchain]
compiler="cxc"
channel="preview"
[dependencies]
archive={{cps="archive-demo",descriptor="../moved/lib/cps/archive-demo/archive-demo.cps",
         version="1.0.0",exact=true,components=["{component}"],configuration="Debug"}}
[native]
kind="app"
modules=false
sources=["main.cpp"]
""".replace(',\n         ', ', '), encoding="utf-8")
            (consumer/"main.cpp").write_text('#include <answer.hpp>\n#include <cstdio>\nint main(){std::printf("%d\\n",local_archive_answer());}\n',
                                             encoding="utf-8")
            invoke(consumer,"lock","--offline")
            locked = (consumer/"cx.lock").read_bytes()
            run = invoke(consumer,"run","--locked","--offline","-j2")
            self.assertTrue(run["ok"] and run["exitCode"]==0,run)
            self.assertEqual(run["stdout"].strip(),"42")
            self.assertEqual((consumer/"cx.lock").read_bytes(),locked)
            print("real producer result:",artifact["kind"],component,artifact["configuration"],flush=True)
            print("installed archive and public header, relocated producer/prefix; private header absent",flush=True)
            print("offline link usage resolved relocated archive; real locked consumer output 42",flush=True)


if __name__ == "__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cx",type=Path,required=True)
    args=parser.parse_args()
    ActualArchiveInstallation.cx=args.cx.resolve(strict=True)
    unittest.main(argv=[__file__])
