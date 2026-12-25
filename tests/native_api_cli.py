"""Normal native cx-api run command cases; source only.

Explicit future execution supplies local CX/CXC and the actual CX workspace.
The application emits OpenAPI through its real runner, so these cases do not
start a listener or contact a third-party service. No commands run on import.
"""
from __future__ import annotations

import argparse
import json
import os
import subprocess
import unittest
from pathlib import Path


class NativeApiRunCommands(unittest.TestCase):
    cx: str
    workspace: Path
    cxc: str | None = None

    def invoke(self, *tail: str) -> dict:
        return self.invoke_command("run", "-p", "cx-api-example", "--json", "--", *tail)

    def invoke_command(self, *arguments: str) -> dict:
        environment = {**os.environ, "NO_COLOR": "1"}
        if self.cxc:
            environment["CX_CXC"] = self.cxc
        execution = subprocess.run(
            [self.cx, *arguments],
            cwd=self.workspace, text=True, encoding="utf-8", capture_output=True,
            check=False, shell=False, timeout=180, env=environment,
        )
        self.assertEqual(execution.returncode, 0, execution.stderr or execution.stdout)
        report = json.loads(execution.stdout)
        self.assertEqual(report["format"], "cx-process/1")
        self.assertEqual(report["exitCode"], 0)
        self.assertEqual(report["stdoutEncoding"], "utf-8")
        document = json.loads(report["stdout"])
        self.assertIn("/echo", document["paths"])
        self.assertNotIn("service started", report["stderr"])
        return report

    def test_normal_project_configuration_reaches_the_real_runner(self) -> None:
        report = self.invoke("--openapi")
        startup = report["nativeApi"]
        self.assertEqual(startup["provider"], "cx-api")
        self.assertEqual(startup["configuration"], {
            "host": "127.0.0.1", "port": 8080, "workers": 4,
            "maxConnections": 1024, "ioTimeout": 5000, "keepAliveRequests": 8,
        })
        self.assertEqual(startup["arguments"], [
            "--host", "127.0.0.1", "--port", "8080", "--workers", "4",
            "--max-connections", "1024", "--io-timeout", "5000",
            "--keep-alive-requests", "8", "--openapi",
        ])

    def test_dev_once_uses_the_configured_app_runner(self) -> None:
        environment = {**os.environ, "NO_COLOR": "1"}
        if self.cxc:
            environment["CX_CXC"] = self.cxc
        execution = subprocess.run(
            [self.cx, "dev", "watch", "run", "-p", "cx-api-example", "--once", "--", "--openapi"],
            cwd=self.workspace, text=True, encoding="utf-8", capture_output=True,
            check=False, shell=False, timeout=180, env=environment,
        )
        self.assertEqual(execution.returncode, 0, execution.stderr or execution.stdout)
        self.assertIn('"openapi"', execution.stdout)
        self.assertIn("/echo", execution.stdout)

    def test_tail_overrides_are_appended_as_separate_argument_values(self) -> None:
        report = self.invoke("--host", "::1", "--port", "0", "--workers", "2", "--openapi")
        arguments = report["nativeApi"]["arguments"]
        self.assertEqual(arguments[-7:], ["--host", "::1", "--port", "0", "--workers", "2", "--openapi"])
        self.assertEqual(report["nativeApi"]["configuration"]["port"], 8080)

    def test_explicit_api_openapi_command(self) -> None:
        report = self.invoke_command(
            "interop", "api", "openapi", "-p", "cx-api-example", "--json",
            "--port", "0", "--workers", "2", "--", "--workers", "3",
        )
        self.assertEqual(report["nativeApi"]["arguments"][-7:],
                         ["--port", "0", "--workers", "2", "--workers", "3", "--openapi"])
        self.assertEqual(report["nativeApi"]["configuration"]["port"], 8080)


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--cx", required=True)
    parser.add_argument("--workspace", required=True, type=Path)
    parser.add_argument("--cxc")
    options, rest = parser.parse_known_args()
    NativeApiRunCommands.cx = str(Path(options.cx).resolve())
    NativeApiRunCommands.workspace = options.workspace.resolve()
    NativeApiRunCommands.cxc = str(Path(options.cxc).resolve()) if options.cxc else None
    unittest.main(argv=[__file__, *rest])


if __name__ == "__main__":
    main()
