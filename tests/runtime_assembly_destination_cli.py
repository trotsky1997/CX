#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Execute the real runtime assembly script against owned local fixtures."""
import argparse
import json
from pathlib import Path
import subprocess
import sys
import tempfile

def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--assembler", type=Path, default=Path(__file__).resolve().parents[1] / "tools/assemble_runtime.py")
    assembler = p.parse_args().assembler.resolve()
    with tempfile.TemporaryDirectory(prefix="cx-runtime-assembly-plan-") as temp:
        root = Path(temp)
        report = root / "report.json"
        runtime = root / "runtime"
        (runtime / "include/cx").mkdir(parents=True)
        (runtime / "include/cx/api.hpp").write_text("// local header")
        for folder, name, content in (
            ("a", "libcxlibc.a", b"first artifact"),
            ("b", "libcxcabi.a", b"second artifact"),
            ("c", "libcxlibc.a", b"collision"),
            ("d", "LIBCXLIBC.A", b"case variant"),
        ):
            (root / folder).mkdir()
            (root / folder / name).write_bytes(content)

        def execute(triple, label, artifacts, expected, message=None):
            sdk = root / label
            lib = sdk / "lib/gcc" / triple / "17.0.0"
            lib.mkdir(parents=True)
            # An existing owned output must survive a conflicting plan.
            (lib / "libcxlibc.a").write_bytes(b"existing")
            report.write_text(json.dumps({"artifacts": [
                {"component": component, "path": path} for component, path in artifacts
            ]}))
            result = subprocess.run([sys.executable, str(assembler), "--build-report", str(report),
                                     "--sdk", str(sdk), "--runtime-source", str(runtime), "--triple", triple],
                                    capture_output=True, text=True, timeout=30)
            assert result.returncode == expected, (label, result.stdout, result.stderr)
            if message:
                assert message in result.stderr, result.stderr
                assert {file.name for file in lib.iterdir()} == {"libcxlibc.a"}
                assert (lib / "libcxlibc.a").read_bytes() == b"existing"
                assert not (sdk / "include").exists()
            else:
                assert (lib / "libcxlibc.a").read_bytes() == b"first artifact"
                assert (sdk / "include/c++/17.0.0/cx/api.hpp").read_text() == "// local header"
            return lib

        linux, windows = "x86_64-pc-linux-gnu", "x86_64-w64-mingw32"
        first = ("cxlibc", "a/libcxlibc.a")
        second = ("cxcabi", "b/libcxcabi.a")
        # The conflicting row arrives after two valid rows: neither may be copied.
        for target, label in ((linux, "linux-collision"), (windows, "windows-collision")):
            execute(target, label, [first, second, ("cxlibcpp", "c/libcxlibc.a")], 2,
                    "artifact destination collision: cxlibc and cxlibcpp use libcxlibc.a")
        execute(windows, "windows-case-collision", [first, ("cxlibcpp", "d/LIBCXLIBC.A")], 2,
                "artifact destination collision: cxlibc and cxlibcpp use LIBCXLIBC.A")
        lib = execute(linux, "linux-case-distinct", [first, ("cxlibcpp", "d/LIBCXLIBC.A")], 0)
        assert (lib / "LIBCXLIBC.A").read_bytes() == b"case variant"
        lib = execute(windows, "windows-distinct", [first, second], 0)
        assert (lib / "libcxcabi.a").read_bytes() == b"second artifact"
        print("runtime assembly destination plan: 2 positive, 3 negative local CLI cases pass")

if __name__ == "__main__":
    main()
