#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Public symbol projection contract tests; optional genuine cx doc producer."""
import argparse
import copy
import importlib.util
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location("docs_public_index", ROOT / "tools/docs_public_index.py")
index = importlib.util.module_from_spec(spec)
spec.loader.exec_module(index)
CX = None

# Schema-contract fixture grounded in src/doc.cpp. This is deliberately not
# labeled as authentic compiler output: the actual producer test below calls it.
FIXTURE = {
    "schema": 1, "analysis": "clang-ast", "private": False, "target": "linux-x64",
    "compiler": {"version": "fixture-tool"},
    "packages": [{"id": "widgets", "name": "widgets", "version": "0.1.0",
                  "modules": ["pkg_widgets", "empty"]}],
    "symbols": [
        {"package": "widgets", "module": "pkg_widgets", "qualified": "geometry::area",
         "kind": "Function", "usr": "fixture-int", "anchor": "s-int", "signature": "int area(int)",
         "type": "int (int)", "line": 4, "sourcePath": "src/widget.cppm", "exported": True},
        {"package": "widgets", "module": "pkg_widgets", "qualified": "geometry::area",
         "kind": "Function", "usr": "fixture-double", "anchor": "s-double",
         "signature": "double area(double,double)", "type": "double (double,double)",
         "line": 6, "sourcePath": "src/widget.cppm", "exported": True},
        {"package": "widgets", "module": "pkg_widgets", "qualified": "geometry::hidden",
         "exported": False, "comment": "must not enter public output"},
    ],
}


class PublicIndex(unittest.TestCase):
    def test_overloads_and_version(self):
        result = index.public_index(FIXTURE, source_base="https://example.invalid/owner/repo/blob/revision")
        package, = result["packages"]
        self.assertEqual(package["version"], "0.1.0")
        empty, module = package["modules"]
        self.assertEqual(empty["status"], "no-symbols-emitted")
        symbol, = module["symbols"]
        self.assertEqual(symbol["qualified"], "geometry::area")
        signatures = {x["signature"] for x in symbol["overloads"]}
        self.assertEqual(signatures, {"int area(int)", "double area(double,double)"})
        self.assertEqual({x["source"]["url"] for x in symbol["overloads"]},
                         {"https://example.invalid/owner/repo/blob/revision/src/widget.cppm#L4",
                          "https://example.invalid/owner/repo/blob/revision/src/widget.cppm#L6"})
        self.assertNotIn("hidden", json.dumps(result))

    def test_missing_or_private_evidence_rejected(self):
        for mutation in ("private", "analysis", "exported", "module", "usr"):
            data = copy.deepcopy(FIXTURE)
            if mutation in ("private", "analysis"):
                data.pop(mutation)
            else:
                data["symbols"][0].pop(mutation)
            with self.subTest(mutation=mutation), self.assertRaises(index.IndexError):
                index.public_index(data)
        data = copy.deepcopy(FIXTURE)
        data["private"] = True
        with self.assertRaises(index.IndexError):
            index.public_index(data)

    def test_unknown_signature_and_source_not_invented(self):
        data = copy.deepcopy(FIXTURE)
        row = data["symbols"][0]
        for field in ("sourcePath", "line", "signature"):
            row.pop(field)
        result = index.public_index(data)
        overloads = result["packages"][0]["modules"][1]["symbols"][0]["overloads"]
        item = next(x for x in overloads if x["usr"] == "fixture-int")
        self.assertIsNone(item["signature"])
        self.assertEqual(item["source"], {"path": None, "line": None, "url": None, "status": "unknown"})

    def test_duplicate_or_unscoped_declaration_rejected(self):
        data = copy.deepcopy(FIXTURE)
        data["symbols"].append(copy.deepcopy(data["symbols"][0]))
        with self.assertRaises(index.IndexError):
            index.public_index(data)
        data = copy.deepcopy(FIXTURE)
        data["symbols"][0]["module"] = "private_module"
        with self.assertRaises(index.IndexError):
            index.public_index(data)

    def test_unsafe_source_coordinate_rejected(self):
        for path in ("/tmp/private.cpp", "../private.cpp", "C:/private.cpp", "src/../private.cpp"):
            data = copy.deepcopy(FIXTURE)
            data["symbols"][0]["sourcePath"] = path
            with self.subTest(path=path), self.assertRaises(index.IndexError):
                index.public_index(data)

    def test_cli_artifact_and_invalid_input(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            source = root / "fixture.json"
            source.write_text(json.dumps(FIXTURE))
            out = root / "public.json"
            cmd = [sys.executable, str(ROOT / "tools/docs_public_index.py"), str(source), "--out", str(out)]
            subprocess.run(cmd, check=True)
            self.assertEqual(json.loads(out.read_text())["format"], "cx-public-symbol-index/1")
            original = out.read_text()
            self.assertNotEqual(subprocess.run(cmd, capture_output=True).returncode, 0)
            self.assertEqual(out.read_text(), original)
            source.write_text(json.dumps({"format": "cxc.editor-facts.v1"}))
            invalid = root / "not-created.json"
            bad = subprocess.run(cmd[:-1] + [str(invalid)], capture_output=True)
            self.assertNotEqual(bad.returncode, 0)
            self.assertFalse(invalid.exists())

    def test_actual_source_lookup_cannot_substitute_exported_ast(self):
        if CX is None:
            self.skipTest("explicit --cx required")
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            file = root / "shape.hpp"
            file.write_text("namespace geometry { int area(int); double area(double,double); }\n")
            raw = subprocess.check_output([str(CX), "doc", "reference", "geometry::area",
                                           "--file", str(file), "--json", "--offline"], cwd=root)
            report = json.loads(raw)
            self.assertEqual(report["format"], "cx-doc-reference/1")
            with self.assertRaises(index.IndexError):
                index.public_index(report)


class Producer(unittest.TestCase):
    def test_actual_cx_doc(self):
        if CX is None:
            self.skipTest("explicit --cx and Clang API worker required")
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (root / "src").mkdir()
            (root / "cx.toml").write_text('[package]\nname = "widgets"\nversion = "0.1.0"\ncpp = 29\nexports = ["pkg_widgets"]\n')
            (root / "src/widget.cppm").write_text(
                'export module pkg_widgets;\nexport namespace geometry {\n'
                'int area(int x) {return x*x;}\ndouble area(double x,double y){return x*y;}\n}\n'
                'namespace geometry {int hidden(){return 7;}}\n')
            out = root / "generated"
            completed = subprocess.run([str(CX), "doc", "--offline", "--json", "--out", str(out)],
                                       cwd=root, capture_output=True, text=True, timeout=120)
            self.assertEqual(completed.returncode, 0, completed.stdout + completed.stderr)
            api = json.loads((out / "api.json").read_text())
            result = index.public_index(api)
            module, = result["packages"][0]["modules"]
            symbol = next(s for s in module["symbols"] if s["qualified"] == "geometry::area")
            self.assertEqual(len(symbol["overloads"]), 2)
            self.assertNotIn("geometry::hidden", json.dumps(result))
            self.assertTrue(all(x["source"]["path"] == "src/widget.cppm" for x in symbol["overloads"]))


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--cx", type=Path)
    parser.add_argument("--producer", action="store_true", help="require a full Clang API environment")
    args, remaining = parser.parse_known_args()
    CX = args.cx.resolve() if args.cx else None
    if not args.producer:
        del Producer
    unittest.main(argv=[__file__, *remaining])
