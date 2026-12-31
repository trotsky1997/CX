#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Replay the pinned TOML 1.0 data through the maintenance CXFMT CLI."""
import argparse
import json
from pathlib import Path
import subprocess
import tempfile
import tomllib

from s40_native_toml_official_corpus_cli import open_corpus


def replay(source, edits):
    output = bytearray()
    cursor = 0
    for edit in edits:
        start = edit["range"]["startByte"]
        end = edit["range"]["endByte"]
        if not cursor <= start <= end <= len(source):
            raise ValueError("unordered or invalid byte range")
        removed = source[start:end]
        inserted = edit["newText"].encode("utf-8")
        if removed.strip(b" \t\r\n") or inserted.strip(b" \t\r\n"):
            raise ValueError("TOML edit touched a non-whitespace byte")
        output.extend(source[cursor:start])
        output.extend(inserted)
        cursor = end
    output.extend(source[cursor:])
    return bytes(output)


def check_case(binary, directory, name, source, valid):
    def run(data):
        result = subprocess.run(
            [binary, "-", "--language", "toml", "--json"], cwd=directory,
            input=data, capture_output=True, timeout=15)
        report = json.loads(result.stdout)
        if result.returncode != (0 if valid else 2) or report["ok"] != valid:
            raise ValueError(f"{name}: unexpected status {result.returncode}")
        return report

    first = run(source)
    if not valid:
        if first["edits"] or first["written"] or not first["diagnostics"]:
            raise ValueError(f"{name}: refusal must diagnose without edits")
        return
    rendered = first["text"].encode("utf-8")
    if replay(source, first["edits"]) != rendered:
        raise ValueError(f"{name}: replay differs from the returned document")
    # Compare the complete ordered tree, including scalar types and NaN
    # spellings in Python's value representation. The typed Native decoder
    # separately covers precision beyond Python's datetime resolution.
    before = tomllib.loads(source.decode("utf-8-sig"))
    after = tomllib.loads(rendered.decode("utf-8-sig"))
    if repr(before) != repr(after):
        raise ValueError(f"{name}: formatting changed the document")
    second = run(rendered)
    if second["edits"] or second["text"] != first["text"]:
        raise ValueError(f"{name}: formatting did not stabilize")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cxfmt", required=True, type=Path)
    parser.add_argument("--archive", required=True, type=Path)
    args = parser.parse_args()
    binary = args.cxfmt.resolve(strict=True)
    _, _, cases = open_corpus(args.archive)
    valid_count = sum(valid for _, valid, *_ in cases)
    if (valid_count, len(cases) - valid_count) != (205, 474):
        raise ValueError("unexpected pinned corpus coverage")
    with tempfile.TemporaryDirectory(prefix="cxfmt-toml-") as directory:
        for name, valid, source, _, _ in cases:
            check_case(binary, directory, name, source, valid)
    print("CXFMT TOML 1.0 passed 205 valid and 474 invalid cases")


if __name__ == "__main__":
    main()
