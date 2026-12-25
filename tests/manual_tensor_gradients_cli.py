#!/usr/bin/env python3
"""Run each authored CPU tensor gradient tutorial with the actual CX."""
import argparse
import json
from pathlib import Path
import re
import shlex
import subprocess
import tempfile
import unittest

MANUAL = Path(__file__).resolve().parents[1] / "manual"

class Tutorial(unittest.TestCase):
    def test_both_language_examples(self):
        for locale in ("", "zh/"):
            with self.subTest(locale=locale or "en"), tempfile.TemporaryDirectory() as tmp:
                page = (MANUAL / (locale + "tensor-gradients.mdx")).read_text(encoding="utf-8")
                graph, = re.findall(r"^\x60{3}json graph\.json\n(.*?)^\x60{3}$", page, re.M | re.S)
                command, = re.findall(r"^\x60{3}sh\n(.*?)^\x60{3}$", page, re.M | re.S)
                argv = shlex.split(command)
                self.assertEqual(argv[0], "cx")
                self.assertEqual(argv[1:], ["tensor", "graph", "--from", "graph.json", "--backend", "cpu"])
                Path(tmp, "graph.json").write_text(graph, encoding="utf-8")
                proc = subprocess.run([CX, *argv[1:]], cwd=tmp, capture_output=True,
                                      text=True, timeout=30)
                self.assertEqual(proc.returncode, 0, proc.stderr)
                data = json.loads(proc.stdout)
                self.assertEqual(data["format"], "cx-tensor-result/1")
                self.assertEqual(data["backend"], "cpu")
                self.assertEqual([(r["id"], r["shape"], r["values"]) for r in data["outputs"]],
                                 [("square", [3], [1, 4, 9]), ("loss", [], [14])])
                gradient, = data["gradients"]["values"]
                self.assertEqual((gradient["shape"], gradient["values"]), ([3], [2, -4, 6]))

if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--cx", required=True, type=Path)
    args, rest = parser.parse_known_args()
    CX = str(args.cx.resolve())
    unittest.main(argv=[__file__, *rest])
