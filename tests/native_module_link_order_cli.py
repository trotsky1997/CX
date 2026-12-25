#!/usr/bin/env python3
"""Real new-CX CLI contract for a named native diamond.

Run with the newly built CX, not the milestone seed that predates these rules.
"""
import argparse
import json
import os
import subprocess
import tempfile
import unittest
from pathlib import Path


class NamedNativeGraph(unittest.TestCase):
    cx: str

    def invoke(self, cwd, *args, check=True):
        completed = subprocess.run([self.cx, *args], cwd=cwd, text=True, capture_output=True,
                                   timeout=120, env={**os.environ, "NO_COLOR":"1"})
        if check:
            self.assertEqual(completed.returncode, 0, completed.stderr + completed.stdout)
        return completed

    def test_diamond_and_explicit_feature_conflict(self):
        with tempfile.TemporaryDirectory(prefix="cx-native-module-graph-") as tmp:
            root = Path(tmp)
            (root/"cx.toml").write_text("""[workspace]
default = "app"
[workspace.members]
app = "app"
left = "left"
right = "right"
base = "base"
""")
            for name in ("app", "left", "right", "base"):
                d = root/name
                d.mkdir()
                app = name == "app"
                source = "main.cpp" if app else "module.cppm"
                deps = ["left", "right"] if app else ([] if name=="base" else ["base"])
                parts = [f'[package]\nname="{name}"\ncpp=29\n',
                         "" if app else f'exports=["graph.{name}"]\n',
                         '[toolchain]\ncompiler="cxc"\nchannel="preview"\n',
                         '[requires]\nreflection=true\n' if app else '',
                         "[dependencies]\n" + "".join(f'{dep}="workspace"\n' for dep in deps),
                         f'[native]\nkind="{"app" if app else "static"}"\nmodules=true\n'
                         f'output="{"app" if app else "lib"+name+".a"}"\nsources=["{name}/{source}"]\n',
                         'link-order=["right","left"]\n' if app else '',
                         "" if app else f'[native.module-interfaces]\n"{name}/{source}"="PUBLIC"\n',
                         '[native.target.linux-x64.common]\ndefines=["GRAPH_TARGET=1"]\n' if app else '',
                         '[native.target.linux-x64]\nlink=["-pthread"]\n' if app else '']
                (d/"cx.toml").write_text("".join(parts))
            (root/"base/module.cppm").write_text("export module graph.base;\nexport int base(){return 7;}\n")
            (root/"left/module.cppm").write_text("export module graph.left;\nimport graph.base;\nexport int left(){return base()+1;}\n")
            (root/"right/module.cppm").write_text("export module graph.right;\nimport graph.base;\nexport int right(){return base()+2;}\n")
            (root/"app/main.cpp").write_text("#ifndef GRAPH_TARGET\n#error target flag missing\n#endif\nimport graph.left;\nimport graph.right;\nint main(){return left()+right()==17?0:1;}\n")
            result = self.invoke(root, "build", "--json", "-j2", "-p", "app")
            summary = json.loads(result.stdout)
            self.assertEqual(summary["linkDetails"]["app"]["orderedLibraries"], ["right","left","base"])
            self.assertEqual(self.invoke(root,"run","-p","app").returncode,0)
            # A named member's explicit negative policy cannot be silently
            # overridden by the graph root's enabled semantic feature.
            manifest=root/"left/cx.toml"
            manifest.write_text(manifest.read_text()+"\n[requires]\nreflection=false\n")
            rejected=self.invoke(root,"build","--json","-p","app",check=False)
            self.assertNotEqual(rejected.returncode,0)
            self.assertIn("requirements conflict",rejected.stderr+rejected.stdout)


    def test_conditional_feature_overlay(self):
        """Reconstructed from the surviving historical conditional-test diff."""
        with tempfile.TemporaryDirectory(prefix="cx-native-conditional-feature-") as tmp:
            root = Path(tmp)
            manifest = root / "cx.toml"
            manifest.write_text("""conditional = [{when={all=[{field="features.extra",pattern="true"}]},set={native={common={defines=["CONDITIONAL_FEATURE=1"]}}}}]
[package]
name="conditional-feature"
cpp=29
[toolchain]
compiler="cxc"
channel="preview"
[features]
extra=false
[native]
kind="app"
modules=true
sources=["main.cpp"]
""")
            (root/"main.cpp").write_text("#ifndef CONDITIONAL_FEATURE\n#error conditional overlay did not apply\n#endif\nint main(){return CONDITIONAL_FEATURE==1?0:1;}\n")
            self.invoke(root,"build","--feature","extra")
            self.assertEqual(self.invoke(root,"run","--feature","extra").returncode,0)
            result = self.invoke(root,"build","--feature","extra=false",check=False)
            self.assertNotEqual(result.returncode,0)
            self.assertIn("conditional overlay did not apply", result.stderr + result.stdout)


    def test_named_module_native_test_root(self):
        with tempfile.TemporaryDirectory(prefix="cx-named-native-test-") as tmp:
            root = Path(tmp)
            (root/"cx.toml").write_text("""[workspace]
default="check"
[workspace.members]
check="check"
answer="answer"
""")
            for member in ("check","answer"):
                (root/member).mkdir()
            (root/"answer/cx.toml").write_text("""[package]
name="answer"
cpp=29
exports=["graph.answer"]
[toolchain]
compiler="cxc"
channel="preview"
[native]
kind="static"
modules=true
sources=["answer/answer.cppm"]
[native.module-interfaces]
"answer/answer.cppm"="PUBLIC"
""")
            (root/"answer/answer.cppm").write_text("export module graph.answer;\nexport int answer(){return 7;}\n")
            (root/"check/cx.toml").write_text("""[package]
name="check"
cpp=29
[toolchain]
compiler="cxc"
channel="preview"
[dependencies]
answer="workspace"
[native]
kind="test"
label="smoke"
modules=true
sources=["check/main.cpp"]
""")
            main = root/"check/main.cpp"
            main.write_text("import graph.answer;\nint main(){return answer()==7?0:1;}\n")
            listed = self.invoke(root,"test","--list","-p","check")
            self.assertIn("check/smoke", listed.stdout + listed.stderr)
            result = self.invoke(root,"test","-j2","-p","check")
            self.assertIn("PASS", result.stdout + result.stderr)
            main.write_text("import graph.answer;\nint main(){return answer()==8?0:1;}\n")
            failed = self.invoke(root,"test","-j2","-p","check",check=False)
            self.assertNotEqual(failed.returncode,0)
            self.assertIn("FAIL", failed.stdout + failed.stderr)



if __name__ == "__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cx", required=True)
    args=parser.parse_args()
    NamedNativeGraph.cx=str(Path(args.cx).resolve())
    unittest.main(argv=[__file__])
