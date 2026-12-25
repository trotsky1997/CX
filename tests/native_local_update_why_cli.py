#!/usr/bin/env python3
"""Offline local dependency explanations and update preview/commit selection."""
import argparse
import json
from pathlib import Path
import subprocess
import tempfile
import unittest


class LocalUpdateWhy(unittest.TestCase):
    def test_local_selected_update_and_dependency_paths(self):
        self._exercise(False)

    def test_explicit_manifest_update_and_dependency_paths(self):
        self._exercise(True)

    def _exercise(self, explicit):
        with tempfile.TemporaryDirectory(prefix="cx-local-update-why-") as tmp:
            base_dir=Path(tmp)
            root=base_dir/"project"; root.mkdir()
            caller=base_dir/"caller"; caller.mkdir()
            (caller/"cx.toml").write_text('[package]\nname="caller"\ncpp=29\n')
            caller_manifest=(caller/"cx.toml").read_bytes()
            (root/"cx.toml").write_text("""[workspace]
default="app"
[workspace.members]
app="app"
left="left"
right="right"
base="base"
fixture="fixture"
""")
            roles={
                "app": '[dependencies]\nleft="workspace"\nright="workspace"\n[dev-dependencies]\nfixture="workspace"\n',
                "left": '[dependencies]\nbase="workspace"\n',
                "right": '[private-dependencies]\nbase="workspace"\n',
                "base": "",
                "fixture": '[dependencies]\nbase="workspace"\n',
            }
            for member, edges in roles.items():
                directory=root/member
                directory.mkdir()
                (directory/"cx.toml").write_text(f"""[package]
name="{member}"
version="0.1.0"
cpp=29
[toolchain]
compiler="cxc"
channel="preview"
{edges}
""")
            def call(*argv,status=0):
                selection=["--manifest-path","../project/cx.toml"] if explicit else []
                proc=subprocess.run([CX,*selection,"--json",*argv,"-p","app","--offline"],
                                    cwd=caller if explicit else root,capture_output=True,text=True,timeout=90)
                self.assertEqual(proc.returncode,status,proc.stdout+proc.stderr)
                return json.loads(proc.stdout)
            call("lock")
            call("lock","--dev")
            lock=root/"cx.lock"
            before=lock.read_bytes()
            production=call("pkg","why","base","--locked")
            development=call("pkg","why","base","--locked","--dev")
            expected={("app","left","base"),("app","right","base")}
            self.assertEqual({tuple(path) for path in production["paths"]},expected)
            self.assertFalse(production["truncated"])
            self.assertEqual({tuple(path) for path in development["paths"]},
                             expected|{("app","fixture","base")})
            self.assertEqual({(e["from"],e["to"],e["role"]) for e in production["edges"]},
                             {("app","left","public"),("app","right","public"),
                              ("left","base","public"),("right","base","private")})
            self.assertEqual(call("pkg","why","fixture","--locked",status=1)["error"]["code"],"why")
            self.assertEqual(lock.read_bytes(),before)
            base=root/"base/cx.toml"
            base.write_text(base.read_text().replace('version="0.1.0"','version="0.2.0"'))
            stale=call("pkg","why","base","--locked",status=1)
            self.assertEqual(stale["error"]["code"],"locked")
            preview=call("update","--dry-run")
            self.assertTrue(preview["dryRun"])
            self.assertEqual(preview["packages"]["base"]["version"],"0.2.0")
            self.assertEqual(lock.read_bytes(),before)
            applied=call("update")
            self.assertFalse(applied["dryRun"])
            self.assertEqual(applied["packages"]["base"]["version"],"0.2.0")
            updated=call("pkg","why","base","--locked")
            self.assertEqual({tuple(path) for path in updated["paths"]},expected)
            self.assertTrue(updated["packages"]["base"]["matchesLock"])
            self.assertTrue(all(e["selected"]=="0.2.0" for e in updated["edges"] if e["to"]=="base"))
            # Updating the production selection must not silently make an older
            # dev selection current; its independently declared lock is stale.
            self.assertEqual(call("pkg","why","base","--locked","--dev",status=1)["error"]["code"],"locked")
            self.assertEqual((caller/"cx.toml").read_bytes(), caller_manifest)
            self.assertFalse((caller/"cx.lock").exists()); self.assertFalse((caller/".cx").exists())
            print("production two paths (public/private), dev three paths; stale lock rejected; preview unchanged; update committed local 0.2.0; dev remains stale",flush=True)


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cx",type=Path,required=True)
    args=parser.parse_args()
    CX=str(args.cx.resolve(strict=True))
    unittest.main(argv=[__file__])
