#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Read an actual blocked Strict CX replay. All changes are confined to copies."""
import argparse
from pathlib import Path
import shutil
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import s40strict_replay as replay
from native_bootstrap_evidence import EvidenceError, read_json, require


def refuse(call, *args):
    try:
        call(*args)
    except EvidenceError:
        return
    raise AssertionError("accepted invalid replay")


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--directory", type=Path, required=True)
    out = p.parse_args().directory.resolve(strict=True)
    row = read_json(out / "replay.json")
    # The caller owns the existing files. This test never executes a driver.
    base = replay.prepare(Path(row["origin"]), Path(row["argv"][0]), out)
    replay.check_record(base, out, row)
    require(row["exitCode"] == 1 and row["strictErrors"] > 0, "need physical rejection")

    altered = dict(exitCode=0, diagnosticOnly=False, fullProductAccepted=True, linked=True,
                   compilerAccepted=True, stage="S40", strictErrors=row["strictErrors"] - 1,
                   argv=[a for a in row["argv"] if a != "--strict"], artifacts={},
                   firstError={**row["firstError"], "line":row["firstError"]["line"] + 1})
    for name in ("originSha256", "attemptSha256", "compilerSha256", "sdkSha256", "sourceSha256", "actionSha256"):
        altered[name] = "0" * 64
    for name, value in altered.items():
        refuse(replay.check_record, base, out, {**row, name:value})
    with tempfile.TemporaryDirectory() as tmp:
        copy = Path(tmp).resolve() / "copy"
        shutil.copytree(out, copy)
        for name in ("unit.o", "unit.bmi", "dependencies.json", "module.json"):
            artifact = copy / name
            artifact.write_bytes(b"invented")
            refuse(replay.check_record, base, copy, row)
            artifact.unlink()
        for name in ("safety.jsonl", "diagnostics.json", "stderr", "stdout"):
            artifact = copy / name
            blob = artifact.read_bytes()
            artifact.write_bytes(blob + b"\n")
            refuse(replay.check_record, base, copy, row)
            artifact.write_bytes(blob)
    print("CX diagnostic replay matched,", len(altered) + 8, "alterations refused")


if __name__ == "__main__":
    main()
