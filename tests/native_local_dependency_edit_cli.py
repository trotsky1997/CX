#!/usr/bin/env python3
"""Actual offline local dependency edit, fragment ownership and rollback."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile
import tomllib
import unittest


class LocalDependencyEdit(unittest.TestCase):
    cx: Path

    def test_local_add_remove_and_cycle_rollback(self):
        with tempfile.TemporaryDirectory(prefix="cx-local-dependency-edit-") as temporary:
            root = Path(temporary)
            lock = root / "cx.lock"

            def write(name, text):
                path = root / name
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_text(text, encoding="utf-8")
                return path

            write("cx.toml", """
[workspace]
default="app"
[workspace.members]
app="app"
helper="helper"
cycle="cycle"
""")
            for name in ("app", "helper", "cycle"):
                manifest = f"""
[package]
name="{name}"
version="0.1.0"
cpp=29
[toolchain]
compiler="cxc"
channel="preview"
"""
                if name == "cycle":
                    manifest += '[dependencies]\napp="workspace"\n'
                write(f"{name}/cx.toml", manifest)
            primary = root / "app/cx.toml"
            fragment = write("app/cx.dependencies.toml", "# Retain the original author comment.\n[dependencies]\n")
            original_primary = primary.read_bytes()
            original_fragment = fragment.read_bytes()

            def call(*args, status=0, machine=False):
                command = [str(self.cx)] + (["--json"] if machine else []) + list(args) + ["--offline"]
                p = subprocess.run(command, cwd=root, env={**os.environ, "NO_COLOR":"1"},
                    capture_output=True, text=True, timeout=150)
                self.assertEqual(p.returncode, status, p.stdout + p.stderr)
                return json.loads(p.stdout) if machine else p.stdout

            call("lock", "-p", "app")
            initial_lock = lock.read_bytes()
            preview = call("add","helper","-p","app","--dry-run")
            self.assertEqual(tomllib.loads(preview)["dependencies"]["helper"], "workspace")
            self.assertEqual(primary.read_bytes(), original_primary)
            self.assertEqual(fragment.read_bytes(), original_fragment)
            self.assertEqual(lock.read_bytes(), initial_lock)

            call("add","helper","-p","app")
            self.assertEqual(primary.read_bytes(), original_primary)
            self.assertEqual(tomllib.loads(fragment.read_text())["dependencies"]["helper"], "workspace")
            self.assertIn("# Retain the original author comment.", fragment.read_text())
            added_lock = lock.read_bytes()
            added = call("tree","-p","app","--locked",machine=True)
            self.assertEqual(set(added["packages"]), {"app","helper"})
            self.assertEqual({(edge["to"],edge["role"]) for edge in added["edges"]}, {("helper","public")})
            added_fragment = fragment.read_bytes()
            duplicate = call("add","helper","-p","app",status=1,machine=True)
            self.assertEqual(duplicate["error"]["code"], "dependency", duplicate)
            self.assertEqual(fragment.read_bytes(), added_fragment)
            self.assertEqual(lock.read_bytes(), added_lock)

            removed_preview = call("remove","helper","-p","app","--dry-run")
            self.assertNotIn("helper", tomllib.loads(removed_preview).get("dependencies",{}))
            self.assertEqual(fragment.read_bytes(), added_fragment)
            self.assertEqual(lock.read_bytes(), added_lock)
            call("remove","helper","-p","app")
            self.assertEqual(primary.read_bytes(), original_primary)
            self.assertNotIn("helper", tomllib.loads(fragment.read_text()).get("dependencies",{}))
            self.assertIn("# Retain the original author comment.", fragment.read_text())
            removed = call("tree","-p","app","--locked",machine=True)
            self.assertEqual(set(removed["packages"]), {"app"})
            before_failed_edit = fragment.read_bytes()
            before_failed_lock = lock.read_bytes()

            # Both names are local workspace members. The reverse edge in cycle
            # makes the actual add fail after the manifest edit is staged.
            cycle = call("add","cycle","-p","app",status=1,machine=True)
            self.assertIn("cycle", cycle["error"]["message"].lower(), cycle)
            self.assertEqual(primary.read_bytes(), original_primary)
            self.assertEqual(fragment.read_bytes(), before_failed_edit)
            self.assertEqual(lock.read_bytes(), before_failed_lock)
            restored = call("tree","-p","app","--locked",machine=True)
            self.assertEqual(set(restored["packages"]), {"app"})

            print("dry-run left exact fragment and lock unchanged", flush=True)
            print("owned fragment public dependency added:", sorted(added["packages"]), flush=True)
            print("duplicate refused; removed graph:", sorted(removed["packages"]), flush=True)
            print("cycle rollback:", cycle["error"]["code"], "; fragment/lock preserved; locked graph usable", flush=True)


    def test_explicit_manifest_local_edit_owns_selected_workspace(self):
        with tempfile.TemporaryDirectory(prefix="cx-manifest-edit-") as tmp:
            root = Path(tmp); caller = root / "caller"; selected = root / "selected"
            caller.mkdir(); selected.mkdir()
            sentinel = caller / "cx.toml"; sentinel.write_text('[package]\nname="caller"\ncpp=29\n')
            untouched = sentinel.read_bytes()
            manifest = selected / "cx.toml"
            manifest.write_text('[workspace]\ndefault="app"\n[workspace.members]\napp="app"\nhelper="helper"\ncycle="cycle"\n')
            for name in ("app", "helper", "cycle"):
                member = selected / name; member.mkdir()
                member.joinpath("cx.toml").write_text(f'[package]\nname="{name}"\nversion="0.1.0"\ncpp=29\n[toolchain]\ncompiler="cxc"\nchannel="preview"\n'+ ('[dependencies]\napp="workspace"\n' if name == "cycle" else ''))
            primary = selected / "app/cx.toml"; fragment = selected / "app/cx.dependencies.toml"
            fragment.write_text('# preserve\n[dependencies]\n')
            before = fragment.read_bytes(); primary_bytes = primary.read_bytes()
            lock = selected / "cx.lock"
            def call(file, *args, status=0):
                p = subprocess.run([str(self.cx),"--manifest-path",str(file),"--json",*args,"--offline"], cwd=caller, capture_output=True,text=True, timeout=120)
                self.assertEqual(p.returncode,status,p.stdout+p.stderr)
                return json.loads(p.stdout)
            call(manifest,"lock","-p","app"); locked = lock.read_bytes()
            preview = call(primary,"add","helper","--dry-run")
            self.assertFalse(preview["applied"])
            self.assertEqual(fragment.read_bytes(),before); self.assertEqual(lock.read_bytes(),locked)
            call(primary,"add","helper")
            self.assertEqual(tomllib.loads(fragment.read_text())["dependencies"]["helper"],"workspace")
            added = lock.read_bytes()
            graph = call(primary,"pkg","tree","--locked")
            self.assertEqual(set(graph["packages"]), {"app","helper"})
            self.assertEqual({(edge["to"],edge["role"]) for edge in graph["edges"]}, {("helper","public")})
            self.assertEqual(call(primary,"add","helper",status=1)["error"]["code"],"dependency")
            self.assertEqual(lock.read_bytes(),added)
            call(manifest,"remove","helper","-p","app")
            self.assertNotIn("helper",tomllib.loads(fragment.read_text()).get("dependencies",{}))
            removed = fragment.read_bytes(); removed_lock = lock.read_bytes()
            restored = call(manifest,"pkg","tree","-p","app","--locked")
            self.assertEqual(set(restored["packages"]), {"app"})
            self.assertEqual(lock.read_bytes(), removed_lock)
            result = call(primary,"add","cycle",status=1)
            self.assertIn("cycle",result["error"]["message"].lower())
            self.assertEqual(fragment.read_bytes(),removed); self.assertEqual(lock.read_bytes(),removed_lock)
            self.assertEqual(primary.read_bytes(),primary_bytes); self.assertEqual(sentinel.read_bytes(),untouched)
            self.assertFalse((caller/"cx.lock").exists()); self.assertFalse((caller/".cx").exists())


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cx",type=Path,required=True)
    args=parser.parse_args()
    LocalDependencyEdit.cx=args.cx.resolve(strict=True)
    unittest.main(argv=[__file__])
