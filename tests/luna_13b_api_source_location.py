#!/usr/bin/env python3
"""Focused stdlib contract test for public API source provenance."""
import copy
import importlib.util
from pathlib import Path
import unittest


ROOT = Path(__file__).resolve().parents[1]
SPEC = importlib.util.spec_from_file_location(
    "docs_public_index", ROOT / "tools" / "docs_public_index.py"
)
INDEX = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(INDEX)


FIXTURE = {
    "schema": 1,
    "analysis": "clang-ast",
    "private": False,
    "target": "fixture-linux-x64",
    "compiler": {"version": "fixture-clang"},
    "packages": [{"id": "luna", "name": "luna", "version": "0.1.0",
                   "modules": ["luna.api"]}],
    "symbols": [{"package": "luna", "module": "luna.api",
                 "qualified": "luna::parse", "usr": "usr-parse",
                 "anchor": "parse", "kind": "Function",
                 "signature": "result parse(text)", "exported": True,
                 "sourcePath": "src/luna.cppm", "line": 17}],
}


class SourceLocationContract(unittest.TestCase):
    def test_reported_and_unknown_coordinates(self):
        reported = INDEX.public_index(
            FIXTURE, source_base="https://example.invalid/luna/blob/rev"
        )["packages"][0]["modules"][0]["symbols"][0]["overloads"][0]
        self.assertEqual(reported["source"], {
            "path": "src/luna.cppm", "line": 17,
            "url": "https://example.invalid/luna/blob/rev/src/luna.cppm#L17",
            "status": "reported",
        })

        missing = copy.deepcopy(FIXTURE)
        missing["symbols"][0].pop("sourcePath")
        missing["symbols"][0].pop("line")
        unknown = INDEX.public_index(missing)["packages"][0]["modules"][0]
        self.assertEqual(unknown["symbols"][0]["overloads"][0]["source"], {
            "path": None, "line": None, "url": None, "status": "unknown"
        })

    def test_negative_controls_do_not_become_public_provenance(self):
        for mutation in ("lexical", "private", "unsafe_path"):
            data = copy.deepcopy(FIXTURE)
            if mutation == "lexical":
                data["analysis"] = "editor-facts"
            elif mutation == "private":
                data["private"] = True
            else:
                data["symbols"][0]["sourcePath"] = "../outside.cppm"
            with self.subTest(mutation=mutation):
                with self.assertRaises(INDEX.IndexError):
                    INDEX.public_index(data)


if __name__ == "__main__":
    unittest.main()
