#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Offline controls for the real graphical product and its external dependencies."""
import argparse
from pathlib import Path, PurePosixPath
import shutil
import tempfile

from s40blood_sdk_inputs_test import audit, rejected


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("run", "source", "external-inputs"):
        parser.add_argument("--" + name, type=Path, required=True)
    args = parser.parse_args()
    meta = audit.parse(audit.read(args.run / "settings.json"))
    settings, _, inputs = audit.settings(args.run, args.source, meta["cxSha256"], meta["cxcSha256"])
    folder, = args.run.glob("lane*/cx-native-gpui-state-tests")
    providers = {}
    row = audit.product(folder, settings, inputs, providers, False, require_lowered=True)
    verified = inputs.external_evidence(args.external_inputs, settings, args.run, providers)
    audit.require(row["passed"] and verified["headers"] > 0 and verified["providers"] == ["X11", "c", "m"],
                  "missing graphical inputs")
    _, gui_root = audit.parse(audit.read(args.run / "gui.json"))["includeDirectories"]
    header = next(PurePosixPath(k).relative_to(gui_root) for k in inputs.external
                  if PurePosixPath(k).is_relative_to(gui_root))
    with tempfile.TemporaryDirectory() as scratch:
        copy = Path(scratch) / "inputs"
        shutil.copytree(args.external_inputs, copy)

        def inspect():
            return inputs.external_evidence(copy, settings, args.run, providers)

        audit.require(inspect() == verified, "external inputs changed after relocation")
        for rel in (Path("gui") / header, Path("abi/X11"), Path("abi/c"), Path("abi/m")):
            file = copy / rel
            original = file.read_bytes()
            file.write_bytes(bytes([original[0] ^ 1]) + original[1:])
            rejected(inspect, "different external file")
            file.unlink()
            file.symlink_to((args.external_inputs / rel).resolve())
            rejected(inspect, "indirect external input")
            file.unlink()
            file.write_bytes(original)
    print("Selected system headers verified:", verified["headers"], "three providers, mutations refused: 8")


if __name__ == "__main__":
    main()
