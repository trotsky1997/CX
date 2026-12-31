#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Bind a real product's selected headers to an exported SDK, then mutate private copies."""
import argparse
from pathlib import Path, PurePosixPath
import shutil
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import s40blood_products as audit


def rejected(call, message):
    try:
        call()
    except ValueError as error:
        audit.require(message in str(error), str(error))
        return
    raise ValueError(f"invalid installation accepted: {message}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ("run", "source", "sdk"):
        parser.add_argument("--" + arg, type=Path, required=True)
    opts = parser.parse_args()
    meta = audit.parse(audit.read(opts.run / "settings.json"))
    selected, _, inputs = audit.settings(opts.run, opts.source, meta["cxSha256"], meta["cxcSha256"])
    folder, = opts.run.glob("lane*/cx-native-manifest-overlay-test")
    # Reconstruct external observations from the actual compiler reports.
    row = audit.product(folder, selected, inputs, {}, False, require_lowered=True)
    audit.require(row["passed"], "expected a passing product")
    info = inputs.sdk_evidence(opts.sdk, selected)
    audit.require(info["checked"] > 0, "no real SDK inputs")
    root = PurePosixPath(meta["cxc"]).parents[1]
    rel = next(PurePosixPath(k).relative_to(root) for k in inputs.external
               if PurePosixPath(k).is_relative_to(root / "sysroot"))
    with tempfile.TemporaryDirectory() as scratch:
        copy = Path(scratch) / "sdk"
        shutil.copytree(opts.sdk, copy)
        def inspect():
            return inputs.sdk_evidence(copy, selected)
        audit.require(inspect() == info, "relocating the SDK changed its identity")
        header = copy / rel
        data = header.read_bytes()
        header.write_bytes(bytes([data[0] ^ 1]) + data[1:])
        rejected(inspect, "different SDK file")
        # Same content and length under a different file is still an indirect input.
        header.unlink()
        header.symlink_to((opts.sdk / rel).resolve())
        rejected(inspect, "indirect SDK input")
        header.unlink()
        header.write_bytes(data)
        manifest = copy / "share/cxc/sdk.json"
        original = manifest.read_bytes()
        inventory = audit.parse(original)
        del inventory["files"][str(rel)]
        manifest.write_text(audit.encoded(inventory))
        rejected(inspect, "unlisted SDK file")
        manifest.write_bytes(original)
        (copy / "bin/cxc").write_bytes(b"wrong compiler")
        rejected(inspect, "different installed compiler")
    print("Selected SDK inputs verified:", info["checked"], "mutations refused: 4")


if __name__ == "__main__":
    main()
