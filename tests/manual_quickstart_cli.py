#!/usr/bin/env python3
"""Execute the documented Quickstart and incremental-build examples verbatim."""
import argparse
import json
import os
from pathlib import Path
import re
import subprocess
import tempfile
import unittest

CX = None
MANUAL = Path(__file__).resolve().parents[1] / "manual"


def snippets(page):
    return re.findall(r"^\x60{3}(?:toml|cpp) ([-\w.]+)\n(.*?)^\x60{3}$",
                      page.read_text(encoding="utf-8"), re.M | re.S)


class ManualExamples(unittest.TestCase):
    def call(self, cwd, *args):
        return subprocess.run([str(CX), *args], cwd=cwd, capture_output=True,
                              text=True, timeout=120, check=True,
                              env={**os.environ, "NO_COLOR": "1"}).stdout

    def test_quickstart(self):
        for prefix in ("", "zh/"):
            with self.subTest(language=prefix or "en"), tempfile.TemporaryDirectory() as tmp:
                root = Path(tmp)
                for name, content in snippets(MANUAL / (prefix + "quickstart.mdx")):
                    (root / name).write_text(content, encoding="utf-8")
                self.call(root, "check", "--offline")
                self.assertEqual(self.call(root, "run", "--offline").strip(),
                                 "Hello, CX! The answer is 42")
                raw = json.loads(self.call(root, "build", "--offline", "--json"))
                data = raw.get("data", raw)
                self.assertEqual(data["compiled"] + data["cached"], 1)
                self.assertTrue(data["outputs"])

    def test_incremental(self):
        for prefix in ("", "zh/"):
            with self.subTest(language=prefix or "en"), tempfile.TemporaryDirectory() as tmp:
                root = Path(tmp)
                files = snippets(MANUAL / (prefix + "incremental-builds.mdx"))
                for name, content in files[:-1]:
                    (root / name).write_text(content, encoding="utf-8")

                def build(compiled, cached):
                    raw = json.loads(self.call(root, "build", "--offline", "--json"))
                    data = raw.get("data", raw)
                    self.assertEqual((data["compiled"], data["cached"]), (compiled, cached))

                build(2, 0)
                build(0, 2)
                name, content = files[-1]
                (root / name).write_text(content, encoding="utf-8")
                build(1, 1)
                self.assertEqual(self.call(root, "run", "--offline").strip(), "43")

    def test_cli_discovery(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            self.assertIn("0.1.0", self.call(root, "--version"))
            self.assertIn("build", self.call(root, "--help"))
            self.assertIn("build", self.call(root, "build", "--help"))
            schema = json.loads(self.call(root, "project", "schema"))
            self.assertIn("$defs", schema)
            self.assertIn("--private", self.call(root, "doc", "--help"))
            for prefix in ("", "zh/"):
                name, content = snippets(MANUAL / (prefix + "cli-reference.mdx"))[0]
                (root / name).write_text(content, encoding="utf-8")
                report = json.loads(self.call(root, "doc", "reference", "geometry::area",
                                              "--file", name, "--offline", "--json"))
                self.assertIn("geometry::area", json.dumps(report))
                self.assertIn("shape.hpp", json.dumps(report))


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--cx", required=True, type=Path)
    opts, args = parser.parse_known_args()
    CX = opts.cx.resolve()
    unittest.main(argv=[__file__, *args])
