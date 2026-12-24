#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Collect current WinGet manifest metadata from a pinned local winget-pkgs Git commit; never run installers."""
from __future__ import annotations

import argparse
from copy import deepcopy
import hashlib
import json
import math
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
from urllib.parse import urlsplit

sys.path.insert(0, str(Path(__file__).resolve().parent))
import upstream_catalog as catalog

NAME = re.compile(r"[a-z0-9]+(?:-[a-z0-9]+)*\Z")
OID = re.compile(r"[0-9a-f]{40}\Z")
DEFAULTS = {
    "maxTreeBytes": 128 * 1024 * 1024,
    "maxBlobBytes": 4 * 1024 * 1024,
    "maxTotalBlobBytes": 512 * 1024 * 1024,
    "maxOutputBytes": 512 * 1024 * 1024,
    "maxRecordBytes": 1024 * 1024,
    "maxEntries": 1500000,
    "maxPackages": 100000,
    "maxVersions": 500000,
    "maxYamlFilesPerVersion": 64,
    "maxYamlNesting": 64,
    "maxYamlNodes": 100000,
}
INSTALLER_DEFAULT_KEYS = (
    "InstallerLocale",
    "Platform",
    "MinimumOSVersion",
    "InstallerType",
    "NestedInstallerType",
    "NestedInstallerFiles",
    "Scope",
    "InstallModes",
    "InstallerSwitches",
    "InstallerSuccessCodes",
    "ExpectedReturnCodes",
    "UpgradeBehavior",
    "Commands",
    "Protocols",
    "FileExtensions",
    "Dependencies",
    "PackageFamilyName",
    "ProductCode",
    "Capabilities",
    "RestrictedCapabilities",
    "InstallerAbortsTerminal",
    "ReleaseDate",
    "InstallLocationRequired",
    "RequireExplicitUpgrade",
    "DisplayInstallWarnings",
    "UnsupportedOSArchitectures",
    "UnsupportedArguments",
    "AppsAndFeaturesEntries",
    "ElevationRequirement",
    "InstallationMetadata",
    "ArchiveBinariesDependOnPath",
    "DownloadCommandProhibited",
    "RepairBehavior",
    "SignatureSha256",
    "Markets",
    "Architecture",
)
Error = catalog.CatalogError


def fail(code: str, message: str) -> None:
    raise Error(code, message)


def positive_int(value: object) -> bool:
    return isinstance(value, int) and not isinstance(value, bool) and value > 0


def text(value: object, label: str) -> str:
    if not isinstance(value, str) or not value or any(ord(c) < 32 or ord(c) == 127 for c in value):
        fail("metadata", f"{label}: expected nonempty text without control characters")
    return value


def optional_text(doc: dict, key: str, label: str) -> str | None:
    if key not in doc or doc[key] is None:
        return None
    val = doc[key]
    if not isinstance(val, str) or any(ord(c) < 32 or ord(c) == 127 for c in val):
        fail("metadata", f"{label}.{key}: expected text without control characters")
    return val if val else None


def sanitize_display_text(value: object, label: str) -> str:
    if not isinstance(value, str):
        fail("metadata", f"{label}: expected string")
    return " ".join(
        "".join(" " if ord(c) < 32 or ord(c) == 127 else c for c in line)
        for line in value.splitlines()
    ).strip()


def _require_yaml():
    try:
        import yaml
    except ImportError as exc:
        raise Error(
            "dependency",
            "PyYAML (yaml) is required for WinGet manifest parsing and cannot be skipped: " + str(exc),
        ) from exc
    return yaml


def _make_strict_yaml_loader(yaml_mod):
    class _StrictYamlLoader(yaml_mod.SafeLoader):
        pass

    # Preserve ISO dates (e.g. ReleaseDate: 2024-01-15) as strings rather than datetime.date objects.
    _StrictYamlLoader.yaml_implicit_resolvers = {
        key: [(tag, regexp) for tag, regexp in resolvers if tag != "tag:yaml.org,2002:timestamp"]
        for key, resolvers in yaml_mod.SafeLoader.yaml_implicit_resolvers.items()
    }

    def _construct_strict_mapping(loader, node, deep=False):
        if not isinstance(node, yaml_mod.MappingNode):
            raise yaml_mod.constructor.ConstructorError(
                "while constructing a mapping",
                node.start_mark,
                f"expected a mapping node, but found {node.id}",
                node.start_mark,
            )
        mapping = {}
        for key_node, value_node in node.value:
            key = loader.construct_object(key_node, deep=deep)
            if not isinstance(key, str):
                raise ValueError(f"YAML mapping key must be a string, got {type(key).__name__}")
            if key in mapping:
                raise ValueError(f"duplicate YAML mapping key: {key!r}")
            mapping[key] = loader.construct_object(value_node, deep=deep)
        return mapping

    _StrictYamlLoader.add_constructor(
        yaml_mod.resolver.BaseResolver.DEFAULT_MAPPING_TAG,
        _construct_strict_mapping,
    )
    return _StrictYamlLoader


def parse_yaml_bytes(raw: bytes, label: str, yaml_mod, loader_cls, bounds: dict[str, int]) -> tuple[str, dict]:
    if b"\x00" in raw:
        fail("metadata", f"{label}: unexpected NUL byte in YAML input")
    try:
        content = raw.decode("utf-8", errors="strict")
    except UnicodeDecodeError as exc:
        fail("metadata", f"{label}: invalid UTF-8 ({exc})")
    if not content.strip():
        fail("metadata", f"{label}: empty YAML document")
    try:
        doc = yaml_mod.load(content, Loader=loader_cls)
    except (yaml_mod.YAMLError, ValueError, RecursionError) as exc:
        fail("metadata", f"{label}: invalid YAML ({exc})")
    if not isinstance(doc, dict):
        fail("metadata", f"{label}: YAML manifest must be a mapping")

    pending: list[tuple[object, int]] = [(doc, 0)]
    node_count = 0
    while pending:
        node, depth = pending.pop()
        node_count += 1
        if node_count > bounds["maxYamlNodes"]:
            fail("bounds", f"{label}: YAML node count exceeds {bounds['maxYamlNodes']}")
        if depth > bounds["maxYamlNesting"]:
            fail("bounds", f"{label}: YAML nesting exceeds {bounds['maxYamlNesting']}")
        if isinstance(node, dict):
            for key, value in node.items():
                if not isinstance(key, str):
                    fail("metadata", f"{label}: non-string YAML key {type(key).__name__}")
                if "\x00" in key:
                    fail("metadata", f"{label}: NUL byte in YAML key")
                key.encode("utf-8", errors="strict")
                pending.append((value, depth + 1))
        elif isinstance(node, list):
            for item in node:
                pending.append((item, depth + 1))
        elif isinstance(node, str):
            if "\x00" in node:
                fail("metadata", f"{label}: NUL byte in YAML string")
            node.encode("utf-8", errors="strict")
        elif isinstance(node, float):
            if not math.isfinite(node):
                fail("metadata", f"{label}: non-finite float in YAML")
        elif node is None or isinstance(node, (bool, int)):
            continue
        else:
            fail("metadata", f"{label}: unsupported YAML value type {type(node).__name__}")
    return content, doc


def _increment_count(counts_map: dict[str, int], key: str | None, default_label: str = "<unspecified>") -> None:
    label = key if key else default_label
    counts_map[label] = counts_map.get(label, 0) + 1


def _str_or_none(val: object) -> str | None:
    return val if isinstance(val, str) and val else None


def _str_list(val: object) -> list[str]:
    if not isinstance(val, list):
        return []
    return [item for item in val if isinstance(item, str) and item]


def _scalar_text(val: object) -> str | None:
    if isinstance(val, str):
        return val if val else None
    if isinstance(val, (int, float)) and not isinstance(val, bool):
        return str(val)
    return None


def _read_git_blobs_bounded(reader, paths: list[str], bounds: dict[str, int]) -> list[tuple[str, str, bytes]]:
    """Read exact Git blob bytes for manifest paths under strict byte budgets without executing anything."""
    unique_paths = sorted(set(paths))
    if not unique_paths:
        return []
    entries = getattr(reader, "entries", None)
    command = getattr(reader, "command", None)
    env = getattr(reader, "env", None)
    if not isinstance(entries, dict) or not command or not isinstance(env, dict):
        fail("snapshot", "GitSnapshot reader missing required tree entries or command context")

    requested: list[tuple[str, str]] = []
    for path in unique_paths:
        entry = entries.get(path)
        if not entry or len(entry) != 3:
            fail("snapshot", f"{path}: missing from Git tree entries")
        _mode, kind, oid = entry
        if kind != "blob" or not OID.fullmatch(oid):
            fail("snapshot", f"{path}: expected Git blob entry")
        requested.append((path, oid))

    results: list[tuple[str, str, bytes]] = []
    total = 0
    with tempfile.TemporaryFile() as err:
        process = subprocess.Popen(
            list(command) + ["cat-file", "--batch"],
            env=env,
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            stderr=err,
        )
        try:
            assert process.stdin is not None and process.stdout is not None
            for path, oid in requested:
                process.stdin.write((oid + "\n").encode("ascii"))
                process.stdin.flush()
                header = process.stdout.readline()
                if not header:
                    fail("git", f"unexpected EOF reading Git blob header for {path}")
                parts = header.rstrip(b"\r\n").decode("ascii", errors="strict").split(" ")
                if len(parts) != 3 or parts[0] != oid or parts[1] != "blob":
                    fail("snapshot", f"{path}: unexpected Git cat-file header {header!r}")
                try:
                    size = int(parts[2])
                except ValueError as exc:
                    fail("snapshot", f"{path}: invalid Git blob size ({exc})")
                if size < 0:
                    fail("snapshot", f"{path}: negative Git blob size")
                if size > bounds["maxBlobBytes"]:
                    fail("bounds", f"{path}: raw YAML blob exceeds maxBlobBytes ({bounds['maxBlobBytes']})")
                if total + size > bounds["maxTotalBlobBytes"]:
                    fail(
                        "bounds",
                        f"raw YAML total blob bytes exceed maxTotalBlobBytes ({bounds['maxTotalBlobBytes']})",
                    )

                chunks: list[bytes] = []
                remaining = size
                while remaining > 0:
                    chunk = process.stdout.read(remaining)
                    if not chunk:
                        fail("git", f"truncated Git blob stream for {path}")
                    chunks.append(chunk)
                    remaining -= len(chunk)
                trailer = process.stdout.read(1)
                if trailer != b"\n":
                    fail("git", f"missing trailing newline after Git blob for {path}")

                total += size
                results.append((path, oid, b"".join(chunks)))

            process.stdin.close()
            code = process.wait()
            if code:
                err.seek(0)
                fail("git", err.read(2048).decode("utf-8", errors="replace").strip())
        finally:
            if process.stdin and not process.stdin.closed:
                process.stdin.close()
            if process.stdout and not process.stdout.closed:
                process.stdout.close()
            if process.poll() is None:
                process.kill()
                process.wait()
    return results


def _manifest_version_dir_entries(entries: dict[str, tuple[str, str, str]]) -> dict[str, dict[str, set[str]]]:
    """Enumerate all package/version directories under manifests/ from Git tree entries, never treating latest as complete."""
    by_pkg: dict[str, dict[str, set[str]]] = {}
    for path, (mode, kind, _oid) in entries.items():
        parts = path.split("/")
        if len(parts) < 5 or parts[0] != "manifests":
            continue
        pkg_dir = "/".join(parts[:4])
        ver_name = parts[4]
        ver_dir = "/".join(parts[:5])
        bucket = by_pkg.setdefault(
            pkg_dir,
            {
                "versionDirs": set(),
                "latestNamedDirs": set(),
                "symlinks": set(),
                "submodules": set(),
            },
        )
        if (kind == "tree" and len(parts) == 5) or (kind == "blob" and len(parts) >= 6):
            bucket["versionDirs"].add(ver_dir)
            if ver_name.lower() in ("latest", ".latest", "current"):
                bucket["latestNamedDirs"].add(ver_dir)
        if mode == "120000":
            bucket["symlinks"].add(path)
        elif mode == "160000":
            bucket["submodules"].add(path)
    return by_pkg


def _merge_installer_with_defaults(doc: dict, installer: dict) -> dict:
    """Resolve root-level WinGet installer defaults onto an individual installer entry."""
    merged: dict[str, object] = {}
    for key in INSTALLER_DEFAULT_KEYS:
        if key in doc and doc[key] is not None:
            merged[key] = deepcopy(doc[key])
    for key, val in installer.items():
        if val is not None:
            merged[key] = deepcopy(val)
    return merged


def _observe_url_metadata(url_value: object) -> dict[str, object]:
    """Inspect installer URL scheme/host/extension purely as metadata without network access."""
    if not isinstance(url_value, str) or not url_value:
        return {"present": False, "scheme": None, "host": None, "extension": None}
    parsed = urlsplit(url_value)
    leaf = parsed.path.rsplit("/", 1)[-1] if parsed.path else ""
    ext = ("." + leaf.rsplit(".", 1)[-1].lower()) if "." in leaf and not leaf.endswith(".") else None
    return {
        "present": True,
        "scheme": parsed.scheme.lower() or None,
        "host": (parsed.hostname or "").lower() or None,
        "extension": ext,
    }


def _extract_installer_conditions(merged: dict) -> dict[str, object]:
    """Observe installer type, architecture, locale, and condition fields without executing installers."""
    nested_files = merged.get("NestedInstallerFiles")
    markets = merged.get("Markets") if isinstance(merged.get("Markets"), dict) else None
    dependencies = merged.get("Dependencies") if isinstance(merged.get("Dependencies"), dict) else None
    expected_return_codes = (
        deepcopy(merged.get("ExpectedReturnCodes"))
        if isinstance(merged.get("ExpectedReturnCodes"), (list, dict))
        else None
    )
    success_codes = (
        [c for c in merged.get("InstallerSuccessCodes", []) if isinstance(c, int) and not isinstance(c, bool)]
        if isinstance(merged.get("InstallerSuccessCodes"), list)
        else []
    )
    flags = {
        key: merged[key]
        for key in (
            "InstallerAbortsTerminal",
            "InstallLocationRequired",
            "RequireExplicitUpgrade",
            "DisplayInstallWarnings",
            "ArchiveBinariesDependOnPath",
            "DownloadCommandProhibited",
        )
        if isinstance(merged.get(key), bool)
    }
    specified_keys = sorted(
        key
        for key in INSTALLER_DEFAULT_KEYS
        if key in merged and merged[key] is not None and merged[key] != [] and merged[key] != {}
    )
    return {
        "installerType": _str_or_none(merged.get("InstallerType")),
        "nestedInstallerType": _str_or_none(merged.get("NestedInstallerType")),
        "nestedInstallerFilesCount": len(nested_files) if isinstance(nested_files, list) else 0,
        "architecture": _str_or_none(merged.get("Architecture")),
        "unsupportedOSArchitectures": _str_list(merged.get("UnsupportedOSArchitectures")),
        "installerLocale": _str_or_none(merged.get("InstallerLocale")),
        "platform": _str_list(merged.get("Platform")),
        "minimumOSVersion": _str_or_none(merged.get("MinimumOSVersion")),
        "scope": _str_or_none(merged.get("Scope")),
        "installModes": _str_list(merged.get("InstallModes")),
        "upgradeBehavior": _str_or_none(merged.get("UpgradeBehavior")),
        "repairBehavior": _str_or_none(merged.get("RepairBehavior")),
        "elevationRequirement": _str_or_none(merged.get("ElevationRequirement")),
        "markets": deepcopy(markets),
        "dependencies": deepcopy(dependencies),
        "capabilities": _str_list(merged.get("Capabilities")),
        "restrictedCapabilities": _str_list(merged.get("RestrictedCapabilities")),
        "unsupportedArguments": _str_list(merged.get("UnsupportedArguments")),
        "installerSuccessCodes": success_codes,
        "expectedReturnCodes": expected_return_codes,
        "releaseDate": _str_or_none(merged.get("ReleaseDate")),
        "flags": flags,
        "hasInstallerSha256": bool(_str_or_none(merged.get("InstallerSha256"))),
        "hasSignatureSha256": bool(_str_or_none(merged.get("SignatureSha256"))),
        "urlObservation": _observe_url_metadata(merged.get("InstallerUrl")),
        "specifiedConditionKeys": specified_keys,
    }


def _normalize_version_dir(path: str) -> str:
    parts = path.split("/")
    if len(parts) >= 5 and parts[0] == "manifests":
        return "/".join(parts[:5])
    if len(parts) > 1:
        return "/".join(parts[:-1])
    return path


def _build_winget_observations(
    reader,
    records: list[dict],
    inputs: list[dict],
    url: str,
    registry: str,
    effective_bounds: dict[str, int],
) -> dict[str, object]:
    """Preserve raw YAML manifests and observe complete versions, installer types, architectures, locales, conditions, and platform gaps."""
    manifest_paths = [
        item["path"]
        for item in inputs
        if isinstance(item, dict) and isinstance(item.get("path"), str)
    ]
    blobs = _read_git_blobs_bounded(reader, manifest_paths, effective_bounds)
    yaml_mod = _require_yaml()
    loader_cls = _make_strict_yaml_loader(yaml_mod)

    raw_manifest_rows: list[dict[str, object]] = []
    docs_by_vdir: dict[str, list[tuple[str, dict]]] = {}
    for path, oid, raw_bytes in blobs:
        vdir = _normalize_version_dir(path)
        sha256_hex = hashlib.sha256(raw_bytes).hexdigest()
        try:
            raw_text, doc = parse_yaml_bytes(raw_bytes, path, yaml_mod, loader_cls, effective_bounds)
            raw_manifest_rows.append(
                {
                    "format": "cx-winget-raw-manifest/1",
                    "path": path,
                    "versionDirectory": vdir,
                    "blobOid": oid,
                    "sha256": sha256_hex,
                    "bytes": len(raw_bytes),
                    "parseOk": True,
                    "manifestType": _str_or_none(doc.get("ManifestType")),
                    "packageIdentifier": _str_or_none(doc.get("PackageIdentifier")),
                    "packageVersion": _scalar_text(doc.get("PackageVersion")),
                    "packageLocale": _str_or_none(doc.get("PackageLocale")),
                    "defaultLocale": _str_or_none(doc.get("DefaultLocale")),
                    "rawYaml": raw_text,
                }
            )
            docs_by_vdir.setdefault(vdir, []).append((path, doc))
        except Error as exc:
            if exc.code in ("bounds", "git", "integrity", "dependency"):
                raise
            raw_manifest_rows.append(
                {
                    "format": "cx-winget-raw-manifest/1",
                    "path": path,
                    "versionDirectory": vdir,
                    "blobOid": oid,
                    "sha256": sha256_hex,
                    "bytes": len(raw_bytes),
                    "parseOk": False,
                    "parseError": str(exc),
                    "manifestType": None,
                    "packageIdentifier": None,
                    "packageVersion": None,
                    "packageLocale": None,
                    "defaultLocale": None,
                    "rawYaml": raw_bytes.decode("utf-8", errors="replace"),
                }
            )

    global_installer_types: dict[str, int] = {}
    global_nested_types: dict[str, int] = {}
    global_architectures: dict[str, int] = {}
    global_unsupported_arches: dict[str, int] = {}
    global_default_locales: dict[str, int] = {}
    global_package_locales: dict[str, int] = {}
    global_installer_locales: dict[str, int] = {}
    global_scopes: dict[str, int] = {}
    global_platforms: dict[str, int] = {}
    global_min_os: dict[str, int] = {}
    global_elevation: dict[str, int] = {}
    condition_field_presence: dict[str, int] = {}
    unspecified_counts = {
        "missingInstallerType": 0,
        "missingArchitecture": 0,
        "missingInstallerLocale": 0,
        "missingScope": 0,
        "missingPlatform": 0,
        "missingMinimumOSVersion": 0,
        "missingSignatureSha256": 0,
        "missingInstallerSha256": 0,
    }
    total_observed_installers = 0

    version_observations: list[dict[str, object]] = []
    records_by_pkg_dir: dict[str, list[dict]] = {}

    for row in records:
        prov_path = row["provenance"]["path"]
        vdir = _normalize_version_dir(prov_path)
        vdir_parts = vdir.split("/")
        if len(vdir_parts) >= 4 and vdir_parts[0] == "manifests":
            pkg_dir = "/".join(vdir_parts[:4])
            records_by_pkg_dir.setdefault(pkg_dir, []).append(row)

        vdir_docs = docs_by_vdir.get(vdir) or docs_by_vdir.get(prov_path) or []
        default_locale: str | None = None
        package_locales_set: set[str] = set()
        installer_observations: list[dict[str, object]] = []

        for _path, doc in vdir_docs:
            mtype = _str_or_none(doc.get("ManifestType"))
            if mtype == "version":
                dl = _str_or_none(doc.get("DefaultLocale"))
                if dl:
                    default_locale = dl
            elif mtype == "singleton":
                pl = _str_or_none(doc.get("PackageLocale"))
                if pl:
                    if default_locale is None:
                        default_locale = pl
                    package_locales_set.add(pl)
            elif mtype == "defaultLocale":
                pl = _str_or_none(doc.get("PackageLocale"))
                if pl:
                    if default_locale is None:
                        default_locale = pl
                    package_locales_set.add(pl)
            elif mtype == "locale":
                pl = _str_or_none(doc.get("PackageLocale"))
                if pl:
                    package_locales_set.add(pl)

            raw_installers = doc.get("Installers")
            if (mtype in ("singleton", "installer") or raw_installers is not None) and isinstance(raw_installers, list):
                for inst in raw_installers:
                    if isinstance(inst, dict):
                        merged = _merge_installer_with_defaults(doc, inst)
                        installer_observations.append(_extract_installer_conditions(merged))

        if not installer_observations:
            for inst in row.get("winget", {}).get("installers", []):
                if isinstance(inst, dict):
                    installer_observations.append(_extract_installer_conditions(inst))

        _increment_count(global_default_locales, default_locale)
        package_locales = sorted(package_locales_set)
        for loc in package_locales:
            _increment_count(global_package_locales, loc)

        ver_installer_types: dict[str, int] = {}
        ver_nested_types: dict[str, int] = {}
        ver_architectures: dict[str, int] = {}
        ver_unsupported_arches: dict[str, int] = {}
        ver_installer_locales: dict[str, int] = {}
        ver_scopes: dict[str, int] = {}
        ver_platforms: dict[str, int] = {}
        ver_min_os: dict[str, int] = {}
        ver_elevation: dict[str, int] = {}

        for cond in installer_observations:
            total_observed_installers += 1
            itype = cond["installerType"]
            arch = cond["architecture"]
            iloc = cond["installerLocale"]
            scope = cond["scope"]
            min_os = cond["minimumOSVersion"]
            elev = cond["elevationRequirement"]
            nested_type = cond["nestedInstallerType"]
            platforms = cond["platform"]
            unsupported_arches = cond["unsupportedOSArchitectures"]

            _increment_count(ver_installer_types, itype)
            _increment_count(global_installer_types, itype)
            if nested_type:
                _increment_count(ver_nested_types, nested_type)
                _increment_count(global_nested_types, nested_type)
            _increment_count(ver_architectures, arch)
            _increment_count(global_architectures, arch)
            for u_arch in unsupported_arches:
                _increment_count(ver_unsupported_arches, u_arch)
                _increment_count(global_unsupported_arches, u_arch)
            _increment_count(ver_installer_locales, iloc)
            _increment_count(global_installer_locales, iloc)
            _increment_count(ver_scopes, scope)
            _increment_count(global_scopes, scope)
            if platforms:
                for plat in platforms:
                    _increment_count(ver_platforms, plat)
                    _increment_count(global_platforms, plat)
            else:
                _increment_count(ver_platforms, None)
                _increment_count(global_platforms, None)
            _increment_count(ver_min_os, min_os)
            _increment_count(global_min_os, min_os)
            _increment_count(ver_elevation, elev)
            _increment_count(global_elevation, elev)

            for key in cond["specifiedConditionKeys"]:
                condition_field_presence[key] = condition_field_presence.get(key, 0) + 1

            if not itype:
                unspecified_counts["missingInstallerType"] += 1
            if not arch:
                unspecified_counts["missingArchitecture"] += 1
            if not iloc:
                unspecified_counts["missingInstallerLocale"] += 1
            if not scope:
                unspecified_counts["missingScope"] += 1
            if not platforms:
                unspecified_counts["missingPlatform"] += 1
            if not min_os:
                unspecified_counts["missingMinimumOSVersion"] += 1
            if not cond["hasSignatureSha256"]:
                unspecified_counts["missingSignatureSha256"] += 1
            if not cond["hasInstallerSha256"]:
                unspecified_counts["missingInstallerSha256"] += 1

        version_observations.append(
            {
                "packageName": row["name"],
                "version": row["version"],
                "versionDirectory": vdir,
                "manifestLayout": row["winget"]["manifestLayout"],
                "manifestFiles": sorted(p for p, _doc in vdir_docs),
                "defaultLocale": default_locale,
                "packageLocales": package_locales,
                "installerCount": len(installer_observations),
                "installerTypes": dict(sorted(ver_installer_types.items())),
                "nestedInstallerTypes": dict(sorted(ver_nested_types.items())),
                "architectures": dict(sorted(ver_architectures.items())),
                "unsupportedOSArchitectures": dict(sorted(ver_unsupported_arches.items())),
                "installerLocales": dict(sorted(ver_installer_locales.items())),
                "scopes": dict(sorted(ver_scopes.items())),
                "platforms": dict(sorted(ver_platforms.items())),
                "minimumOSVersions": dict(sorted(ver_min_os.items())),
                "elevationRequirements": dict(sorted(ver_elevation.items())),
                "installers": installer_observations,
            }
        )

    entries_by_pkg = _manifest_version_dir_entries(getattr(reader, "entries", {}))
    all_pkg_dirs = sorted(set(entries_by_pkg) | set(records_by_pkg_dir))
    package_observations: list[dict[str, object]] = []
    packages_with_multiple_versions = 0
    packages_with_latest_dir = 0
    total_observed_version_dirs = 0
    total_uncollected_version_dirs = 0

    for pkg_dir in all_pkg_dirs:
        tree_info = entries_by_pkg.get(
            pkg_dir,
            {"versionDirs": set(), "latestNamedDirs": set(), "symlinks": set(), "submodules": set()},
        )
        pkg_rows = records_by_pkg_dir.get(pkg_dir, [])
        collected_vdirs = sorted({_normalize_version_dir(r["provenance"]["path"]) for r in pkg_rows})
        observed_vdirs = sorted(tree_info["versionDirs"] | set(collected_vdirs))
        uncollected_vdirs = sorted(set(observed_vdirs) - set(collected_vdirs))
        collected_versions = sorted({r["version"] for r in pkg_rows})
        latest_dirs = sorted(tree_info["latestNamedDirs"])
        multi_version = len(collected_versions) > 1 or len(collected_vdirs) > 1
        if multi_version:
            packages_with_multiple_versions += 1
        if latest_dirs:
            packages_with_latest_dir += 1
        total_observed_version_dirs += len(observed_vdirs)
        total_uncollected_version_dirs += len(uncollected_vdirs)
        package_observations.append(
            {
                "packageDirectory": pkg_dir,
                "packageNames": sorted({r["name"] for r in pkg_rows}),
                "observedVersionDirectories": observed_vdirs,
                "collectedVersionDirectories": collected_vdirs,
                "uncollectedVersionDirectories": uncollected_vdirs,
                "collectedVersions": collected_versions,
                "hasLatestNamedDirectory": bool(latest_dirs),
                "latestNamedDirectories": latest_dirs,
                "symlinks": sorted(tree_info["symlinks"]),
                "submodules": sorted(tree_info["submodules"]),
                "singleLatestTreatedAsFull": False,
                "multiVersionPackage": multi_version,
            }
        )

    raw_yaml_bytes = sum(int(item["bytes"]) for item in raw_manifest_rows)
    summary = {
        "versionCoverage": {
            "observedPackageDirectories": len(all_pkg_dirs),
            "observedVersionDirectories": total_observed_version_dirs,
            "collectedVersionRecords": len(records),
            "collectedPackages": len({r["name"] for r in records}),
            "packagesWithMultipleVersions": packages_with_multiple_versions,
            "packagesWithLatestNamedDirectory": packages_with_latest_dir,
            "uncollectedVersionDirectories": total_uncollected_version_dirs,
            "singleLatestDirectoryTreatedAsFull": False,
            "historicalVersionsCollected": False,
        },
        "observedInstallers": total_observed_installers,
        "installerTypes": dict(sorted(global_installer_types.items())),
        "nestedInstallerTypes": dict(sorted(global_nested_types.items())),
        "architectures": dict(sorted(global_architectures.items())),
        "unsupportedOSArchitectures": dict(sorted(global_unsupported_arches.items())),
        "defaultLocales": dict(sorted(global_default_locales.items())),
        "packageLocales": dict(sorted(global_package_locales.items())),
        "installerLocales": dict(sorted(global_installer_locales.items())),
        "scopes": dict(sorted(global_scopes.items())),
        "platforms": dict(sorted(global_platforms.items())),
        "minimumOSVersions": dict(sorted(global_min_os.items())),
        "elevationRequirements": dict(sorted(global_elevation.items())),
        "conditionFieldPresence": dict(sorted(condition_field_presence.items())),
        "installerExecution": {
            "executed": 0,
            "policy": "never",
            "externalDownloads": 0,
        },
        "rawYamlPreservation": {
            "preservedFiles": len(raw_manifest_rows),
            "preservedBytes": raw_yaml_bytes,
            "parseFailures": sum(1 for item in raw_manifest_rows if not item["parseOk"]),
            "artifactFile": "raw-manifests.jsonl",
        },
    }
    platform_gaps = {
        "hostExecutionGap": "WinGet installers are Windows installers/packages and are never downloaded or executed during Git manifest collection.",
        "targetResolutionGap": "Architecture, Platform, MinimumOSVersion, InstallerLocale, Scope, Markets, Dependencies, and ElevationRequirement are observed as raw manifest conditions; no target variant is selected or verified against a host OS.",
        "historicalCoverageGap": "All version directories under manifests/ in the pinned Git commit are enumerated (a single latest directory is never treated as the full catalog), while withdrawn or deleted versions from prior Git commits are not collected.",
        "unspecifiedFieldCounts": unspecified_counts,
        "uncollectedVersionDirectories": total_uncollected_version_dirs,
    }
    observations_doc = {
        "format": "cx-winget-observations/1",
        "schema": 1,
        "revision": reader.commit,
        "rootTree": reader.tree,
        "url": url,
        "registry": registry,
        "summary": summary,
        "platformGaps": platform_gaps,
        "packages": package_observations,
        "versions": version_observations,
    }
    raw_manifests_bytes = b"".join(catalog.canonical_json_bytes(item) + b"\n" for item in raw_manifest_rows)
    observations_bytes = catalog.canonical_json_bytes(observations_doc)
    return {
        "summary": summary,
        "platformGaps": platform_gaps,
        "rawManifestsBytes": raw_manifests_bytes,
        "observationsBytes": observations_bytes,
        "rawYamlManifests": len(raw_manifest_rows),
        "rawYamlBytes": raw_yaml_bytes,
        "observedInstallers": total_observed_installers,
        "observedPackageDirectories": len(all_pkg_dirs),
        "observedVersionDirectories": total_observed_version_dirs,
        "uncollectedVersionDirectories": total_uncollected_version_dirs,
        "packagesWithMultipleVersions": packages_with_multiple_versions,
        "packagesWithLatestNamedDirectory": packages_with_latest_dir,
    }


class GitSnapshot:
    """Only commit/tree/blob reads under manifests/. No checkout, filters, or installers."""

    def __init__(self, repo: Path, revision: str, git: str, bounds: dict[str, int]):
        if not OID.fullmatch(revision):
            fail("arguments", "--revision must be a full 40-character commit ID")
        self.command = [str(git), "--no-pager", "--no-replace-objects", "-C", str(repo)]
        self.env = {k: v for k, v in os.environ.items() if not k.startswith("GIT_")}
        self.env.update(
            GIT_NO_LAZY_FETCH="1",
            GIT_NO_REPLACE_OBJECTS="1",
            GIT_TERMINAL_PROMPT="0",
            GIT_OPTIONAL_LOCKS="0",
            GIT_ALLOW_PROTOCOL="",
        )
        self.bounds = bounds
        self.total = 0
        self.commit = self.run(["rev-parse", "--verify", revision + "^{commit}"], 128).decode().strip()
        if self.commit != revision:
            fail("snapshot", "revision is not the requested commit")
        self.tree = self.run(["rev-parse", revision + "^{tree}"], 128).decode().strip()
        listing = self.run(
            ["ls-tree", "-r", "-t", "-z", "--full-tree", revision, "--", "manifests"],
            bounds["maxTreeBytes"],
        )
        self.entries: dict[str, tuple[str, str, str]] = {}
        for row in listing.split(b"\0"):
            if not row:
                continue
            try:
                meta, raw_path = row.split(b"\t", 1)
                mode, kind, oid = meta.decode("ascii").split()
                path = raw_path.decode("utf-8", errors="strict")
            except (ValueError, UnicodeError):
                fail("snapshot", "invalid Git tree entry")
            if path.startswith("/") or any(part in ("", ".", "..") for part in path.split("/")):
                fail("snapshot", "invalid source-relative Git path")
            if not OID.fullmatch(oid) or path in self.entries:
                fail("snapshot", "invalid or duplicate Git tree entry")
            self.entries[path] = (mode, kind, oid)
            if len(self.entries) > bounds["maxEntries"]:
                fail("bounds", "Git entry count exceeded")
        self.stderr = tempfile.TemporaryFile()
        self.batch = subprocess.Popen(
            self.command + ["cat-file", "--batch"],
            env=self.env,
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            stderr=self.stderr,
        )

    def run(self, args: list[str], limit: int) -> bytes:
        with tempfile.TemporaryFile() as err:
            process = subprocess.Popen(
                self.command + args,
                env=self.env,
                stdout=subprocess.PIPE,
                stderr=err,
            )
            try:
                data = process.stdout.read(limit + 1)
                if len(data) > limit:
                    fail("bounds", "Git output exceeded configured byte limit")
                code = process.wait()
                if code:
                    err.seek(0)
                    fail("git", err.read(2048).decode("utf-8", errors="replace").strip())
                return data
            finally:
                process.stdout.close()
                if process.poll() is None:
                    process.kill()
                    process.wait()

    def blob(self, path: str) -> tuple[bytes, dict]:
        mode, kind, oid = self.entries[path]
        if mode not in ("100644", "100755") or kind != "blob":
            fail("metadata", f"{path}: metadata must be a regular Git blob")
        self.batch.stdin.write((oid + "\n").encode("ascii"))
        self.batch.stdin.flush()
        header = self.batch.stdout.readline(160)
        try:
            actual, kind, size_text = header.decode("ascii").strip().split()
            size = int(size_text)
        except (ValueError, UnicodeDecodeError):
            fail("git", f"{path}: missing or malformed Git blob response")
        if actual != oid or kind != "blob" or size < 0:
            fail("git", f"{path}: wrong Git object response")
        if size > self.bounds["maxBlobBytes"] or self.total + size > self.bounds["maxTotalBlobBytes"]:
            fail("bounds", f"{path}: Git blob byte budget exceeded")
        raw = self.batch.stdout.read(size)
        if len(raw) != size or self.batch.stdout.read(1) != b"\n":
            fail("git", f"{path}: truncated Git blob response")
        self.total += size
        if hashlib.sha1(b"blob " + str(size).encode() + b"\0" + raw).hexdigest() != oid:
            fail("integrity", f"{path}: Git blob identity mismatch")
        return raw, {
            "path": path,
            "gitBlob": oid,
            "sha256": hashlib.sha256(raw).hexdigest(),
            "bytes": size,
        }

    def close(self) -> None:
        self.batch.stdin.close()
        self.batch.stdout.close()
        if self.batch.poll() is None:
            self.batch.terminate()
        self.batch.wait()
        self.stderr.close()


def _validate_dependencies_block(deps: object, label: str) -> list[dict]:
    if deps is None:
        return []
    if not isinstance(deps, dict):
        fail("metadata", f"{label}: Dependencies must be an object")
    pkg_deps = deps.get("PackageDependencies")
    if pkg_deps is None:
        return []
    if not isinstance(pkg_deps, list):
        fail("metadata", f"{label}: PackageDependencies must be an array")
    out: list[dict] = []
    for idx, item in enumerate(pkg_deps):
        if not isinstance(item, dict):
            fail("metadata", f"{label}.PackageDependencies[{idx}]: expected object")
        dep_id = text(item.get("PackageIdentifier"), f"{label}.PackageDependencies[{idx}].PackageIdentifier")
        min_ver = optional_text(item, "MinimumVersion", f"{label}.PackageDependencies[{idx}]")
        out.append({"name": dep_id, "minimumVersion": min_ver})
    return out


def _extract_installers(installer_doc: dict, label: str) -> tuple[list[dict], dict, list[dict], list[str], list[str], list[str], dict]:
    raw_installers = installer_doc.get("Installers")
    if not isinstance(raw_installers, list) or not raw_installers:
        fail("metadata", f"{label}: Installers must be a non-empty array")

    defaults = {k: deepcopy(installer_doc[k]) for k in INSTALLER_DEFAULT_KEYS if k in installer_doc}
    top_deps = _validate_dependencies_block(installer_doc.get("Dependencies"), f"{label}.Dependencies")

    installers_meta: list[dict] = []
    dep_observations: list[dict] = []
    for item in top_deps:
        dep_observations.append({"name": item["name"], "minimumVersion": item["minimumVersion"], "condition": None})

    architectures: set[str] = set()
    scopes: set[str] = set()
    installer_types: set[str] = set()
    per_installer_deps: list[dict] = []

    for idx, item in enumerate(raw_installers):
        if not isinstance(item, dict):
            fail("metadata", f"{label}.Installers[{idx}]: expected object")
        merged = deepcopy(defaults)
        merged.update(deepcopy(item))

        arch = optional_text(merged, "Architecture", f"{label}.Installers[{idx}]")
        scope = optional_text(merged, "Scope", f"{label}.Installers[{idx}]")
        itype = optional_text(merged, "InstallerType", f"{label}.Installers[{idx}]")
        nested_type = optional_text(merged, "NestedInstallerType", f"{label}.Installers[{idx}]")
        locale = optional_text(merged, "InstallerLocale", f"{label}.Installers[{idx}]")
        min_os = optional_text(merged, "MinimumOSVersion", f"{label}.Installers[{idx}]")
        inst_url = optional_text(merged, "InstallerUrl", f"{label}.Installers[{idx}]")
        inst_sha = optional_text(merged, "InstallerSha256", f"{label}.Installers[{idx}]")

        if arch:
            architectures.add(arch)
        if scope:
            scopes.add(scope)
        if itype:
            installer_types.add(itype)

        item_deps = _validate_dependencies_block(
            item.get("Dependencies"),
            f"{label}.Installers[{idx}].Dependencies",
        )
        if "Dependencies" in item:
            per_installer_deps.append({"installerIndex": idx, "dependencies": deepcopy(item["Dependencies"])})

        cond_parts = []
        if arch:
            cond_parts.append(f"architecture={arch}")
        if scope:
            cond_parts.append(f"scope={scope}")
        if itype:
            cond_parts.append(f"installerType={itype}")
        condition = "; ".join(cond_parts) if cond_parts else None
        for dep in item_deps:
            dep_observations.append(
                {"name": dep["name"], "minimumVersion": dep["minimumVersion"], "condition": condition}
            )

        entry = {
            "architecture": arch,
            "scope": scope,
            "installerType": itype,
            "nestedInstallerType": nested_type,
            "installerLocale": locale,
            "platform": deepcopy(merged.get("Platform")),
            "minimumOSVersion": min_os,
            "installerUrl": inst_url,
            "installerSha256": inst_sha,
            "commands": deepcopy(merged.get("Commands")),
            "dependencies": deepcopy(merged.get("Dependencies")),
            "consumerMaterial": False,
            "raw": deepcopy(item),
        }
        installers_meta.append(entry)

    # Deduplicate normalized runtime dependency observations deterministically; never mark active/resolved.
    dedup_deps: list[dict] = []
    seen_dep_keys: set[tuple[str, str | None, str | None]] = set()
    for obs in dep_observations:
        key = (obs["name"], obs["minimumVersion"], obs["condition"])
        if key in seen_dep_keys:
            continue
        seen_dep_keys.add(key)
        edge: dict[str, object] = {"name": obs["name"], "role": "runtime", "active": False}
        if obs["minimumVersion"] is not None:
            constraint = f">={obs['minimumVersion']}"
            edge["version"] = constraint
            edge["constraint"] = constraint
        if obs["condition"] is not None:
            edge["condition"] = obs["condition"]
        dedup_deps.append(edge)
    dedup_deps.sort(key=lambda d: (d["name"], str(d.get("version", "")), str(d.get("condition", ""))))

    raw_dependencies_meta: dict[str, object] = {}
    if "Dependencies" in installer_doc:
        raw_dependencies_meta["topLevel"] = deepcopy(installer_doc["Dependencies"])
    if per_installer_deps:
        raw_dependencies_meta["perInstaller"] = per_installer_deps

    return (
        installers_meta,
        defaults,
        dedup_deps,
        sorted(architectures),
        sorted(scopes),
        sorted(installer_types),
        raw_dependencies_meta,
    )


def _classify_manifest_role(filename: str, doc: dict, dir_package_id: str, dir_version: str, path: str) -> tuple[str, str | None]:
    pkg_id = text(doc.get("PackageIdentifier"), f"{path}.PackageIdentifier")
    pkg_ver = text(doc.get("PackageVersion"), f"{path}.PackageVersion")
    if pkg_id.casefold() != dir_package_id.casefold():
        fail("metadata", f"{path}: PackageIdentifier {pkg_id!r} disagrees with directory {dir_package_id!r}")
    if pkg_ver != dir_version:
        fail("metadata", f"{path}: PackageVersion {pkg_ver!r} disagrees with directory {dir_version!r}")

    folded_id = dir_package_id.casefold()
    folded_name = filename.casefold()
    if "ManifestType" in doc and doc["ManifestType"] is not None:
        manifest_type = text(doc["ManifestType"], f"{path}.ManifestType")
    else:
        manifest_type = None

    if folded_name == folded_id + ".yaml":
        if manifest_type is None or manifest_type == "singleton":
            if "Installers" not in doc:
                fail("metadata", f"{path}: singleton manifest missing Installers")
            return "singleton", None
        if manifest_type == "version":
            return "version", None
        fail("metadata", f"{path}: unexpected ManifestType {manifest_type!r} for {filename!r}")

    if folded_name == folded_id + ".installer.yaml":
        if manifest_type != "installer":
            fail("metadata", f"{path}: expected ManifestType 'installer', got {manifest_type!r}")
        return "installer", None

    locale_prefix = folded_id + ".locale."
    if folded_name.startswith(locale_prefix) and folded_name.endswith(".yaml"):
        tag = filename[len(locale_prefix):-5]
        if not tag:
            fail("metadata", f"{path}: empty locale tag in filename")
        pkg_locale = text(doc.get("PackageLocale"), f"{path}.PackageLocale")
        if pkg_locale.casefold() != tag.casefold():
            fail("metadata", f"{path}: PackageLocale {pkg_locale!r} disagrees with filename tag {tag!r}")
        if manifest_type not in ("defaultLocale", "locale"):
            fail("metadata", f"{path}: expected ManifestType 'defaultLocale' or 'locale', got {manifest_type!r}")
        return manifest_type, pkg_locale

    fail("metadata", f"{path}: unrecognized WinGet manifest filename {filename!r}")
    raise AssertionError("unreachable")


def _assemble_version_manifests(
    version_dir: str,
    yaml_paths: list[str],
    reader: GitSnapshot,
    yaml_mod,
    loader_cls,
    bounds: dict[str, int],
) -> tuple[dict, list[dict]]:
    if len(yaml_paths) > bounds["maxYamlFilesPerVersion"]:
        fail("bounds", f"{version_dir}: YAML file count exceeds maxYamlFilesPerVersion ({bounds['maxYamlFilesPerVersion']})")

    parts = version_dir.split("/")
    letter = parts[1]
    dir_package_id = ".".join(parts[2:-1])
    dir_version = parts[-1]

    parsed_entries: list[dict] = []
    blob_metas: list[dict] = []

    for path in sorted(yaml_paths):
        raw, meta = reader.blob(path)
        blob_metas.append(meta)
        raw_yaml, doc = parse_yaml_bytes(raw, path, yaml_mod, loader_cls, bounds)
        filename = path.rsplit("/", 1)[-1]
        role, locale_tag = _classify_manifest_role(filename, doc, dir_package_id, dir_version, path)
        parsed_entries.append(
            {
                "role": role,
                "locale": locale_tag,
                "path": path,
                "meta": meta,
                "rawYaml": raw_yaml,
                "doc": doc,
            }
        )

    by_role: dict[str, list[dict]] = {}
    for entry in parsed_entries:
        by_role.setdefault(entry["role"], []).append(entry)

    role_counts = {
        "versionManifests": len(by_role.get("version", [])),
        "installerManifests": len(by_role.get("installer", [])),
        "defaultLocaleManifests": len(by_role.get("defaultLocale", [])),
        "localeManifests": len(by_role.get("locale", [])),
        "singletonManifests": len(by_role.get("singleton", [])),
    }

    if "singleton" in by_role:
        if len(parsed_entries) != 1:
            fail("metadata", f"{version_dir}: singleton manifest cannot coexist with multi-file manifests")
        singleton_entry = by_role["singleton"][0]
        doc = singleton_entry["doc"]
        layout = "singleton"
        primary_entry = singleton_entry
        installer_entry = singleton_entry
        default_locale_entry = singleton_entry
        locale_entries: list[dict] = []
        default_locale = optional_text(doc, "PackageLocale", singleton_entry["path"])
        manifest_version = optional_text(doc, "ManifestVersion", singleton_entry["path"])
        manifests_payload: dict[str, object] = {
            "singleton": {
                "path": singleton_entry["path"],
                "gitBlob": singleton_entry["meta"]["gitBlob"],
                "sha256": singleton_entry["meta"]["sha256"],
                "bytes": singleton_entry["meta"]["bytes"],
                "manifestType": doc.get("ManifestType", "singleton"),
                "rawYaml": singleton_entry["rawYaml"],
                "parsed": deepcopy(doc),
            }
        }
    else:
        if len(by_role.get("version", [])) != 1:
            fail("metadata", f"{version_dir}: multi-file directory must contain exactly one version manifest")
        if len(by_role.get("installer", [])) != 1:
            fail("metadata", f"{version_dir}: multi-file directory must contain exactly one installer manifest")
        if len(by_role.get("defaultLocale", [])) != 1:
            fail("metadata", f"{version_dir}: multi-file directory must contain exactly one defaultLocale manifest")

        version_entry = by_role["version"][0]
        installer_entry = by_role["installer"][0]
        default_locale_entry = by_role["defaultLocale"][0]
        locale_entries = sorted(by_role.get("locale", []), key=lambda x: x["path"])

        seen_locales = {default_locale_entry["locale"].casefold()}
        for loc in locale_entries:
            folded = loc["locale"].casefold()
            if folded in seen_locales:
                fail("metadata", f"{version_dir}: duplicate locale manifest for {loc['locale']!r}")
            seen_locales.add(folded)

        default_locale = text(version_entry["doc"].get("DefaultLocale"), f"{version_entry['path']}.DefaultLocale")
        if default_locale_entry["locale"].casefold() != default_locale.casefold():
            fail(
                "metadata",
                f"{version_dir}: DefaultLocale {default_locale!r} does not match defaultLocale manifest {default_locale_entry['locale']!r}",
            )

        layout = "multi-file"
        primary_entry = version_entry
        manifest_version = optional_text(version_entry["doc"], "ManifestVersion", version_entry["path"])

        def _manifest_blob_record(item: dict) -> dict:
            return {
                "path": item["path"],
                "gitBlob": item["meta"]["gitBlob"],
                "sha256": item["meta"]["sha256"],
                "bytes": item["meta"]["bytes"],
                "manifestType": item["doc"].get("ManifestType"),
                "rawYaml": item["rawYaml"],
                "parsed": deepcopy(item["doc"]),
            }

        manifests_payload = {
            "version": _manifest_blob_record(version_entry),
            "installer": _manifest_blob_record(installer_entry),
            "defaultLocale": _manifest_blob_record(default_locale_entry),
            "locales": [
                {"locale": loc["locale"], **_manifest_blob_record(loc)}
                for loc in locale_entries
            ],
        }

    # Ensure PackageIdentifier casing consistency across all manifests in the version directory.
    canonical_pkg_id = primary_entry["doc"]["PackageIdentifier"]
    canonical_version = primary_entry["doc"]["PackageVersion"]
    for entry in parsed_entries:
        if entry["doc"]["PackageIdentifier"] != canonical_pkg_id:
            fail(
                "metadata",
                f"{entry['path']}: inconsistent PackageIdentifier casing {entry['doc']['PackageIdentifier']!r} vs {canonical_pkg_id!r}",
            )

    (
        installers_meta,
        installer_defaults,
        norm_deps,
        architectures,
        scopes,
        installer_types,
        raw_deps_meta,
    ) = _extract_installers(installer_entry["doc"], installer_entry["path"])

    locale_doc = default_locale_entry["doc"]
    pkg_name = optional_text(locale_doc, "PackageName", default_locale_entry["path"])
    publisher = optional_text(locale_doc, "Publisher", default_locale_entry["path"])
    pkg_license = locale_doc.get("License")
    if pkg_license is not None and not isinstance(pkg_license, str):
        fail("metadata", f"{default_locale_entry['path']}.License: expected string or null")
    pkg_url = optional_text(locale_doc, "PackageUrl", default_locale_entry["path"])
    short_desc = locale_doc.get("ShortDescription")
    long_desc = locale_doc.get("Description")
    if short_desc is not None and not isinstance(short_desc, str):
        fail("metadata", f"{default_locale_entry['path']}.ShortDescription: expected string")
    if long_desc is not None and not isinstance(long_desc, str):
        fail("metadata", f"{default_locale_entry['path']}.Description: expected string")

    assembled = {
        "canonicalPkgId": canonical_pkg_id,
        "canonicalVersion": canonical_version,
        "layout": layout,
        "primaryPath": primary_entry["path"],
        "coordinates": {
            "letter": letter,
            "publisherSegment": parts[2],
            "packagePathSegments": parts[2:-1],
            "directoryPackageId": dir_package_id,
            "directoryVersion": dir_version,
            "directoryPath": version_dir,
            "files": [entry["path"] for entry in parsed_entries],
        },
        "roleCounts": role_counts,
        "defaultLocale": default_locale,
        "manifestVersion": manifest_version,
        "packageName": pkg_name,
        "publisher": publisher,
        "license": pkg_license,
        "homepage": pkg_url,
        "descriptionSource": short_desc if short_desc is not None else long_desc,
        "installers": installers_meta,
        "installerDefaults": installer_defaults,
        "architectures": architectures,
        "scopes": scopes,
        "installerTypes": installer_types,
        "rawDependencies": raw_deps_meta,
        "normalizedDependencies": norm_deps,
        "manifests": manifests_payload,
    }
    return assembled, blob_metas


def build_package_record(
    assembled: dict,
    *,
    registry: str,
    url: str,
    commit: str,
    current_versions: list[str],
) -> dict:
    name = assembled["canonicalPkgId"]
    version = assembled["canonicalVersion"]
    provenance = {
        "transport": "git",
        "format": "winget",
        "git": url,
        "commit": commit,
        "path": assembled["primaryPath"],
    }
    winget_meta: dict[str, object] = {
        "id": name,
        "manifestLayout": assembled["layout"],
        "coordinates": assembled["coordinates"],
        "manifests": assembled["manifests"],
        "installers": assembled["installers"],
        "installerDefaults": assembled["installerDefaults"],
        "architectures": assembled["architectures"],
        "scopes": assembled["scopes"],
        "installerTypes": assembled["installerTypes"],
        "dependencies": assembled["rawDependencies"],
        "historyCollected": False,
        "withdrawnHistoricCommitsCollected": False,
        "targetsEvaluated": False,
        "dependenciesEvaluated": False,
    }
    if assembled["packageName"] is not None:
        winget_meta["name"] = assembled["packageName"]
    if assembled["publisher"] is not None:
        winget_meta["publisher"] = assembled["publisher"]
    if assembled["defaultLocale"] is not None:
        winget_meta["defaultLocale"] = assembled["defaultLocale"]
    if assembled["manifestVersion"] is not None:
        winget_meta["manifestVersion"] = assembled["manifestVersion"]

    row: dict[str, object] = {
        "format": catalog.PACKAGE_FORMAT,
        "registry": registry,
        "provider": "winget",
        "name": name,
        "version": version,
        "locator": f"{registry}:{name}@{version}",
        "provenance": provenance,
        "dependencies": assembled["normalizedDependencies"],
        "source": None,
        "yanked": False,
        "dependenciesResolved": False,
        "revision": None,
        "releases": [
            {"version": v, "yanked": False, "sourceScope": "current-commit-directory"}
            for v in current_versions
        ],
        "recipeWarning": (
            "Collector reads WinGet YAML metadata only; installers, scripts, and "
            "dependencies were neither downloaded, executed, nor verified as portable consumer material."
        ),
        "winget": winget_meta,
    }
    if assembled["descriptionSource"] is not None:
        row["description"] = sanitize_display_text(
            assembled["descriptionSource"],
            assembled["primaryPath"] + ".description",
        )
    if assembled["homepage"] is not None:
        row["homepage"] = assembled["homepage"]
    if "license" in assembled and assembled["license"] is not None:
        row["license"] = assembled["license"]
    return row


def _discover_manifest_tree(entries: dict[str, tuple[str, str, str]], bounds: dict[str, int]):
    """Group manifests/<letter>/<publisher>/<package...>/<version>/*.yaml deterministically."""
    version_files: dict[str, list[str]] = {}
    unexpected: list[tuple[str, str]] = []

    for path in sorted(entries):
        mode, kind, _ = entries[path]
        if kind == "tree":
            continue
        if not path.startswith("manifests/"):
            unexpected.append((path, "entry outside manifests/"))
            continue
        if mode not in ("100644", "100755") or kind != "blob":
            unexpected.append((path, "non-regular Git entry under manifests/"))
            continue
        parts = path.split("/")
        if (
            len(parts) < 6
            or len(parts[1]) != 1
            or not parts[1].isalnum()
            or not parts[-1].lower().endswith(".yaml")
        ):
            unexpected.append((path, "unrecognized manifest path outside manifests/<letter>/<publisher>/<package>/<version>/*.yaml"))
            continue
        version_dir = "/".join(parts[:-1])
        version_files.setdefault(version_dir, []).append(path)

    # Reject nested subdirectories inside any discovered version directory.
    nested_conflicts: set[str] = set()
    sorted_vdirs = sorted(version_files)
    for idx, vdir in enumerate(sorted_vdirs):
        prefix = vdir + "/"
        j = idx + 1
        while j < len(sorted_vdirs) and sorted_vdirs[j].startswith(prefix):
            nested_conflicts.add(vdir)
            nested_conflicts.add(sorted_vdirs[j])
            j += 1

    package_dirs: set[str] = set()
    valid_vdirs: list[str] = []
    for vdir in sorted_vdirs:
        pkg_dir = vdir.rsplit("/", 1)[0]
        package_dirs.add(pkg_dir)
        if vdir in nested_conflicts:
            unexpected.append((vdir, "nested version directory hierarchy under manifests/"))
        else:
            valid_vdirs.append(vdir)

    if len(package_dirs) > bounds["maxPackages"]:
        fail("bounds", f"WinGet package directory count {len(package_dirs)} exceeds maxPackages ({bounds['maxPackages']})")
    if len(valid_vdirs) + len(nested_conflicts) > bounds["maxVersions"]:
        fail("bounds", f"WinGet version directory count exceeds maxVersions ({bounds['maxVersions']})")

    return package_dirs, valid_vdirs, version_files, unexpected


def collect(
    repo: Path | str,
    revision: str,
    output: Path | str,
    *,
    git: str = "git",
    url: str = "https://github.com/microsoft/winget-pkgs",
    registry: str = "winget",
    bounds: dict[str, int] | None = None,
    require_complete_current: bool = False,
) -> dict:
    if bounds and set(bounds) - set(DEFAULTS):
        fail("arguments", "unknown collector bound")
    effective_bounds = dict(DEFAULTS, **(bounds or {}))
    if any(not positive_int(x) for x in effective_bounds.values()):
        fail("arguments", "bounds must be positive integers")
    if any(value > DEFAULTS[key] for key, value in effective_bounds.items()):
        fail("arguments", "collector caps may be lowered, not raised")

    if not isinstance(registry, str) or not NAME.fullmatch(registry):
        fail("arguments", "invalid registry name")
    source_id = "winget-current" if registry == "winget" else "winget-" + registry + "-current"

    if not isinstance(url, str) or len(url) > 2048 or any(ord(c) <= 32 or ord(c) == 127 or c == "\\" for c in url):
        fail("arguments", "invalid logical repository URL")
    try:
        parsed_url = urlsplit(url)
        _ = parsed_url.port
    except ValueError:
        fail("arguments", "invalid logical repository URL")
    if (
        parsed_url.scheme != "https"
        or not parsed_url.hostname
        or parsed_url.username
        or parsed_url.password
        or parsed_url.query
        or parsed_url.fragment
    ):
        fail("arguments", "--url must declare a credential-free HTTPS repository identity")

    yaml_mod = _require_yaml()
    loader_cls = _make_strict_yaml_loader(yaml_mod)
    schemas = catalog.SchemaRegistry()

    reader = GitSnapshot(Path(repo), revision, git, effective_bounds)
    failures: list[dict] = []
    inputs: list[dict] = []
    assembled_rows: list[dict] = []
    role_totals = {
        "versionManifests": 0,
        "installerManifests": 0,
        "defaultLocaleManifests": 0,
        "localeManifests": 0,
        "singletonManifests": 0,
    }

    def issue(scope: str, path: str, exc: Error) -> None:
        failures.append(
            {
                "scope": scope,
                "path": path,
                "code": exc.code,
                "message": exc.message[:1500],
            }
        )

    try:
        package_dirs, valid_vdirs, version_files, unexpected = _discover_manifest_tree(
            reader.entries,
            effective_bounds,
        )
        for bad_path, reason in unexpected:
            issue("current", bad_path, Error("metadata", reason))

        if not valid_vdirs and not unexpected:
            fail("bounds", "empty manifests/ directory at pinned revision")

        for vdir in valid_vdirs:
            try:
                assembled, blob_metas = _assemble_version_manifests(
                    vdir,
                    version_files[vdir],
                    reader,
                    yaml_mod,
                    loader_cls,
                    effective_bounds,
                )
                inputs.extend(blob_metas)
                assembled_rows.append(assembled)
            except Error as exc:
                if exc.code in ("bounds", "git", "integrity", "dependency"):
                    raise
                issue("current", vdir, exc)

        # Group enumerated versions per canonical package.
        versions_by_pkg: dict[str, list[str]] = {}
        for assembled in assembled_rows:
            pkg_key = assembled["canonicalPkgId"]
            versions_by_pkg.setdefault(pkg_key, []).append(assembled["canonicalVersion"])
        for pkg_key in versions_by_pkg:
            versions_by_pkg[pkg_key] = sorted(set(versions_by_pkg[pkg_key]))

        records: list[dict] = []
        for assembled in assembled_rows:
            vdir = assembled["coordinates"]["directoryPath"]
            try:
                pkg_key = assembled["canonicalPkgId"]
                row = build_package_record(
                    assembled,
                    registry=registry,
                    url=url,
                    commit=reader.commit,
                    current_versions=versions_by_pkg[pkg_key],
                )
                catalog.validate_package_record(
                    row,
                    schemas,
                    vdir,
                    expected_provider="winget",
                    expected_registry=registry,
                )
                package_bytes = catalog.canonical_json_bytes(row)
                identity = catalog.extract_identity(row)
                downstream = {
                    "format": catalog.RECORD_FORMAT,
                    "id": catalog.compute_identity_id(identity),
                    "sourceIds": [source_id],
                    "identity": identity,
                    "capability": catalog.classify_capability(row),
                    "recordSha256": hashlib.sha256(package_bytes).hexdigest(),
                    "package": row,
                }
                schemas.validate(schemas.shard_record, downstream, vdir + " downstream record")
                if len(catalog.canonical_json_bytes(downstream)) + 1 > effective_bounds["maxRecordBytes"]:
                    fail("bounds", f"{vdir}: normalized record byte budget exceeded")
                records.append(row)
                for key, val in assembled["roleCounts"].items():
                    role_totals[key] += val
            except Error as exc:
                if exc.code in ("bounds", "git", "integrity", "dependency"):
                    raise
                issue("current", vdir, exc)

        records.sort(key=lambda r: (r["name"], r["version"], r["provenance"]["path"]))
        failures.sort(key=lambda f: (f["scope"], f["path"], f["code"], f["message"]))

        complete = (
            len(records) == len(valid_vdirs)
            and not unexpected
            and not any(x["scope"] == "current" for x in failures)
        )
        if require_complete_current and not complete:
            fail(
                "coverage",
                f"current manifests directory incomplete: {len(records)}/{len(valid_vdirs)} version records, {len(failures)} failures",
            )
        if not records:
            fail("coverage", "no valid WinGet manifest metadata collected")

        observation_bundle = _build_winget_observations(
            reader,
            records,
            inputs,
            url,
            registry,
            effective_bounds,
        )
        unique_packages = len({r["name"] for r in records})
        errors = [
            (x["scope"] + ":" + x["path"] + ": " + x["message"])[:2000]
            for x in failures[:1000]
        ]
        if len(failures) > 1000:
            errors.append(f"{len(failures) - 1000} additional failures are recorded in collection.json")

        coverage = {
            "status": "partial",
            "scope": "current",
            "currentCatalog": complete,
            "historicalVersions": False,
            "targets": [],
            "truncated": False,
            "expectedRecords": len(records),
            "expectedPackages": unique_packages,
            "actualScope": (
                "current WinGet manifests/<letter>/<publisher>/<package>/<version>/*.yaml "
                "complete version-directory enumeration (never treating a single latest directory as full) "
                "from one pinned Git commit, with raw YAML preserved and installer/architecture/locale/condition observations"
            ),
            "gaps": [
                "Withdrawn or deleted versions from historic commits were not collected.",
                "Records are metadata-only; installers, scripts, and external artifacts were not downloaded or executed.",
                "Architecture, scope, installerType, and dependency declarations remain uninterpreted metadata; no target variant is selected or resolved.",
                "Executable installers and setup programs are not portable consumer material.",
                "Platform, MinimumOSVersion, UnsupportedOSArchitectures, Markets, ElevationRequirement, and locale conditions are observed as declared metadata without host-OS execution or resolution.",
                "Raw YAML manifests are preserved in raw-manifests.jsonl and detailed version/condition/platform-gap observations are recorded in observations.json.",
            ],
            "errors": errors,
        }

        records_bytes = b"".join(catalog.canonical_json_bytes(x) + b"\n" for x in records)
        ingest_source: dict[str, object] = {
            "id": source_id,
            "provider": "winget",
            "registry": registry,
            "snapshot": {
                "transport": "git",
                "commit": reader.commit,
                "url": url,
                "subdir": "manifests",
                "adapterVersion": "cx-winget-collector/1",
            },
            "coverage": coverage,
            "files": ["records.jsonl"],
        }
        ingest: dict[str, object] = {
            "format": catalog.INGEST_FORMAT,
            "schema": 1,
            "compression": "gzip",
            "sources": [ingest_source],
        }
        if len(records_bytes) > catalog.DEFAULT_BOUNDS["maxInputFileBytes"]:
            ingest["bounds"] = {"maxInputFileBytes": len(records_bytes)}
        schemas.validate(schemas.ingest, ingest, "collector ingest")

        payload = {
            "records.jsonl": records_bytes,
            "history.jsonl": b"",
            "ingest.json": catalog.pretty_json_bytes(ingest),
            "raw-manifests.jsonl": observation_bundle["rawManifestsBytes"],
            "observations.json": observation_bundle["observationsBytes"],
        }
        counts = {
            "packageDirectories": len(package_dirs),
            "versionDirectories": len(valid_vdirs),
            "observedPackageDirectories": observation_bundle["observedPackageDirectories"],
            "observedVersionDirectories": observation_bundle["observedVersionDirectories"],
            "uncollectedVersionDirectories": observation_bundle["uncollectedVersionDirectories"],
            "packagesWithMultipleVersions": observation_bundle["packagesWithMultipleVersions"],
            "packagesWithLatestNamedDirectory": observation_bundle["packagesWithLatestNamedDirectory"],
            "unexpectedTreeEntries": len(unexpected),
            "records": len(records),
            "packages": unique_packages,
            "singletonManifests": role_totals["singletonManifests"],
            "multiFilePackages": sum(1 for r in records if r["winget"]["manifestLayout"] == "multi-file"),
            "versionManifests": role_totals["versionManifests"],
            "installerManifests": role_totals["installerManifests"],
            "defaultLocaleManifests": role_totals["defaultLocaleManifests"],
            "localeManifests": role_totals["localeManifests"],
            "installerEntries": sum(len(r["winget"]["installers"]) for r in records),
            "observedInstallers": observation_bundle["observedInstallers"],
            "installersExecuted": 0,
            "yamlBlobsRead": len(inputs),
            "rawYamlManifests": observation_bundle["rawYamlManifests"],
            "rawYamlBytes": observation_bundle["rawYamlBytes"],
            "withdrawnHistoricCommitsCollected": 0,
            "failures": len(failures),
            "readBlobBytes": reader.total,
        }
        report = {
            "format": "cx-winget-collection/1",
            "schema": 1,
            "revision": reader.commit,
            "rootTree": reader.tree,
            "url": url,
            "registry": registry,
            "bounds": effective_bounds,
            "coverage": coverage,
            "counts": counts,
            "observations": {
                "summary": observation_bundle["summary"],
                "platformGaps": observation_bundle["platformGaps"],
                "artifacts": {
                    "observationsFile": "observations.json",
                    "rawManifestsFile": "raw-manifests.jsonl",
                },
            },
            "failures": failures,
            "inputs": sorted(inputs, key=lambda x: x["path"]),
            "files": {
                key: {"sha256": hashlib.sha256(value).hexdigest(), "bytes": len(value)}
                for key, value in payload.items()
            },
        }
        report["collectionId"] = hashlib.sha256(catalog.canonical_json_bytes(report)).hexdigest()
        payload["collection.json"] = catalog.pretty_json_bytes(report)
        if sum(len(value) for value in payload.values()) > effective_bounds["maxOutputBytes"]:
            fail("bounds", "collection output byte budget exceeded")
    finally:
        reader.close()

    output_path = Path(output).absolute()
    output_path.parent.mkdir(parents=True, exist_ok=True)
    catalog.ensure_not_link(output_path, "collection output")
    if output_path.exists():
        if not output_path.is_dir() or {p.name for p in output_path.iterdir()} != set(payload):
            fail("immutable", "existing output is not this collection")
        if any(catalog.read_regular_file_bounded(output_path / k, len(v), k) != v for k, v in payload.items()):
            fail("immutable", "existing output is a different collection")
        changed = False
    else:
        staging = Path(tempfile.mkdtemp(prefix="." + output_path.name + ".staging-", dir=output_path.parent))
        try:
            for key, raw in payload.items():
                catalog._write_file_durable(staging / key, raw)
            catalog._rename_snapshot_exclusive(staging, output_path)
            catalog._fsync_dir_best_effort(output_path.parent)
        except OSError as exc:
            fail("publication", str(exc))
        finally:
            if staging.exists():
                catalog.ensure_not_link(staging, "private staging directory")
                if staging.resolve().parent != output_path.parent.resolve():
                    fail("path", "staging cleanup escaped its intended parent")
                shutil.rmtree(staging)
        changed = True

    return {
        "format": "cx-winget-collect-result/1",
        "ok": True,
        "changed": changed,
        "collectionId": report["collectionId"],
        "out": str(output_path),
        "counts": report["counts"],
        "coverage": coverage,
        "collectionSha256": hashlib.sha256(payload["collection.json"]).hexdigest(),
    }


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--repo", required=True, type=Path)
    parser.add_argument("--revision", required=True, help="full immutable 40-hex commit ID")
    parser.add_argument("--url", default="https://github.com/microsoft/winget-pkgs", help="explicit logical HTTPS repository identity")
    parser.add_argument("--out", required=True, type=Path)
    parser.add_argument("--registry", default="winget")
    parser.add_argument("--git", default="git")
    parser.add_argument("--require-complete-current", action="store_true")
    for key, value in DEFAULTS.items():
        parser.add_argument(
            "--" + re.sub(r"([A-Z])", lambda m: "-" + m[0].lower(), key),
            type=int,
            default=value,
            dest=key,
        )
    args = parser.parse_args(argv)
    try:
        result = collect(
            args.repo,
            args.revision,
            args.out,
            git=args.git,
            url=args.url,
            registry=args.registry,
            require_complete_current=args.require_complete_current,
            bounds={key: getattr(args, key) for key in DEFAULTS},
        )
        print(json.dumps(result, ensure_ascii=True, indent=2))
        return 0
    except (Error, OSError, UnicodeError) as exc:
        print(
            json.dumps(
                {
                    "format": "cx-winget-collect-error/1",
                    "ok": False,
                    "error": {"code": getattr(exc, "code", "io"), "message": str(exc)},
                },
                ensure_ascii=True,
            )
        )
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
