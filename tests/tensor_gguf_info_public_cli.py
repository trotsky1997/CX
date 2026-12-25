#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Public linked GGUF metadata/vocabulary acceptance, with no external model."""
import argparse
import json
from pathlib import Path
import struct
import subprocess
import tempfile
import unittest


def text(value):
    data = value if isinstance(value, bytes) else value.encode("utf-8")
    return struct.pack("<Q", len(data)) + data


def number(key, value, kind=4):
    return text(key) + struct.pack("<I", kind) + struct.pack("<i" if kind == 5 else "<I", value)


def strings(key, values):
    return text(key) + struct.pack("<IIQ", 9, 8, len(values)) + b"".join(map(text, values))


def int_array(key, values):
    return text(key) + struct.pack("<IIQ", 9, 5, len(values)) + b"".join(
        struct.pack("<i", value) for value in values)


def image(entries):
    # One real [2,1] F32 descriptor (GGML fastest-first order) and payload.
    data = bytearray(b"GGUF" + struct.pack("<IQQ", 3, 1, len(entries)))
    data += b"".join(entries)
    data += text("weight") + struct.pack("<IQQIQ", 2, 2, 1, 0, 0)
    data += b"\x00" * ((-len(data)) % 32)
    offset = len(data)
    data += struct.pack("<ff", 1.25, -3.5)
    return bytes(data), offset


class GgufInfo(unittest.TestCase):
    def invoke(self, entries, status=0, tail=None):
        raw, offset = image(entries)
        if tail is not None:
            raw = raw[:tail]
        with tempfile.TemporaryDirectory() as folder:
            source = Path(folder) / "local-model.gguf"
            source.write_bytes(raw)
            proc = subprocess.run([CX, "tool", "tensor", "gguf-info", "--from", str(source), "--json"],
                                  cwd=folder, capture_output=True, text=True, timeout=30)
            self.assertEqual(proc.returncode, status, proc.stdout + proc.stderr)
            return json.loads(proc.stdout), offset

    def test_actual_directory_and_token_ids(self):
        entries = [
            number("general.alignment", 32),
            strings("tokenizer.ggml.tokens", ["<unk>", "a", "b", "ab", "<s>", "</s>", "\U00010000"]),
            strings("tokenizer.ggml.merges", ["a b"]),
            int_array("tokenizer.ggml.token_type", [2, 1, 1, 1, 3, 3, 1]),
            number("tokenizer.ggml.unknown_token_id", 0),
            number("tokenizer.ggml.bos_token_id", 4),
            number("tokenizer.ggml.eos_token_id", 5),
        ]
        report, offset = self.invoke(entries)
        self.assertEqual((report["format"], report["version"], report["alignment"], report["dataOffset"]),
                         ("cx-gguf-info/1", 3, 32, offset))
        self.assertEqual(report["tensors"], [
            {"name": "weight", "ggmlType": 0, "dimensionsFastestFirst": [2, 1], "offset": 0}])
        self.assertEqual(report["vocabulary"], {
            "size": 7, "bosTokenId": 4, "eosTokenId": 5, "unknownTokenId": 0})
        meta = {item["key"]: item for item in report["metadata"]}
        self.assertEqual(meta["tokenizer.ggml.tokens"]["value"], {"elementType": 8, "count": 7})
        self.assertEqual(meta["tokenizer.ggml.merges"]["value"], {"elementType": 8, "count": 1})
        self.assertEqual(meta["tokenizer.ggml.token_type"]["value"], {"elementType": 5, "count": 7})

    def test_optional_ids_are_absent_not_invented(self):
        report, _ = self.invoke([strings("tokenizer.ggml.tokens", ["a", "b"])])
        self.assertEqual(report["vocabulary"], {"size": 2})
        report, _ = self.invoke([number("general.alignment", 32)])
        self.assertNotIn("vocabulary", report)

    def test_vocabulary_error_keeps_valid_directory(self):
        cases = [
            ([strings("tokenizer.ggml.tokens", ["a"]), number("tokenizer.ggml.bos_token_id", 1)],
             "GGUF special token id is outside the vocabulary"),
            ([strings("tokenizer.ggml.tokens", ["a"]), number("tokenizer.ggml.eos_token_id", -1, 5)],
             "GGUF special token id is negative"),
            ([strings("tokenizer.ggml.tokens", ["a"]), int_array("tokenizer.ggml.token_type", [1, 1])],
             "GGUF tokenizer token type array has an unsupported type or length"),
        ]
        for entries, error in cases:
            with self.subTest(error=error):
                report, _ = self.invoke(entries)
                self.assertEqual(report["vocabulary"], {"error": error})
                self.assertEqual(report["tensors"][0]["name"], "weight")

    def test_malformed_document_is_top_level_error(self):
        report, _ = self.invoke([strings("tokenizer.ggml.tokens", [b"\xf8\x90\x80\x80"])], status=1)
        self.assertEqual((report["error"]["code"], report["error"]["message"]),
                         ("tensor", "GGUF string is not UTF-8"))
        report, _ = self.invoke([], status=1, tail=3)
        self.assertEqual((report["error"]["code"], report["error"]["message"]),
                         ("tensor", "GGUF input is truncated"))


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--cx", required=True)
    CX = str(Path(parser.parse_args().cx).resolve())
    suite = unittest.defaultTestLoader.loadTestsFromTestCase(GgufInfo)
    raise SystemExit(0 if unittest.TextTestRunner(verbosity=2).run(suite).wasSuccessful() else 1)
