#!/usr/bin/env python3
"""Actual user-project C++ named module interface/implementation invalidation."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile
import unittest

class NativeModuleIncremental(unittest.TestCase):
    def test_interface_and_implementation(self):
        with tempfile.TemporaryDirectory(prefix="cx-module-interface-incremental-") as tmp:
            root = Path(tmp)
            def write(name, contents):
                (root / name).write_text(contents, encoding="utf-8")
            write("cx.toml", """[package]
name = "module-interface-incremental"
version = "0.1.0"
cpp = 29
[toolchain]
compiler = "cxc"
channel = "preview"
[native]
kind = "app"
modules = true
output = "module-interface-incremental"
sources = ["main.cpp", "calc.cppm", "calc_impl.cpp", "independent.cpp"]
[native.module-interfaces]
"calc.cppm" = "PRIVATE"
""")
            interface = "export module sample.calc;\nexport int value();\nexport inline constexpr int offset=3;\n"
            implementation = "module sample.calc;\nint value(){return 17;}\n"
            write("calc.cppm", interface)
            write("calc_impl.cpp", implementation)
            write("independent.cpp", "int independent(){return 2;}\n")
            write("main.cpp", '#include <cstdio>\nimport sample.calc;\nint independent();\nint main(){std::printf("%d\\n",value()+offset+independent());}\n')
            env = {**os.environ, "NO_COLOR": "1"}
            def check(value,trigger=None):
                result = subprocess.run([CX, "build", "--json", "--offline", "-j2"], cwd=root,
                                        env=env, capture_output=True, text=True, timeout=120)
                self.assertEqual(result.returncode, 0, result.stdout+result.stderr)
                raw = json.loads(result.stdout)
                report = raw.get("data", raw)
                units = {Path(u["source"]).name: u for u in report["units"]
                         if Path(u["source"]).resolve().parent == root}
                self.assertEqual(set(units), {"main.cpp", "calc.cppm", "calc_impl.cpp", "independent.cpp"})
                self.assertIn("sample.calc", units["main.cpp"]["imports"])
                executable = Path(next(iter(report["outputs"].values())))
                run = subprocess.run([str(root/executable)], cwd=root, capture_output=True,
                                     text=True, timeout=20)
                self.assertEqual(run.returncode, 0, run.stderr)
                self.assertEqual(run.stdout.strip(), str(value))
                state = {name: u["cached"] for name, u in units.items()}
                self.assertTrue(all(u["dependencyReport"]=="p1689+depfile" for u in units.values()))
                actual={name:u["compilerActions"] for name,u in units.items()}
                self.assertEqual(actual,{name:int(not hit) for name,hit in state.items()})
                if trigger:
                    name,local,providers=trigger
                    change=units[name]["invalidation"]
                    self.assertTrue(change["known"]);self.assertEqual(change["localChanged"],local)
                    self.assertEqual(change["changedImports"],providers)
                print(json.dumps({"cache":state,"compilerActions":actual,"reasons":
                    {name:u["invalidation"] for name,u in units.items()}},sort_keys=True))
                return state
            cold = check(22)
            self.assertFalse(any(cold.values()))
            self.assertTrue(all(check(22).values()))
            write("calc_impl.cpp", implementation.replace("17", "23"))
            changed = check(28,("calc_impl.cpp",True,[]))
            self.assertEqual(changed, {"main.cpp": True, "calc.cppm": True,
                                       "calc_impl.cpp": False, "independent.cpp": True})
            write("calc.cppm", interface.replace("offset=3", "offset=5"))
            changed = check(30,("main.cpp",False,["sample.calc"]))
            self.assertFalse(changed["main.cpp"])
            self.assertFalse(changed["calc.cppm"])
            self.assertTrue(changed["independent.cpp"])

if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--cx", required=True, type=Path)
    opts, rest = parser.parse_known_args()
    CX = str(opts.cx.resolve())
    unittest.main(argv=[__file__, *rest])
