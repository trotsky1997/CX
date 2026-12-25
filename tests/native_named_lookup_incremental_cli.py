#!/usr/bin/env python3
"""Real named-module incremental lookup acceptance; not a performance benchmark."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest


class NamedLookupIncremental(unittest.TestCase):
    cx: str

    def test_generated_shadow_header_lookup(self):
        if not sys.platform.startswith("linux"):
            self.skipTest("Linux named-module acceptance; other platforms separate")
        with tempfile.TemporaryDirectory(prefix="cx-named-lookup-") as tmp:
            root = Path(tmp)
            fallback = root / "fallback"
            generated = root / ".cx" / "lookup-generated"
            unrelated = root / ".cx" / "unrelated"
            for directory in (fallback, generated, unrelated):
                directory.mkdir(parents=True)

            def write(name, text):
                (root / name).write_text(text, encoding="utf-8")

            write("cx.toml", """
[package]
name = "named-lookup-incremental"
version = "0.1.0"
cpp = 29
[toolchain]
compiler = "cxc"
channel = "preview"
[native]
kind = "app"
modules = true
output = "named-lookup-incremental"
sources = ["main.cpp", "anchor.cppm", "selected.cpp", "independent.cpp"]
[native.module-interfaces]
"anchor.cppm" = "PRIVATE"
[native.per-file."selected.cpp"]
includes = [".cx/lookup-generated", "fallback"]
""")
            write("anchor.cppm", "export module lookup.anchor;\nexport int anchor(){return 100;}\n")
            write("main.cpp", """#include <cstdio>
import lookup.anchor;
int selected();
int independent();
int main(){std::printf("%d\\n", anchor()+selected()+independent());}
""")
            write("selected.cpp", "#include <config.hpp>\nint selected(){return value;}\n")
            write("independent.cpp", "int independent(){return 2;}\n")
            write("fallback/config.hpp", "#pragma once\ninline constexpr int value=17;\n")

            def build(expected_value):
                result = subprocess.run(
                    [self.cx, "build", "--json", "-j2"], cwd=root,
                    env={**os.environ, "NO_COLOR": "1"}, capture_output=True,
                    text=True, timeout=180)
                self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
                raw = json.loads(result.stdout)
                report = raw.get("data", raw)
                units = {}
                for item in report["units"]:
                    source = Path(item["source"]).resolve()
                    if source.parent == root:
                        self.assertNotIn(source.name, units, report)
                        units[source.name] = item
                self.assertEqual(set(units), {"main.cpp", "anchor.cppm", "selected.cpp", "independent.cpp"})
                self.assertEqual(units["anchor.cppm"]["module"], "lookup.anchor")
                self.assertIn("lookup.anchor", units["main.cpp"]["imports"])
                self.assertEqual(len(report["outputs"]), 1, report["outputs"])
                executable = Path(next(iter(report["outputs"].values())))
                if not executable.is_absolute():
                    executable = root / executable
                self.assertTrue(executable.is_file(), executable)
                run = subprocess.run([str(executable)], cwd=root, capture_output=True, text=True, timeout=20)
                self.assertEqual(run.returncode, 0, run.stderr)
                self.assertEqual(run.stdout.strip(), str(expected_value), run.stderr)
                return units

            def expect_warm(units, names=None):
                for name in names or units:
                    self.assertTrue(units[name]["scanCached"], (name, units[name]["reason"]))
                    self.assertTrue(units[name]["cached"], (name, units[name]["reason"]))

            # Initial real compilation followed by unchanged receipt reuse.
            build(119)
            expect_warm(build(119))

            # Neither the normal project name listing nor selected include
            # roots cover this unrelated .cx directory.
            write(".cx/unrelated/config.hpp", "inline constexpr int value=999;\n")
            expect_warm(build(119))

            # The earlier generated search root gains a header of the same
            # basename. Existing selected.cpp/fallback header bytes stay put.
            write(".cx/lookup-generated/config.hpp", "#pragma once\ninline constexpr int value=31;\n")
            shadow = build(133)
            self.assertFalse(shadow["selected.cpp"]["scanCached"])
            self.assertFalse(shadow["selected.cpp"]["cached"])
            expect_warm(shadow, ("main.cpp", "anchor.cppm", "independent.cpp"))
            expect_warm(build(133))

            # Removal must cause a fresh scan and fallback output again.
            # Exact previous codegen may be restored from an action receipt;
            # that is compatible with the contract and is not asserted false.
            (generated / "config.hpp").unlink()
            restored = build(119)
            self.assertFalse(restored["selected.cpp"]["scanCached"])
            expect_warm(restored, ("main.cpp", "anchor.cppm", "independent.cpp"))
            expect_warm(build(119))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cx", required=True,
                        help="Path to the newly built CX containing named lookup scope changes.")
    args = parser.parse_args()
    NamedLookupIncremental.cx = str(Path(args.cx).resolve())
    unittest.main(argv=[__file__])
