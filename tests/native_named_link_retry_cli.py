#!/usr/bin/env python3
"""Actual named-module build: recovering a link-only error must retain compilation receipts."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
import uuid


class NamedLinkRetry(unittest.TestCase):
    cx: str

    def test_link_only_manifest_repair_retains_units(self):
        if not sys.platform.startswith("linux"):
            self.skipTest("Linux named native link retry; other platforms separate")
        with tempfile.TemporaryDirectory(prefix="cx-link-retry-") as temporary:
            root = Path(temporary)
            # An improbable local linker token ensures the first failure is
            # specifically missing library, not a compile or dependency error.
            missing = "cx_test_missing_" + uuid.uuid4().hex

            def manifest(link):
                (root / "cx.toml").write_text(f"""
[package]
name = "named-link-retry"
version = "0.1.0"
cpp = 29
[toolchain]
compiler = "cxc"
channel = "preview"
[native]
kind = "app"
modules = true
output = "named-link-retry"
sources = ["main.cpp", "anchor.cppm", "independent.cpp"]
link = {json.dumps(link)}
[native.module-interfaces]
"anchor.cppm" = "PRIVATE"
""", encoding="utf-8")

            (root / "anchor.cppm").write_text(
                "export module retry.anchor;\nexport int anchor(){return 21;}\n", encoding="utf-8")
            (root / "independent.cpp").write_text(
                "int independent(){return 21;}\n", encoding="utf-8")
            (root / "main.cpp").write_text(
                "import retry.anchor;\nint independent();\nint main(){return anchor()+independent()==42?0:1;}\n",
                encoding="utf-8")

            def build():
                return subprocess.run(
                    [self.cx, "build", "--json", "--offline", "-j2"], cwd=root,
                    env={**os.environ, "NO_COLOR": "1"}, capture_output=True,
                    text=True, timeout=180)

            manifest(["-l" + missing])
            failed = build()
            self.assertNotEqual(failed.returncode, 0, failed.stdout + failed.stderr)
            failure = json.loads(failed.stdout)
            error = failure.get("error", {})
            self.assertFalse(failure["ok"], failure)
            self.assertIn("linking", error.get("message", "").lower(), failure)
            self.assertIn(missing, error.get("message", ""), failure)

            # Correct only the link operand. No source/module/header changes,
            # build directory cleanup or compiler-option change.
            manifest([])
            repaired = build()
            self.assertEqual(repaired.returncode, 0, repaired.stdout + repaired.stderr)
            raw = json.loads(repaired.stdout)
            report = raw.get("data", raw)
            units = {Path(row["source"]).name: row for row in report["units"]
                     if Path(row["source"]).resolve().parent == root}
            self.assertEqual(set(units), {"main.cpp", "anchor.cppm", "independent.cpp"})
            self.assertEqual(units["anchor.cppm"]["module"], "retry.anchor")
            self.assertIn("retry.anchor", units["main.cpp"]["imports"])
            for name, unit in units.items():
                self.assertTrue(unit["scanCached"], (name, unit["reason"]))
                self.assertTrue(unit["cached"], (name, unit["reason"]))

            self.assertEqual(len(report["outputs"]), 1)
            executable = Path(next(iter(report["outputs"].values())))
            if not executable.is_absolute():
                executable = root / executable
            run = subprocess.run([str(executable)], cwd=root, capture_output=True,
                                 text=True, timeout=20)
            self.assertEqual(run.returncode, 0, run.stdout + run.stderr)

    def test_named_workspace_artifact_report_uses_real_products(self):
        if not sys.platform.startswith("linux"):
            self.skipTest("Linux named native CPS producer; other platforms separate")
        with tempfile.TemporaryDirectory(prefix="cx-named-artifacts-") as temporary:
            root=Path(temporary)
            (root/"cx.toml").write_text("""
[workspace]
default="app"
[workspace.members]
app="app"
lib="lib"
""")
            for directory in ("lib","app"):
                (root/directory).mkdir()
            (root/"lib"/"cx.toml").write_text("""
[package]
name="lib"
version="1.0.0"
cpp=29
exports=["artifact.lib"]
[toolchain]
compiler="cxc"
channel="preview"
[native]
kind="static"
modules=true
sources=["lib/value.cppm"]
output="libartifact.a"
[native.module-interfaces]
"lib/value.cppm"="PUBLIC"
""")
            (root/"lib"/"value.cppm").write_text(
                "export module artifact.lib;\nexport int value(){return 42;}\n")
            (root/"app"/"cx.toml").write_text("""
[package]
name="app"
version="1.0.0"
cpp=29
[toolchain]
compiler="cxc"
channel="preview"
[dependencies]
lib="workspace"
[native]
kind="app"
modules=true
sources=["app/main.cpp"]
output="artifact-app"
""")
            (root/"app"/"main.cpp").write_text(
                '#include <cstdio>\nimport artifact.lib;\nint main(){std::printf("%d\\n",value());return value()==42?0:1;}\n')
            def call(*args):
                actual=subprocess.run([self.cx,"--json",*args],cwd=root,
                    env={**os.environ,"NO_COLOR":"1"},capture_output=True,text=True,timeout=180)
                self.assertEqual(actual.returncode,0,actual.stdout+actual.stderr)
                return json.loads(actual.stdout)
            call("lock","--workspace","--offline")
            for selection in ("-p","--workspace"):
                args=["build",selection]
                if selection=="-p": args.append("app")
                report=call(*args,"--locked","--offline","-j2")
                artifacts=report["artifactReport"]
                self.assertEqual((artifacts["format"],artifacts["command"],artifacts["status"],
                                  artifacts["configuration"],artifacts["ok"]),
                                 ("cx-build-artifacts/1","build","produced","dev",True))
                products={item["node"]:item for item in artifacts["artifacts"]}
                self.assertEqual(set(products),{"app","lib"})
                self.assertEqual(len(artifacts["artifacts"]),2)
                self.assertEqual(products["app"]["kind"],"app")
                self.assertEqual(products["lib"]["kind"],"static")
                for id,item in products.items():
                    self.assertTrue(Path(item["path"]).is_file())
                    self.assertEqual(item["role"],"target")
                    self.assertIn(item["state"],("produced","reused"))
                    self.assertEqual(item["linkStatus"],"linked" if item["state"]=="produced" else "cached")
                    if id in report["outputs"]:
                        self.assertEqual(Path(item["path"]),Path(report["outputs"][id]).resolve())
                nodes={item["id"]:item for item in artifacts["graph"]["nodes"]}
                self.assertIn("lib",nodes["app"]["dependencies"])
                self.assertEqual(set(artifacts["graph"]["roots"]),{"app"} if selection=="-p" else {"app","lib"})
                executed=subprocess.run([products["app"]["path"]],cwd=root,capture_output=True,text=True,timeout=20)
                self.assertEqual((executed.returncode,executed.stdout.strip()),(0,"42"),executed.stderr)
                print("TRACE actual named artifacts",selection,[(id,item["state"]) for id,item in sorted(products.items())])
            # Reuse through normal invocation; all selected roots are still
            # exact real products, not stale or reconstructed report paths.
            report=call("build","--workspace","--locked","--offline","-j2")
            self.assertEqual(len(report["artifactReport"]["artifacts"]),2)
            self.assertEqual({a["state"] for a in report["artifactReport"]["artifacts"]},{"reused"})


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cx", required=True,
                        help="Path to the newly linked CX containing current fixes.")
    args = parser.parse_args()
    NamedLinkRetry.cx = str(Path(args.cx).resolve())
    unittest.main(argv=[__file__])
