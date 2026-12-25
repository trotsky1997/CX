# SPDX-License-Identifier: Apache-2.0
"""Exercise CX's MSVC diagnostic parser with real clang-cl output."""

import argparse
import json
from pathlib import Path
import subprocess
import tempfile


IDENTIFIER = "missing_identifier"
SOURCE_LINE = f"    return {IDENTIFIER};"
FIXTURE = f"int main() {{\n{SOURCE_LINE}\n}}\n"
TIMEOUT_SECONDS = 30


def require(condition, message):
    if not condition:
        raise AssertionError(message)


def executable_argument(value):
    # Preserve PATH lookup for bare executable names.
    path = Path(value)
    if path.is_absolute() or '/' in value or '\\' in value:
        return str(path.resolve())
    return value


def run_test(cx, clang_cl, directory):
    directory.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="cx-clang-cl-diagnostics-", dir=directory) as temporary:
        root = Path(temporary).resolve()
        fixture = root / "diagnostic_fixture.cpp"
        diagnostic_file = root / "clang-diagnostics.txt"
        fixture.write_bytes(FIXTURE.encode("ascii"))

        # /Zs performs syntax checking only. Forward Clang's diagnostic
        # switches through the clang-cl driver.
        compiler = subprocess.run(
            [
                clang_cl,
                "/nologo",
                "/Zs",
                "/clang:-fdiagnostics-format=msvc",
                "/clang:-fdiagnostics-show-line-numbers",
                "/clang:-fno-color-diagnostics",
                str(fixture),
            ],
            cwd=root,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            timeout=TIMEOUT_SECONDS,
            check=False,
        )
        diagnostic_file.write_bytes(compiler.stdout)
        require(compiler.returncode != 0, "clang-cl unexpectedly accepted the fixture")
        require(IDENTIFIER.encode("ascii") in compiler.stdout,
                "clang-cl did not report the undeclared identifier")

        parsed = subprocess.run(
            [cx, "backend", "msvc", "diagnostics", "--root", str(root), "--from", str(diagnostic_file)],
            cwd=root,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            timeout=TIMEOUT_SECONDS,
            check=False,
        )
        require(parsed.returncode == 0,
                f"cx diagnostics failed: {parsed.stderr.decode('utf-8', errors='replace')}")
        report = json.loads(parsed.stdout.decode("utf-8-sig"))
        require(report["format"] == "cx-msvc-diagnostics/1", "unexpected diagnostic format")
        errors = [record for record in report["records"]
                  if record["severity"] in ("error", "fatal error")]
        require(len(errors) == 1, f"expected one compiler error, got {errors!r}")
        error = errors[0]
        require(IDENTIFIER in error["message"], "unexpected compiler error")
        require(Path(error["path"]).resolve() == fixture, "incorrect diagnostic path")
        require(error["line"] == "2", "incorrect diagnostic line")
        start = SOURCE_LINE.index(IDENTIFIER)
        require(error.get("column") == str(start + 1), "incorrect diagnostic column")
        require(error.get("sourceLine") == SOURCE_LINE, "source excerpt contains a gutter or is incorrect")
        require(error.get("caretStart") == start, "incorrect zero-based caret start")
        require(error.get("caretLength") == len(IDENTIFIER), "incorrect identifier underline length")
        marker = error.get("caretLine", "")
        require(marker.count("^") == 1 and "|" not in marker, "incorrect caret excerpt")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cx", required=True, help="CX executable path or command name")
    parser.add_argument("--clang-cl", required=True, help="clang-cl executable path or command name")
    parser.add_argument("--directory", required=True, type=Path, help="Parent directory for temporary fixture files")
    args = parser.parse_args()
    run_test(executable_argument(args.cx), executable_argument(args.clang_cl), args.directory.resolve())


if __name__ == "__main__":
    main()
