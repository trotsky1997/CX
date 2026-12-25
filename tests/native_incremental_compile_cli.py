#!/usr/bin/env python3
"""Actual C++ user project incremental-compile acceptance, not a benchmark baseline."""
import argparse
import json
import os
import subprocess
import tempfile
import unittest
from pathlib import Path


class IncrementalCompile(unittest.TestCase):
    cx: str

    def invoke(self, project, *args):
        return subprocess.run([self.cx, *args], cwd=project, env={**os.environ, "NO_COLOR": "1"},
                              capture_output=True, text=True, timeout=120, check=True)

    def test_independent_and_shared_header_changes(self):
        with tempfile.TemporaryDirectory(prefix="cx-cpp-incremental-") as tmp:
            root = Path(tmp)
            def write(name, text):
                (root / name).write_text(text, encoding="utf-8")
            write("cx.toml", """[package]
name = "incremental-compile"
version = "0.1.0"
cpp = 29
[toolchain]
compiler = "cxc"
channel = "preview"
[native]
kind = "app"
modules = false
output = "incremental-compile"
sources = ["main.cpp", "a.cpp", "b.cpp"]
""")
            write("shared.hpp", "#pragma once\ninline constexpr int base = 10;\n")
            write("a.cpp", '#include "shared.hpp"\nint a() { return base + 1; }\n')
            write("b.cpp", '#include "shared.hpp"\nint b() { return base + 2; }\n')
            write("main.cpp", '#include <cstdio>\nint a(); int b();\nint main(){ std::printf("%d\\n", a()+b()); }\n')
            def build(expected_recompiled):
                report = json.loads(self.invoke(root, "build", "--json", "-j2").stdout)
                # Ordinary native build event owns these counts; retain timing
                # data for the user-project workload without arbitrary limits.
                summary = report.get("data", report)
                # Use actual emitted native unit receipts as instrumentation,
                # not an inferred count from file mtimes or wall-clock time.
                names = {"main.cpp", "a.cpp", "b.cpp"}
                units = {}
                for unit in summary["units"]:
                    path = Path(unit["source"]).resolve()
                    if path.parent == root:
                        self.assertNotIn(path.name, units, report)
                        units[path.name] = unit
                self.assertEqual(set(units), names, report)
                self.assertTrue(all(type(u["cached"]) is bool for u in units.values()))
                changed = {name for name, u in units.items() if not u["cached"]}
                self.assertEqual(changed, expected_recompiled, report)
                self.assertEqual(summary["compiled"], len(expected_recompiled), report)
                self.assertEqual(summary["cached"], len(names - expected_recompiled), report)
                self.assertEqual(len(summary["outputs"]), 1, report)
                print(json.dumps({"compiled": summary["compiled"], "cached": summary["cached"],
                                  "units": {name: {"cached": u["cached"],
                                                   "scanCached": u.get("scanCached"),
                                                   "reason": u.get("reason")}
                                            for name, u in units.items()},
                                  "timings": summary.get("timings", {})}, ensure_ascii=False))
            def run(expected):
                result = self.invoke(root, "run")
                self.assertEqual(result.stdout.strip(), str(expected), result.stderr)
            build({"main.cpp", "a.cpp", "b.cpp"})
            run(23)
            build(set())
            write("a.cpp", '#include "shared.hpp"\nint a() { return base + 3; }\n')
            build({"a.cpp"})
            run(25)
            write("shared.hpp", "#pragma once\ninline constexpr int base = 20;\n")
            build({"a.cpp", "b.cpp"})
            run(45)


    def test_conditional_header_and_source_reversion(self):
        with tempfile.TemporaryDirectory(prefix="cx-conditional-incremental-") as tmp:
            root = Path(tmp)
            def write(name, text):
                (root / name).write_text(text, encoding="utf-8")
            write("cx.toml", """[package]
name = "conditional-incremental"
version = "0.1.0"
cpp = 29
[toolchain]
compiler = "cxc"
channel = "preview"
[native]
kind = "app"
modules = false
output = "conditional-incremental"
sources = ["main.cpp", "select.cpp"]
""")
            write("main.cpp", 'int selected(); int main(){return selected() != 7;}\n')
            write("left.hpp", "#pragma once\ninline constexpr int value = 7;\n")
            write("right.hpp", "#pragma once\ninline constexpr int value = 9;\n")
            left = '#define LEFT 1\n#if LEFT\n#include "left.hpp"\n#else\n#include "right.hpp"\n#endif\nint selected(){return value;}\n'
            right = left.replace("LEFT 1", "LEFT 0")
            write("select.cpp", left)
            def build(compiled, cached):
                report = json.loads(self.invoke(root, "build", "--json", "-j2").stdout)
                summary = report.get("data", report)
                self.assertEqual((summary["compiled"], summary["cached"]), (compiled, cached), report)
            build(2, 0)
            self.invoke(root, "run")
            # An inactive header can change without causing a frontend invocation.
            write("right.hpp", "#pragma once\ninline constexpr int value = 7;\n")
            build(0, 2)
            write("select.cpp", right)
            build(1, 1)
            self.invoke(root, "run")
            write("left.hpp", "#pragma once\ninline constexpr int value = 8;\n")
            build(0, 2)
            # Restore the exact prior source AND its active dependency. Receipt
            # history can reuse the old action rather than rebuilding.
            write("left.hpp", "#pragma once\ninline constexpr int value = 7;\n")
            write("select.cpp", left)
            build(0, 2)
            self.invoke(root, "run")



    def test_optional_generated_header_appears_and_disappears(self):
        with tempfile.TemporaryDirectory(prefix="cx-generated-header-") as tmp:
            root = Path(tmp)
            (root / "cx.toml").write_text("""[package]
name = "generated-header"
version = "0.1.0"
cpp = 29
[toolchain]
compiler = "cxc"
channel = "preview"
[native]
kind = "app"
modules = false
output = "generated-header"
sources = ["main.cpp", "selected.cpp"]
""")
            (root / "main.cpp").write_text(
                '#include <cstdio>\nint selected(); int main(){std::printf("%d\\n",selected());}\n')
            (root / "selected.cpp").write_text(
                '#if __has_include("generated.hpp")\n#include "generated.hpp"\n'
                '#else\n#define VALUE 17\n#endif\nint selected(){return VALUE;}\n')

            def check(compiled, cached, value):
                report = json.loads(self.invoke(root, "build", "--json", "-j2").stdout)
                summary = report.get("data", report)
                self.assertEqual((summary["compiled"], summary["cached"]), (compiled, cached), report)
                self.assertEqual(self.invoke(root, "run").stdout.strip(), str(value))

            check(2, 0, 17)
            generated = root / "generated.hpp"
            generated.write_text("#define VALUE 31\n")
            check(1, 1, 31)
            generated.unlink()
            check(0, 2, 17)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cx", required=True)
    args, unittest_args = parser.parse_known_args()
    IncrementalCompile.cx = str(Path(args.cx).resolve())
    unittest.main(argv=[__file__, *unittest_args])
