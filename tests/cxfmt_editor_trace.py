# SPDX-License-Identifier: Apache-2.0
"""Observe original-byte edits at the real standalone boundary, then apply and recheck."""
from pathlib import Path
import json
import subprocess


def invoke(exe, root, path, *args):
    p = subprocess.run([exe, str(path), *map(str, args), "--json"],
                       cwd=root, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    assert p.returncode == 0, (p.returncode, p.stdout, p.stderr)
    return json.loads(p.stdout)


def trace(exe, root, path, expected, *args, edits=None):
    original = path.read_bytes()
    row = invoke(exe, root, path, "--edits", *args)
    assert row["positionEncoding"] == "utf-8-bytes" and row["ok"] and not row["written"], row
    observed = [(e["range"]["startByte"], e["range"]["endByte"], e["newText"].encode())
                for e in row["edits"]]
    if edits is not None:
        assert observed == edits, (observed, edits)
    cursor, out = 0, bytearray()
    for begin, end, replacement in observed:
        assert cursor <= begin <= end <= len(original)
        out += original[cursor:begin] + replacement
        cursor = end
    assert bytes(out) + original[cursor:] == expected, (path, bytes(out) + original[cursor:], expected)
    assert path.read_bytes() == original
    assert invoke(exe, root, path, "--write", *args)["written"] == bool(observed)
    assert path.read_bytes() == expected
    assert not invoke(exe, root, path, "--check", *args)["edits"]
