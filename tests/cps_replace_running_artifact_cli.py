#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Linux integration test for replacing a running CPS executable.

Usage: python3 cps_replace_running_artifact_cli.py --cx /path/to/cx --cxx /path/to/c++ --directory /path/to/private/test-parent
"""

import argparse
import json
import os
from pathlib import Path
import select
import subprocess
import tempfile
import time


TIMEOUT = 30


def write_json(path, value):
    path.write_text(json.dumps(value, indent=2) + "\n", encoding="utf-8")


def run_command(args, directory):
    result = subprocess.run(
        [str(arg) for arg in args], cwd=directory, stdin=subprocess.DEVNULL,
        stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=TIMEOUT,
    )
    if result.returncode:
        raise AssertionError(
            f"Command failed ({result.returncode}): {args!r}\n"
            f"stdout: {result.stdout.decode(errors='replace')}\n"
            f"stderr: {result.stderr.decode(errors='replace')}"
        )
    return result


def build_fixture(cxx, directory, name, message):
    source = directory / f"{name}.cpp"
    executable = directory / name
    source.write_text(
        '#include <cstdio>\n'
        'int main() {\n'
        '    std::puts("ready");\n'
        '    std::fflush(stdout);\n'
        '    int ch;\n'
        '    do { ch = std::getchar(); } while (ch != \'\\n\' && ch != EOF);\n'
        '    if (ch == EOF) return 2;\n'
        f'    std::puts("{message}");\n'
        '    return std::fflush(stdout) == 0 ? 0 : 3;\n'
        '}\n', encoding="utf-8",
    )
    run_command([cxx, source, "-o", executable], directory)
    return executable


def write_install_inputs(directory, executable):
    layout = {
        "format": "cx-cps-native-package-layout/1",
        "packages": [{
            "package": "Demo", "version": "1.0",
            "descriptor": "lib/cps/Demo/Demo.cps",
            "description": {
                "cps_version": "0.15", "name": "Demo", "version": "1.0",
                "default_components": ["cli"],
                "components": {"cli": {"type": "interface"}},
            },
            "configurations": [{
                "sourceConfiguration": "dev", "configuration": "Debug",
                "artifacts": [{"node": "demo-cli", "destination": "bin/Debug/demo"}],
            }],
        }],
    }
    report = {
        "format": "cx-build-artifacts/1", "status": "produced", "ok": True,
        "artifacts": [{
            "node": "demo-cli", "component": "cli", "package": "Demo",
            "version": "1.0", "kind": "tool", "configuration": "dev",
            "path": str(executable), "role": "target", "target": "test-target",
            "targetTriple": "test-triple", "sourceKind": "workspace",
            "workspaceMember": "Demo",
        }],
    }
    layout_path = directory / "layout.json"
    report_path = directory / "build-report.json"
    write_json(layout_path, layout)
    write_json(report_path, report)
    return layout_path, report_path


def wait_ready(process):
    deadline = time.monotonic() + TIMEOUT
    output = bytearray()
    fd = process.stdout.fileno()
    while len(output) < len(b"ready\n"):
        remaining = deadline - time.monotonic()
        if remaining <= 0 or not select.select([fd], [], [], remaining)[0]:
            raise AssertionError("Timed out waiting for fixture readiness")
        chunk = os.read(fd, len(b"ready\n") - len(output))
        if not chunk:
            raise AssertionError(f"Fixture exited before readiness: {bytes(output)!r}")
        output.extend(chunk)
    if output != b"ready\n":
        raise AssertionError(f"Unexpected readiness output: {bytes(output)!r}")
    if process.poll() is not None:
        raise AssertionError("Fixture exited before replacement")


def stop_process(process):
    if process.poll() is None:
        process.kill()
    try:
        process.communicate(timeout=TIMEOUT)
    finally:
        for stream in (process.stdin, process.stdout, process.stderr):
            if stream is not None:
                stream.close()


def test_replace_running_artifact(cx, cxx, parent):
    with tempfile.TemporaryDirectory(prefix="cx-cps-replace-", dir=parent) as temporary:
        directory = Path(temporary).resolve()
        prefix = directory / "prefix"
        first = build_fixture(cxx, directory, "first", "original fixture")
        second = build_fixture(cxx, directory, "second", "replacement fixture")
        layout, report = write_install_inputs(directory, first)
        command = [cx, "interop", "cps", "install-package", "--installation", layout,
                   "--artifacts", report, "--destination", prefix]
        run_command(command, directory)
        installed = prefix / "bin" / "Debug" / "demo"
        process = subprocess.Popen(
            [str(installed)], cwd=directory, stdin=subprocess.PIPE,
            stdout=subprocess.PIPE, stderr=subprocess.PIPE, bufsize=0,
        )
        try:
            wait_ready(process)
            write_install_inputs(directory, second)
            run_command(command + ["--replace"], directory)
            if process.poll() is not None:
                raise AssertionError("Original fixture exited during replacement")
            stdout, stderr = process.communicate(input=b"continue\n", timeout=TIMEOUT)
            if process.returncode != 0 or stdout != b"original fixture\n" or stderr:
                raise AssertionError(
                    f"Original fixture: exit={process.returncode}, "
                    f"stdout={stdout!r}, stderr={stderr!r}"
                )
            fresh = subprocess.run(
                [str(installed)], cwd=directory, input=b"continue\n",
                stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=TIMEOUT,
            )
            if (fresh.returncode != 0 or fresh.stdout != b"ready\nreplacement fixture\n"
                    or fresh.stderr):
                raise AssertionError(
                    f"Replacement fixture: exit={fresh.returncode}, "
                    f"stdout={fresh.stdout!r}, stderr={fresh.stderr!r}"
                )
        finally:
            stop_process(process)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cx", required=True, type=Path)
    parser.add_argument("--cxx", required=True, type=Path)
    parser.add_argument("--directory", required=True, type=Path,
                        help="Existing private parent for temporary test files")
    args = parser.parse_args()
    test_replace_running_artifact(args.cx.resolve(), args.cxx.resolve(),
                                  args.directory.resolve())


if __name__ == "__main__":
    main()
