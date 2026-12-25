#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Fresh linked CX public GGUF shards acceptance; no external model or network."""
import argparse
import json
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import unittest


def image(name, value, metadata):
    def text(s):
        data = s.encode("utf-8")
        return struct.pack("<Q", len(data)) + data
    result = bytearray(b"GGUF" + struct.pack("<IQQ", 3, 1, len(metadata)))
    for key, number in metadata.items():
        # Upstream split fields carry integer metadata; CX also accepts uint32.
        result += text(key) + struct.pack("<II", 4, number)
    result += text(name) + struct.pack("<IQIQ", 1, 1, 0, 0)
    result += b"\x00" * ((-len(result)) % 32)
    result += struct.pack("<f", value)
    return bytes(result)


class GgufShards(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.root = Path(self.tmp.name)
        self.first = self.root / "alpha-file.gguf"
        self.second = self.root / "zeta-file.gguf"
        self.first.write_bytes(image("zeta", 13, {
            "split.no": 0, "split.count": 2, "split.tensors.count": 2}))
        self.second.write_bytes(image("alpha", 29, {
            "split.no": 1, "split.count": 2, "split.tensors.count": 2}))

    def invoke(self, *args, status=0):
        proc = subprocess.run(
            [CX, "tool", "tensor", "gguf-shards-info", *map(str, args), "--json"],
            cwd=self.root, capture_output=True, text=True, timeout=30)
        self.assertEqual(proc.returncode, status, proc.stdout + proc.stderr)
        return json.loads(proc.stdout)

    def check_error(self, code, message, *args):
        report = self.invoke(*args, status=1)
        self.assertEqual((report["error"]["code"], report["error"]["message"]), (code, message))

    def test_explicit_reversed_paths_and_sorted_directory(self):
        actual = self.invoke("--from", self.second, "--shard", self.first)
        expected = {"format": "cx-gguf-shards/1", "shardCount": 2, "tensors": [
            {"name": "alpha", "shard": 1, "tensor": 0},
            {"name": "zeta", "shard": 0, "tensor": 0}]}
        self.assertEqual(actual, expected)
        self.assertEqual(self.invoke("--shard", self.first, "--shard", self.second), expected)

    def test_missing_or_inconsistent_metadata(self):
        self.check_error("tensor-gguf-shards", "split.count differs from supplied shard count",
                         "--shard", self.first)
        self.second.write_bytes(image("alpha", 29, {"split.no": 1, "split.tensors.count": 2}))
        self.check_error("tensor-gguf-shards", "Missing split.count in a multi-shard collection",
                         "--shard", self.second, "--shard", self.first)
        self.first.write_bytes(image("zeta", 13, {"split.no": 0, "split.count": 2}))
        self.second.write_bytes(image("alpha", 29, {
            "split.no": 1, "split.count": 2, "split.tensors.count": 2}))
        self.check_error("tensor-gguf-shards", "Missing split.tensors.count in shard zero",
                         "--shard", self.second, "--shard", self.first)

    def test_merged_and_unsplit(self):
        single = self.root / "merged.gguf"
        expected = {"format": "cx-gguf-shards/1", "shardCount": 1, "tensors": [
            {"name": "merged", "shard": 0, "tensor": 0}]}
        single.write_bytes(image("merged", 9, {
            "split.no": 0, "split.count": 0, "split.tensors.count": 1}))
        self.assertEqual(self.invoke("--from", single), expected)
        single.write_bytes(image("merged", 9, {}))
        self.assertEqual(self.invoke("--from", single), expected)

    def test_invalid_paths_and_truncated_document(self):
        self.check_error("tensor-input", "provide one or more explicit GGUF paths with --from or --shard")
        self.check_error("tensor-gguf-shards", "Cannot open shard", "--shard", self.root / "absent.gguf")
        self.first.write_bytes(self.first.read_bytes()[:-1])
        self.check_error("tensor-gguf-shards", "Invalid GGUF document", "--shard", self.first)

    @unittest.skipUnless(sys.platform.startswith("linux"), "sparse length fixture is Linux-scoped")
    def test_document_byte_bound_before_read(self):
        # Sparse file: no large allocation or actual write when creating the
        # fixture. Loader checks logical length before reading/parsing.
        big = self.root / "oversized.gguf"
        with big.open("wb") as stream:
            stream.truncate((1 << 30) + 1)
        self.assertLess(big.stat().st_blocks * 512, 1 << 20)
        self.check_error("tensor-gguf-shards", "Shard exceeds byte budget", "--from", big)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--cx", required=True)
    CX = str(Path(parser.parse_args().cx).resolve())
    suite = unittest.defaultTestLoader.loadTestsFromTestCase(GgufShards)
    raise SystemExit(0 if unittest.TextTestRunner(verbosity=2).run(suite).wasSuccessful() else 1)
