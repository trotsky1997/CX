#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Ordinary TSP provider commands and stdio frames. Test source; no Python module execution."""
import argparse
import json
from pathlib import Path
import subprocess
import tempfile
import unittest

CX = None


def frame(message):
    body = json.dumps(message, ensure_ascii=False, separators=(",", ":")).encode("utf-8")
    return b"Content-Length: " + str(len(body)).encode("ascii") + b"\r\n\r\n" + body


def frames(data):
    result = []
    while data:
        head, data = data.split(b"\r\n\r\n", 1)
        headers = dict(line.split(b":", 1) for line in head.split(b"\r\n"))
        size = int(headers[b"Content-Length"].strip())
        result.append(json.loads(data[:size]))
        data = data[size:]
    return result


class PythonRecords(unittest.TestCase):
    def setUp(self):
        arena = tempfile.TemporaryDirectory(prefix="cx_tsp_python_")
        self.addCleanup(arena.cleanup)
        self.root = Path(arena.name)
        self.source = self.root / "example.py"
        self.text = "label = '😀'; value = None\n"
        self.source.write_text(self.text, encoding="utf-8")
        start = len(self.text[:self.text.index("value")].encode("utf-16-le")) // 2
        self.range = {"start": {"line": 0, "character": start}, "end": {"line": 0, "character": start + 5}}
        self.report = {"format": "cx-python-type-records/1", "provider": "local-cli-fixture", "snapshot": 17,
                       "documents": {self.source.as_uri(): {"version": 4, "sourceText": self.text,
                           "typeRecords": [{"id": 1, "kind": 4, "flags": 0, "subTypes": [
                               {"id": 2, "kind": 9, "flags": 0, "typeReferenceId": 3},
                               {"id": 4, "kind": 9, "flags": 0, "typeReferenceId": 3}]},
                               {"id": 3, "kind": 0, "flags": 0, "name": "unknown"}],
                           "observations": [{"range": self.range, "computed": 1, "expected": None}],
                           "searchPaths": [str(self.root)]}}}
        self.facts = self.write("facts.json", self.report)

    def write(self, name, value):
        file = self.root / name
        file.write_text(json.dumps(value, ensure_ascii=False), encoding="utf-8")
        return file

    def invoke(self, operation, *arguments):
        return subprocess.run([str(CX), "ide", "protocol", operation, "--kind", "tsp", "--root", str(self.root),
                               *map(str, arguments)], cwd=self.root, capture_output=True, text=True, encoding="utf-8", timeout=30)

    def query(self, method, params):
        request = self.write("request.json", params)
        return self.invoke("query", "--facts", self.facts, "--method", method, "--from", request)

    def test_explicit_report_is_consumed_by_normal_query(self):
        result = self.query("typeServer/getComputedType", {"snapshot": 17, "arg": {"uri": self.source.as_uri(), "range": self.range}})
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        output = json.loads(result.stdout)
        self.assertEqual(output["snapshot"], 17)
        graph = output["result"]
        self.assertEqual(graph["kind"], 4)
        self.assertEqual(graph["subTypes"][0]["name"], "unknown")
        self.assertEqual(graph["subTypes"][1]["kind"], 9)
        self.assertEqual(graph["subTypes"][1]["typeReferenceId"], graph["subTypes"][0]["id"])
        normalized = self.invoke("facts", "--from", self.facts)
        self.assertEqual(normalized.returncode, 0, normalized.stdout + normalized.stderr)
        facts = json.loads(normalized.stdout)
        self.assertEqual(facts["language"], "python")
        self.assertIn("pythonTypeRecords", facts["documents"][self.source.as_uri()])

    def test_local_stub_lookup_uses_the_explicit_provider_paths(self):
        (self.root / "pkg").mkdir()
        (self.root / "pkg" / "__init__.py").write_text("raise RuntimeError('never execute')\n", encoding="utf-8")
        (self.root / "pkg" / "mod.py").write_text("raise RuntimeError('never execute')\n", encoding="utf-8")
        stub = self.root / "pkg" / "mod.pyi"
        stub.write_text("def value() -> int: ...\n", encoding="utf-8")
        result = self.query("typeServer/resolveImport", {"snapshot": 17, "sourceUri": self.source.as_uri(),
                            "moduleDescriptor": {"leadingDots": 0, "nameParts": ["pkg", "mod"]}})
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertEqual(json.loads(result.stdout)["result"], stub.as_uri())

    def test_missing_reference_and_stale_snapshot_have_real_errors(self):
        query = {"snapshot": 16, "arg": {"uri": self.source.as_uri(), "range": self.range}}
        self.assertNotEqual(self.query("typeServer/getComputedType", query).returncode, 0)
        self.report["documents"][self.source.as_uri()]["observations"][0]["computed"] = 999
        self.write("facts.json", self.report)
        query["snapshot"] = 17
        result = self.query("typeServer/getComputedType", query)
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("referenced record is absent", result.stdout + result.stderr)

    def test_stdio_uses_the_same_response_graph(self):
        messages = [
            {"jsonrpc": "2.0", "id": 1, "method": "initialize", "params": {"rootUri": self.root.as_uri()}},
            {"jsonrpc": "2.0", "id": 2, "method": "typeServer/getComputedType", "params": {
                "snapshot": 17, "arg": {"uri": self.source.as_uri(), "range": self.range}}},
            {"jsonrpc": "2.0", "id": 3, "method": "shutdown", "params": None},
            {"jsonrpc": "2.0", "method": "exit"}]
        result = subprocess.run([str(CX), "ide", "protocol", "serve", "--kind", "tsp", "--root", str(self.root),
                                 "--facts", str(self.facts)], cwd=self.root, input=b"".join(map(frame, messages)), capture_output=True, timeout=30)
        self.assertEqual(result.returncode, 0, result.stderr.decode("utf-8", errors="replace"))
        replies = {row["id"]: row for row in frames(result.stdout) if "id" in row}
        self.assertIn("result", replies[2], replies[2])
        graph = replies[2]["result"]
        self.assertEqual(graph["subTypes"][1]["typeReferenceId"], graph["subTypes"][0]["id"])


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--cx", required=True, type=Path)
    options, remaining = parser.parse_known_args()
    CX = options.cx.resolve()
    unittest.main(argv=[__file__, *remaining])
