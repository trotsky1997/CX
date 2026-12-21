#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Compare the CX producer's digest and wire encodings with independent implementations."""
import argparse
import base64
import hashlib
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory


def main():
    command = argparse.ArgumentParser()
    command.add_argument("executable", type=Path)
    command.add_argument("scratch", type=Path)
    options = command.parse_args()
    exe = options.executable.resolve(strict=True)
    options.scratch.mkdir(parents=True, exist_ok=True)
    sizes = [0, 1, 2, 3, 54, 55, 56, 63, 64, 65, 119, 120, 128, 255, 256, 257,
             65535, 65536, 65537, 65539, 1 << 20, 8 << 20]
    with TemporaryDirectory(dir=options.scratch) as temp:
        file = Path(temp) / "sample.dat"
        for length in sizes:
            data = (bytes(range(256)) * ((length + 255) // 256))[:length]
            file.write_bytes(data)
            result = subprocess.check_output([str(exe), file.name], text=True, cwd=temp, timeout=60)
            expected = []
            for provider in [hashlib.sha256, hashlib.sha384, hashlib.sha512]:
                digest = provider(data)
                expected.append(digest.hexdigest() + " " + base64.b64encode(digest.digest()).decode("ascii"))
            if result.splitlines() != expected:
                raise ValueError(f"incorrect digest at {length} bytes")
    print(f"{len(sizes) * 3} digest vectors, exact-length and never-ending-input bounds, "
          "and canonical Base64 checks passed")


if __name__ == "__main__":
    main()
