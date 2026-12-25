#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Exercise CX collection of a local WinGet YAML manifest directory.

Usage: python tests/catalog_winget_native_directory_cli.py <cx-executable>
"""
import json
from pathlib import Path
import subprocess
import tempfile


def test_winget_native_directory(cx):
    with tempfile.TemporaryDirectory(prefix="cx_winget_native_") as temporary:
        root = Path(temporary)
        source = root / "winget"
        version_dir = source / "manifests" / "a" / "Acme" / "Tools" / "1.2.0"
        version_dir.mkdir(parents=True)
        manifests = {
            "Acme.Tools.yaml": """PackageIdentifier: Acme.Tools
PackageVersion: 1.2.0
DefaultLocale: en-US
ManifestType: version
ManifestVersion: 1.6.0
""",
            "Acme.Tools.installer.yaml": """PackageIdentifier: Acme.Tools
PackageVersion: 1.2.0
InstallerType: exe
Dependencies:
  PackageDependencies:
    - PackageIdentifier: Acme.Runtime
      MinimumVersion: 2.0.0
Installers:
  - Architecture: x64
    InstallerUrl: https://example.invalid/Acme.Tools/x64.exe
  - Architecture: arm64
    InstallerUrl: https://example.invalid/Acme.Tools/arm64.exe
ManifestType: installer
ManifestVersion: 1.6.0
""",
            "Acme.Tools.locale.en-US.yaml": """PackageIdentifier: Acme.Tools
PackageVersion: 1.2.0
PackageLocale: en-US
PackageName: Acme Tools
Publisher: Acme
ShortDescription: Local tools fixture
ManifestType: defaultLocale
ManifestVersion: 1.6.0
""",
        }
        for name, contents in manifests.items():
            (version_dir / name).write_text(contents, encoding="utf-8")

        request = root / "request.json"
        request.write_text(json.dumps({
            "source": str(source),
            "provider": "winget",
            "registry": "explicit-local",
            "snapshot": "supplied",
        }), encoding="utf-8")
        view = root / "view.json"
        result = subprocess.run(
            [str(cx), "registry", "catalog", "collect", "--request", str(request),
             "--out", str(view), "--json"],
            cwd=root, capture_output=True, text=True, encoding="utf-8", timeout=30,
        )
        if result.returncode != 0:
            raise AssertionError(f"Collection failed ({result.returncode}):\n{result.stdout}\n{result.stderr}")
        report = json.loads(result.stdout)
        records = report["records"]
        assert len(records) == 2, records
        assert report["manifest"]["sources"][0]["provider"] == "winget"
        for record in records:
            identity = record["identity"]
            assert identity["provider"] == "winget", identity
            assert identity["registry"] == "explicit-local", identity
            assert identity["name"] == "Acme.Tools", identity
            assert identity["version"] == "1.2.0", identity
            assert record["capability"] == "metadata-only", record
            assert record["observed"]["resolverAuthorized"] is False, record

        selected_architectures = {
            record["identity"]["variant"]["installers"][0]["Architecture"]
            for record in records
        }
        assert selected_architectures == {"x64", "arm64"}, selected_architectures
        assert len({record["id"] for record in records}) == 2, records
        for record in records:
            dependencies = json.dumps(record["package"]["dependencies"]).lower()
            assert "acme.runtime" in dependencies, record
            assert "2.0.0" in dependencies, record


if __name__ == "__main__":
    if len(subprocess.sys.argv) != 2:
        raise SystemExit("Usage: python catalog_winget_native_directory_cli.py <cx-executable>")
    test_winget_native_directory(Path(subprocess.sys.argv[1]).resolve())
