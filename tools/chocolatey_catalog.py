#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Offline bulk metadata collector for prepared local Chocolatey/NuGet feed export pages.

Reads a declared local export manifest listing local JSON or Atom/OData XML feed pages,
original source URLs, declared totals/continuation/coverage metadata, and optional raw
.nuspec documents. Emits deterministic metadata-only cx-package/1 records, a version
summary file, a cx-upstream-ingest/1 manifest, and a collection report using atomic
staging and exclusive snapshot publication. Never performs network requests and never
downloads, extracts, or executes .nupkg archives, installers, or PowerShell scripts.
"""
from __future__ import annotations

import argparse
import base64
from copy import deepcopy
import hashlib
import json
from pathlib import Path
import re
import shutil
import sys
import tempfile
from typing import Any
from urllib.parse import urlsplit
import xml.parsers.expat as expat

sys.path.insert(0, str(Path(__file__).resolve().parent))
import upstream_catalog as catalog

Error = catalog.CatalogError

MANIFEST_FORMAT = "cx-chocolatey-export-manifest/1"
COLLECTION_FORMAT = "cx-chocolatey-collection/1"
RESULT_FORMAT = "cx-chocolatey-collect-result/1"
ERROR_FORMAT = "cx-chocolatey-collect-error/1"
ADAPTER_VERSION = "cx-chocolatey-collector/1"

COMPONENT_RE = re.compile(r"^[A-Za-z0-9][A-Za-z0-9._+-]{0,253}[A-Za-z0-9]?$")
REGISTRY_RE = re.compile(r"^[a-z0-9][a-z0-9._-]{0,63}$")
HEX64_RE = re.compile(r"^[a-f0-9]{64}$")
HEX_HASH_LENGTHS = {"sha256": 64, "sha384": 96, "sha512": 128}
DEPENDENCY_ROLES = {
    "target",
    "host",
    "build",
    "dev",
    "test",
    "runtime",
    "optional",
    "constraint",
    "platform",
}
ALLOWED_SCOPES = {"current", "history", "current-and-history", "subset"}

DEFAULTS = {
    "maxManifestBytes": 16 * 1024 * 1024,
    "maxPageBytes": 32 * 1024 * 1024,
    "maxNuspecBytes": 4 * 1024 * 1024,
    "maxTotalInputBytes": 256 * 1024 * 1024,
    "maxOutputBytes": 256 * 1024 * 1024,
    "maxRecordBytes": 1024 * 1024,
    "maxPages": 10000,
    "maxRecords": 500000,
    "maxPackages": 200000,
    "maxXmlNodes": 500000,
    "maxDepth": 64,
}


def fail(code: str, message: str) -> None:
    raise Error(code, message)


def _is_nonneg_int(value: Any) -> bool:
    return isinstance(value, int) and not isinstance(value, bool) and value >= 0


def _require_nonempty_str(value: Any, label: str, *, max_len: int = 4096) -> str:
    if not isinstance(value, str) or not value or len(value) > max_len:
        fail("metadata", f"{label}: expected non-empty string within {max_len} chars")
    if any(ord(ch) < 32 or ord(ch) == 127 for ch in value):
        fail("metadata", f"{label}: control characters are forbidden")
    return value


def _validate_component(value: Any, label: str) -> str:
    if (
        not isinstance(value, str)
        or not value
        or len(value) > 255
        or value.startswith(".")
        or value.endswith(".")
        or not COMPONENT_RE.fullmatch(value)
    ):
        fail("metadata", f"{label}: invalid Chocolatey package id or version component")
    return value


def _validate_registry(value: Any) -> str:
    if not isinstance(value, str) or not REGISTRY_RE.fullmatch(value):
        fail("arguments", f"invalid registry identifier: {value!r}")
    return value


def _validate_https_url(value: Any, label: str, *, allow_query: bool = False) -> str:
    if not isinstance(value, str) or not value or len(value) > 2048:
        fail("arguments", f"{label}: invalid HTTPS URL")
    if any(ord(ch) <= 32 or ord(ch) == 127 or ch in ("\\", "#") for ch in value):
        fail("arguments", f"{label}: forbidden whitespace or control character in URL")
    try:
        parsed = urlsplit(value)
        _ = parsed.port
    except ValueError as exc:
        fail("arguments", f"{label}: malformed URL ({exc})")
    if parsed.scheme != "https" or not parsed.hostname or parsed.username or parsed.password:
        fail("arguments", f"{label}: URL must be credential-free HTTPS")
    if parsed.fragment or (not allow_query and parsed.query):
        fail("arguments", f"{label}: URL contains disallowed query or fragment")
    return value


def _sanitize_display_text(value: Any) -> str:
    if value is None:
        return ""
    if not isinstance(value, str):
        fail("metadata", "expected string text field")
    cleaned = "".join(" " if ord(ch) < 32 or ord(ch) == 127 else ch for ch in value)
    return " ".join(cleaned.split())


def _parse_json_bounded(raw: bytes, label: str, max_depth: int) -> Any:
    doc = catalog.parse_json_bytes(raw, label)
    pending: list[tuple[Any, int]] = [(doc, 0)]
    while pending:
        node, depth = pending.pop()
        if depth > max_depth:
            fail("bounds", f"{label}: JSON nesting depth exceeds {max_depth}")
        if isinstance(node, dict):
            pending.extend((v, depth + 1) for v in node.values())
        elif isinstance(node, list):
            pending.extend((v, depth + 1) for v in node)
    return doc


def _local_xml_name(name: str) -> str:
    if "}" in name:
        name = name.rsplit("}", 1)[1]
    if ":" in name:
        name = name.rsplit(":", 1)[1]
    return name


class _XmlNode:
    """Lightweight bounded XML node tree produced from safe stdlib expat parsing."""

    __slots__ = ("name", "attrs", "children", "_chunks")

    def __init__(self, name: str, attrs: dict[str, str]):
        self.name = name
        self.attrs = attrs
        self.children: list[_XmlNode] = []
        self._chunks: list[str] = []

    @property
    def text(self) -> str:
        return "".join(self._chunks).strip()

    def child(self, name: str) -> _XmlNode | None:
        for item in self.children:
            if item.name == name:
                return item
        return None

    def child_text(self, name: str) -> str:
        item = self.child(name)
        return item.text if item is not None else ""

    def attr(self, name: str) -> str:
        return self.attrs.get(name, "")


def _parse_xml_safe(raw: bytes, label: str, *, max_nodes: int, max_depth: int) -> _XmlNode:
    """Parse XML using stdlib expat with DTD, entity expansion, and external refs disabled."""
    if b"\x00" in raw:
        fail("malformed", f"{label}: unexpected NUL byte in XML")
    try:
        text = raw.decode("utf-8", errors="strict")
    except UnicodeDecodeError as exc:
        fail("malformed", f"{label}: invalid UTF-8 in XML ({exc})")
    if text.startswith("\ufeff"):
        text = text[1:]
    if not text.strip():
        fail("malformed", f"{label}: empty XML document")

    parser = expat.ParserCreate("utf-8", "}")
    root: _XmlNode | None = None
    stack: list[_XmlNode] = []
    node_count = 0

    def _reject_dtd(*_args: Any) -> None:
        fail("malformed", f"{label}: DOCTYPE and DTD declarations are forbidden")

    def _reject_entity(*_args: Any) -> None:
        fail("malformed", f"{label}: custom or external XML entities are forbidden")

    def _reject_ext_ref(*_args: Any) -> int:
        fail("malformed", f"{label}: external entity references are forbidden")

    def _start_element(raw_name: str, raw_attrs: dict[str, str]) -> None:
        nonlocal root, node_count
        node_count += 1
        if node_count > max_nodes:
            fail("bounds", f"{label}: XML node count exceeds {max_nodes}")
        if len(stack) >= max_depth:
            fail("bounds", f"{label}: XML element depth exceeds {max_depth}")
        if len(raw_attrs) > 64:
            fail("bounds", f"{label}: XML attribute count exceeds 64")
        attrs: dict[str, str] = {}
        for k, v in raw_attrs.items():
            local_k = _local_xml_name(k)
            if local_k in attrs:
                fail("malformed", f"{label}: duplicate XML attribute {local_k!r}")
            attrs[local_k] = v
        node = _XmlNode(_local_xml_name(raw_name), attrs)
        if stack:
            stack[-1].children.append(node)
        else:
            root = node
        stack.append(node)

    def _end_element(_raw_name: str) -> None:
        if stack:
            stack.pop()

    def _char_data(data: str) -> None:
        if stack:
            stack[-1]._chunks.append(data)

    parser.StartDoctypeDeclHandler = _reject_dtd
    parser.EntityDeclHandler = _reject_entity
    parser.UnparsedEntityDeclHandler = _reject_entity
    parser.NotationDeclHandler = _reject_dtd
    parser.ExternalEntityRefHandler = _reject_ext_ref
    parser.StartElementHandler = _start_element
    parser.EndElementHandler = _end_element
    parser.CharacterDataHandler = _char_data

    try:
        parser.Parse(text.encode("utf-8"), True)
    except Error:
        raise
    except expat.ExpatError as exc:
        fail("malformed", f"{label}: invalid XML ({exc})")

    if root is None or stack:
        fail("malformed", f"{label}: incomplete or empty XML root element")
    return root


def _xml_to_dict(node: _XmlNode) -> dict[str, Any]:
    out: dict[str, Any] = {"tag": node.name}
    if node.attrs:
        out["attributes"] = dict(sorted(node.attrs.items()))
    if node.text:
        out["text"] = node.text
    if node.children:
        out["children"] = [_xml_to_dict(c) for c in node.children]
    return out


def _pick_first(obj: dict[str, Any], keys: tuple[str, ...]) -> Any:
    for key in keys:
        if key in obj:
            return obj[key]
    return None


def _parse_bool_flag(value: Any, label: str, *, default: bool | None = None) -> bool | None:
    if value is None:
        return default
    if isinstance(value, bool):
        return value
    if isinstance(value, str):
        low = value.strip().lower()
        if low == "true":
            return True
        if low == "false":
            return False
    fail("metadata", f"{label}: expected boolean or boolean string")


def _parse_pipe_dependencies(spec: str, label: str) -> list[dict[str, Any]]:
    deps: list[dict[str, Any]] = []
    for raw_edge in spec.split("|"):
        edge = raw_edge.strip()
        if not edge:
            continue
        parts = edge.split(":", 2)
        dep_id = _validate_component(parts[0].strip(), f"{label} dependency id")
        row: dict[str, Any] = {"name": dep_id, "role": "runtime"}
        if len(parts) >= 2 and parts[1].strip():
            row["version"] = _require_nonempty_str(parts[1].strip(), f"{label} dependency version")
        if len(parts) >= 3 and parts[2].strip():
            fw = _require_nonempty_str(parts[2].strip(), f"{label} dependency framework")
            row["framework"] = fw
            row["condition"] = fw
        deps.append(row)
    return deps


def _normalize_dependencies(raw_deps: Any, label: str) -> list[dict[str, Any]]:
    if raw_deps is None:
        return []
    if isinstance(raw_deps, str):
        return _parse_pipe_dependencies(raw_deps, label)
    if isinstance(raw_deps, dict):
        if "groups" in raw_deps:
            raw_deps = raw_deps["groups"]
        elif "dependencies" in raw_deps:
            raw_deps = raw_deps["dependencies"]
        else:
            fail("metadata", f"{label}: unrecognized dependency object")
    if not isinstance(raw_deps, list):
        fail("metadata", f"{label}: dependencies must be an array, string, or null")

    out: list[dict[str, Any]] = []
    for idx, entry in enumerate(raw_deps):
        item_label = f"{label}[{idx}]"
        if isinstance(entry, str):
            trimmed = entry.strip()
            if not trimmed:
                fail("metadata", f"{item_label}: empty dependency string")
            if ":" in trimmed:
                out.extend(_parse_pipe_dependencies(trimmed, item_label))
            else:
                parts = trimmed.split(None, 1)
                dep_id = _validate_component(parts[0], f"{item_label} id")
                row: dict[str, Any] = {"name": dep_id, "role": "runtime"}
                if len(parts) == 2:
                    row["version"] = _require_nonempty_str(parts[1].strip(), f"{item_label} version")
                out.append(row)
            continue

        if not isinstance(entry, dict):
            fail("metadata", f"{item_label}: dependency entry must be object or string")

        # Support NuGet dependency group objects containing nested dependencies.
        if "dependencies" in entry and _pick_first(entry, ("id", "name", "packageId")) is None:
            fw_raw = _pick_first(entry, ("targetFramework", "framework"))
            fw = _require_nonempty_str(fw_raw, f"{item_label}.targetFramework") if fw_raw else None
            nested = _normalize_dependencies(entry["dependencies"], f"{item_label}.dependencies")
            for dep in nested:
                if fw and "framework" not in dep:
                    dep["framework"] = fw
                    dep["condition"] = fw
                out.append(dep)
            continue

        dep_name = _pick_first(entry, ("id", "name", "packageId", "Id"))
        dep_id = _validate_component(dep_name, f"{item_label}.id")
        role_raw = entry.get("role", "runtime")
        if not isinstance(role_raw, str) or role_raw not in DEPENDENCY_ROLES:
            fail("metadata", f"{item_label}.role: unsupported dependency role {role_raw!r}")
        row = {"name": dep_id, "role": role_raw}

        ver = _pick_first(entry, ("version", "range", "versionRange", "constraint", "Version"))
        if ver is not None and ver != "":
            if not isinstance(ver, (str, dict)):
                fail("metadata", f"{item_label}.version: must be string or object")
            row["version"] = deepcopy(ver)

        fw_raw = _pick_first(entry, ("targetFramework", "framework", "Framework"))
        if fw_raw is not None and fw_raw != "":
            fw_text = _require_nonempty_str(fw_raw, f"{item_label}.framework")
            row["framework"] = fw_text
            row.setdefault("condition", fw_text)

        cond_raw = entry.get("condition")
        if cond_raw is not None and cond_raw != "":
            row["condition"] = _require_nonempty_str(cond_raw, f"{item_label}.condition")

        out.append(row)
    return out


def _normalize_hash_integrity(
    *,
    integrity: Any = None,
    algorithm: Any = None,
    package_hash: Any = None,
    hex_hashes: dict[str, Any] | None = None,
) -> tuple[str | None, dict[str, str], str | None]:
    """Validate and normalize checksum fields without mutating raw input."""
    normalized_hex: dict[str, str] = {}
    warnings: list[str] = []

    if hex_hashes:
        for alg, expected_len in HEX_HASH_LENGTHS.items():
            val = hex_hashes.get(alg)
            if val is None or val == "":
                continue
            if not isinstance(val, str):
                warnings.append(f"non-string {alg} checksum")
                continue
            low = val.strip().lower()
            if len(low) != expected_len or any(c not in "0123456789abcdef" for c in low):
                warnings.append(f"invalid {alg} hex checksum")
                continue
            normalized_hex[alg] = low

    resolved_integrity: str | None = None
    if isinstance(integrity, str) and integrity.strip():
        text = integrity.strip()
        if ":" in text:
            alg, rest = text.split(":", 1)
            alg_low = alg.strip().lower()
            rest_low = rest.strip().lower()
            if alg_low in HEX_HASH_LENGTHS and len(rest_low) == HEX_HASH_LENGTHS[alg_low] and all(
                c in "0123456789abcdef" for c in rest_low
            ):
                resolved_integrity = f"{alg_low}:{rest_low}"
                normalized_hex.setdefault(alg_low, rest_low)
            else:
                warnings.append("unrecognized or malformed package integrity string")
        else:
            warnings.append("package integrity string missing algorithm prefix")

    if resolved_integrity is None and package_hash not in (None, "") and algorithm not in (None, ""):
        if not isinstance(algorithm, str) or not isinstance(package_hash, str):
            warnings.append("invalid PackageHash or PackageHashAlgorithm type")
        else:
            alg_low = algorithm.strip().lower()
            if alg_low not in HEX_HASH_LENGTHS:
                warnings.append(f"unsupported Chocolatey hash algorithm {algorithm!r}")
            else:
                raw_hash = package_hash.strip()
                expected_hex_len = HEX_HASH_LENGTHS[alg_low]
                if len(raw_hash) == expected_hex_len and all(
                    c in "0123456789abcdefABCDEF" for c in raw_hash
                ):
                    hex_val = raw_hash.lower()
                    resolved_integrity = f"{alg_low}:{hex_val}"
                    normalized_hex.setdefault(alg_low, hex_val)
                else:
                    try:
                        decoded = base64.b64decode(raw_hash.encode("ascii"), validate=True)
                    except (ValueError, UnicodeEncodeError):
                        decoded = b""
                    if len(decoded) * 2 != expected_hex_len:
                        warnings.append("invalid Chocolatey base64 package checksum")
                    else:
                        hex_val = decoded.hex()
                        resolved_integrity = f"{alg_low}:{hex_val}"
                        normalized_hex.setdefault(alg_low, hex_val)

    if resolved_integrity is None:
        for alg in ("sha512", "sha384", "sha256"):
            if alg in normalized_hex:
                resolved_integrity = f"{alg}:{normalized_hex[alg]}"
                break

    warning_text = "; ".join(warnings) if warnings else None
    return resolved_integrity, normalized_hex, warning_text


def _normalize_download(raw_item: dict[str, Any], label: str) -> tuple[dict[str, Any] | None, str | None]:
    raw_dl = _pick_first(raw_item, ("download", "Download"))
    warnings: list[str] = []

    if raw_dl is not None and not isinstance(raw_dl, (str, dict)):
        fail("metadata", f"{label}.download: must be object, URL string, or null")

    dl_dict: dict[str, Any] = dict(raw_dl) if isinstance(raw_dl, dict) else {}
    url_candidate = (
        raw_dl
        if isinstance(raw_dl, str)
        else _pick_first(dl_dict, ("url", "packageContent", "contentUrl", "nupkgUrl", "src"))
    )
    if url_candidate is None:
        url_candidate = _pick_first(
            raw_item, ("downloadUrl", "packageContent", "contentUrl", "nupkgUrl", "url")
        )

    url_valid_https = False
    url_value: str | None = None
    if url_candidate is not None and url_candidate != "":
        if not isinstance(url_candidate, str):
            fail("metadata", f"{label}.download.url: must be a string")
        url_value = url_candidate.strip()
        try:
            _validate_https_url(url_value, f"{label}.download.url", allow_query=True)
            url_valid_https = True
        except Error as exc:
            warnings.append(exc.message)

    alg = _pick_first(dl_dict, ("packageHashAlgorithm", "algorithm", "hashAlgorithm"))
    if alg is None:
        alg = _pick_first(raw_item, ("packageHashAlgorithm", "PackageHashAlgorithm"))
    pkg_hash = _pick_first(dl_dict, ("packageHash", "hash"))
    if pkg_hash is None:
        pkg_hash = _pick_first(raw_item, ("packageHash", "PackageHash"))
    integrity = _pick_first(dl_dict, ("packageIntegrity", "integrity"))
    if integrity is None:
        integrity = _pick_first(raw_item, ("packageIntegrity", "integrity"))
    hex_hashes = {
        k: _pick_first(dl_dict, (k,)) or _pick_first(raw_item, (k,))
        for k in HEX_HASH_LENGTHS
    }
    resolved_integrity, norm_hex, hash_warning = _normalize_hash_integrity(
        integrity=integrity,
        algorithm=alg,
        package_hash=pkg_hash,
        hex_hashes=hex_hashes,
    )
    if hash_warning:
        warnings.append(hash_warning)

    size_val = _pick_first(dl_dict, ("size", "bytes", "packageSize"))
    if size_val is None:
        size_val = _pick_first(raw_item, ("packageSize", "PackageSize"))
    if size_val is not None:
        if isinstance(size_val, str) and size_val.isdigit():
            size_val = int(size_val)
        elif not _is_nonneg_int(size_val):
            warnings.append("non-integer packageSize")
            size_val = None

    filename = _pick_first(dl_dict, ("filename", "fileName"))
    if filename is not None and not isinstance(filename, str):
        fail("metadata", f"{label}.download.filename: must be a string")

    if (
        url_value is None
        and resolved_integrity is None
        and not norm_hex
        and size_val is None
        and filename is None
        and not dl_dict
    ):
        return None, None

    out: dict[str, Any] = {
        "urlValidHttps": url_valid_https,
        "downloaded": False,
    }
    if url_value is not None:
        out["url"] = url_value
    if resolved_integrity is not None:
        out["integrity"] = resolved_integrity
    for alg_name, hex_val in sorted(norm_hex.items()):
        out[alg_name] = hex_val
    if size_val is not None:
        out["size"] = size_val
    if filename is not None:
        out["filename"] = filename
    if alg is not None:
        out["packageHashAlgorithm"] = str(alg)
    if pkg_hash is not None:
        out["packageHash"] = str(pkg_hash)
    if dl_dict:
        out["raw"] = deepcopy(dl_dict)

    return out, ("; ".join(warnings) if warnings else None)


def _normalize_material(raw_item: dict[str, Any], label: str) -> dict[str, Any] | None:
    raw_mat = _pick_first(raw_item, ("material", "Material"))
    if raw_mat is None:
        return None
    if not isinstance(raw_mat, (dict, list, str)):
        fail("metadata", f"{label}.material: must be object, array, string, or null")

    if isinstance(raw_mat, dict):
        out: dict[str, Any] = {
            "raw": deepcopy(raw_mat),
            "inspected": False,
            "executed": False,
            "consumerReadiness": "metadata-only",
        }
        kind = _pick_first(raw_mat, ("kind", "type", "payloadKind", "installerType"))
        if kind is not None:
            out["kind"] = _require_nonempty_str(str(kind), f"{label}.material.kind")
        for list_key in ("architectures", "platforms", "scripts", "installers", "files", "embeddedFiles"):
            if list_key in raw_mat and raw_mat[list_key] is not None:
                val = raw_mat[list_key]
                if not isinstance(val, list):
                    fail("metadata", f"{label}.material.{list_key}: must be an array")
                out[list_key] = deepcopy(val)
        for bool_key in ("hasInstallScript", "hasUninstallScript", "portable", "embeddedOnly"):
            if bool_key in raw_mat and raw_mat[bool_key] is not None:
                out[bool_key] = bool(_parse_bool_flag(raw_mat[bool_key], f"{label}.material.{bool_key}"))
        return out

    return {
        "raw": deepcopy(raw_mat),
        "inspected": False,
        "executed": False,
        "consumerReadiness": "metadata-only",
    }


def _parse_nuspec_document(
    raw: bytes,
    rel_path: str,
    source_url: str | None,
    bounds: dict[str, int],
) -> dict[str, Any]:
    root = _parse_xml_safe(
        raw,
        rel_path,
        max_nodes=bounds["maxXmlNodes"],
        max_depth=bounds["maxDepth"],
    )
    if root.name != "package":
        fail("metadata", f"{rel_path}: expected root <package> element in .nuspec")
    meta = root.child("metadata")
    if meta is None:
        fail("metadata", f"{rel_path}: missing <metadata> element in .nuspec")

    pkg_id = _validate_component(meta.child_text("id"), f"{rel_path} <id>")
    pkg_ver = _validate_component(meta.child_text("version"), f"{rel_path} <version>")

    deps: list[dict[str, Any]] = []
    deps_node = meta.child("dependencies")
    if deps_node is not None:
        for child in deps_node.children:
            if child.name == "dependency":
                dep_id = _validate_component(child.attr("id"), f"{rel_path} dependency/@id")
                row: dict[str, Any] = {"name": dep_id, "role": "runtime"}
                ver = child.attr("version")
                if ver:
                    row["version"] = _require_nonempty_str(ver, f"{rel_path} dependency/@version")
                deps.append(row)
            elif child.name == "group":
                fw = child.attr("targetFramework")
                for sub in child.children:
                    if sub.name == "dependency":
                        dep_id = _validate_component(sub.attr("id"), f"{rel_path} group/dependency/@id")
                        row = {"name": dep_id, "role": "runtime"}
                        ver = sub.attr("version")
                        if ver:
                            row["version"] = _require_nonempty_str(ver, f"{rel_path} group/dependency/@version")
                        if fw:
                            row["framework"] = _require_nonempty_str(fw, f"{rel_path} group/@targetFramework")
                            row["condition"] = row["framework"]
                        deps.append(row)

    try:
        raw_text = raw.decode("utf-8", errors="strict")
    except UnicodeDecodeError as exc:
        fail("malformed", f"{rel_path}: invalid UTF-8 in .nuspec ({exc})")

    parsed_fields = {
        "id": pkg_id,
        "version": pkg_ver,
        "title": meta.child_text("title"),
        "authors": meta.child_text("authors"),
        "owners": meta.child_text("owners"),
        "description": meta.child_text("description"),
        "summary": meta.child_text("summary"),
        "license": meta.child_text("license") or meta.child_text("licenseUrl"),
        "licenseUrl": meta.child_text("licenseUrl"),
        "projectUrl": meta.child_text("projectUrl"),
        "tags": meta.child_text("tags"),
        "releaseNotes": meta.child_text("releaseNotes"),
        "dependencies": deps,
    }
    out: dict[str, Any] = {
        "path": rel_path,
        "sha256": catalog.sha256_bytes(raw),
        "bytes": len(raw),
        "parsed": parsed_fields,
        "rawXml": raw_text,
    }
    if source_url is not None:
        out["sourceUrl"] = source_url
    return out


def _atom_entry_to_raw_item(entry: _XmlNode, label: str) -> dict[str, Any]:
    props = entry.child("properties")
    if props is None:
        fail("metadata", f"{label}: Atom <entry> missing <properties>")

    raw_props: dict[str, Any] = {}
    for child in props.children:
        raw_props[child.name] = child.text

    pkg_id = raw_props.get("Id") or entry.child_text("title")
    version = raw_props.get("Version") or raw_props.get("NormalizedVersion") or ""
    content = entry.child("content")
    content_src = content.attr("src") if content is not None else ""
    entry_id_url = entry.child_text("id")

    item: dict[str, Any] = {
        "id": pkg_id,
        "version": version,
        "description": raw_props.get("Description") or entry.child_text("summary"),
        "dependencies": raw_props.get("Dependencies", ""),
        "listed": raw_props.get("Listed") if "Listed" in raw_props else raw_props.get("IsListed"),
        "download": {
            "url": content_src or None,
            "packageHash": raw_props.get("PackageHash"),
            "packageHashAlgorithm": raw_props.get("PackageHashAlgorithm"),
            "size": raw_props.get("PackageSize"),
        },
        "material": None,
        "title": raw_props.get("Title") or entry.child_text("title"),
        "authors": raw_props.get("Authors") or None,
        "owners": raw_props.get("Owners") or None,
        "licenseUrl": raw_props.get("LicenseUrl") or None,
        "projectUrl": raw_props.get("ProjectUrl") or None,
        "projectSourceUrl": raw_props.get("ProjectSourceUrl") or None,
        "packageSourceUrl": raw_props.get("PackageSourceUrl") or None,
        "docsUrl": raw_props.get("DocsUrl") or None,
        "bugTrackerUrl": raw_props.get("BugTrackerUrl") or None,
        "tags": raw_props.get("Tags") or None,
        "summary": raw_props.get("Summary") or entry.child_text("summary"),
        "releaseNotes": raw_props.get("ReleaseNotes") or None,
        "copyright": raw_props.get("Copyright") or None,
        "isLatestVersion": raw_props.get("IsLatestVersion"),
        "isAbsoluteLatestVersion": raw_props.get("IsAbsoluteLatestVersion"),
        "isPrerelease": raw_props.get("IsPrerelease"),
        "published": raw_props.get("Published") or None,
        "created": raw_props.get("Created") or None,
        "lastUpdated": raw_props.get("LastUpdated") or None,
        "downloadCount": raw_props.get("DownloadCount") or None,
        "versionDownloadCount": raw_props.get("VersionDownloadCount") or None,
        "entryUrl": entry_id_url or None,
        "atomProperties": raw_props,
    }
    return {k: v for k, v in item.items() if v is not None and v != ""}


def _parse_json_page(
    raw: bytes,
    rel_path: str,
    bounds: dict[str, int],
) -> tuple[list[dict[str, Any]], dict[str, Any]]:
    doc = _parse_json_bounded(raw, rel_path, bounds["maxDepth"])
    meta: dict[str, Any] = {"nextUrl": None, "nextToken": None, "truncated": False, "declaredCount": None}

    if isinstance(doc, list):
        items = doc
    elif isinstance(doc, dict):
        items = None
        if isinstance(doc.get("d"), dict) and isinstance(doc["d"].get("results"), list):
            items = doc["d"]["results"]
            d_obj = doc["d"]
            if isinstance(d_obj.get("__next"), str):
                meta["nextUrl"] = d_obj["__next"]
            if "__count" in d_obj:
                cnt = d_obj["__count"]
                meta["declaredCount"] = int(cnt) if isinstance(cnt, str) and cnt.isdigit() else cnt
        else:
            list_keys = [k for k in ("items", "packages", "data", "results") if k in doc]
            if len(list_keys) != 1 or not isinstance(doc[list_keys[0]], list):
                fail("malformed", f"{rel_path}: JSON page object must contain exactly one items/packages/data/results array")
            items = doc[list_keys[0]]

        next_url = _pick_first(doc, ("nextUrl", "nextPageUrl", "@odata.nextLink", "next"))
        if next_url is not None:
            if not isinstance(next_url, str):
                fail("metadata", f"{rel_path}: nextUrl must be a string or null")
            if next_url.strip():
                meta["nextUrl"] = next_url.strip()

        next_tok = _pick_first(doc, ("continuationToken", "nextToken", "skipToken"))
        if next_tok is not None:
            if not isinstance(next_tok, str):
                fail("metadata", f"{rel_path}: continuationToken must be a string or null")
            if next_tok.strip():
                meta["nextToken"] = next_tok.strip()

        if "truncated" in doc:
            meta["truncated"] = bool(_parse_bool_flag(doc["truncated"], f"{rel_path}.truncated", default=False))

        cnt = _pick_first(doc, ("declaredCount", "expectedCount", "@odata.count", "count"))
        if cnt is not None:
            if not _is_nonneg_int(cnt):
                fail("metadata", f"{rel_path}: page count must be a non-negative integer")
            meta["declaredCount"] = cnt
    else:
        fail("malformed", f"{rel_path}: expected JSON array or page object")

    for idx, item in enumerate(items):
        if not isinstance(item, dict):
            fail("malformed", f"{rel_path}[{idx}]: expected JSON object item")
    return items, meta


def _parse_atom_page(
    raw: bytes,
    rel_path: str,
    bounds: dict[str, int],
) -> tuple[list[dict[str, Any]], dict[str, Any]]:
    root = _parse_xml_safe(
        raw,
        rel_path,
        max_nodes=bounds["maxXmlNodes"],
        max_depth=bounds["maxDepth"],
    )
    if root.name != "feed":
        fail("malformed", f"{rel_path}: expected Atom <feed> root element")

    items: list[dict[str, Any]] = []
    next_url: str | None = None
    declared_count: int | None = None

    for child in root.children:
        if child.name == "link" and child.attr("rel") == "next":
            href = child.attr("href").strip()
            if href:
                next_url = href
        elif child.name == "count" and child.text:
            if not child.text.isdigit():
                fail("metadata", f"{rel_path}: invalid <count> value {child.text!r}")
            declared_count = int(child.text)
        elif child.name == "entry":
            items.append(_atom_entry_to_raw_item(child, f"{rel_path}[entry {len(items)}]"))

    return items, {
        "nextUrl": next_url,
        "nextToken": None,
        "truncated": False,
        "declaredCount": declared_count,
    }


def _normalize_item(
    raw_item: dict[str, Any],
    *,
    registry: str,
    export_id: str,
    page_meta: dict[str, Any],
    item_index: int,
    feed_url: str,
    nuspec_record: dict[str, Any] | None,
) -> tuple[dict[str, Any], str, dict[str, Any]]:
    label = f"{page_meta['path']}[{item_index}]"
    pkg_id = _validate_component(_pick_first(raw_item, ("id", "Id", "packageId")), f"{label}.id")
    version = _validate_component(
        _pick_first(raw_item, ("version", "Version", "normalizedVersion")),
        f"{label}.version",
    )
    canonical_id = pkg_id.lower()

    if nuspec_record is not None:
        nu_id = nuspec_record["parsed"]["id"].lower()
        nu_ver = nuspec_record["parsed"]["version"]
        if nu_id != canonical_id or nu_ver != version:
            fail(
                "conflict",
                f"{label}: attached .nuspec identity ({nuspec_record['parsed']['id']}@{nu_ver}) "
                f"disagrees with feed item ({pkg_id}@{version})",
            )

    raw_desc = _pick_first(raw_item, ("description", "Description", "summary"))
    if raw_desc is None and nuspec_record is not None:
        raw_desc = nuspec_record["parsed"].get("description") or nuspec_record["parsed"].get("summary")
    description = _sanitize_display_text(raw_desc) if raw_desc is not None else ""

    raw_deps = _pick_first(raw_item, ("dependencies", "Dependencies"))
    deps = _normalize_dependencies(raw_deps, f"{label}.dependencies")
    if not deps and nuspec_record is not None and nuspec_record["parsed"]["dependencies"]:
        deps = deepcopy(nuspec_record["parsed"]["dependencies"])

    # NuGet feeds expose Listed as the current visibility flag. Preserve withdrawal
    # explicitly as well: an unlisted version is withdrawn from ordinary discovery,
    # while an explicit yanked signal remains authoritative when present.
    listed_raw = _pick_first(raw_item, ("listed", "Listed", "isListed"))
    listed = _parse_bool_flag(listed_raw, f"{label}.listed", default=True)
    withdrawn_raw = _pick_first(raw_item, ("withdrawn", "Withdrawn", "isWithdrawn"))
    withdrawn = _parse_bool_flag(withdrawn_raw, f"{label}.withdrawn", default=(listed is False))
    yanked_raw = _pick_first(raw_item, ("yanked", "Yanked"))
    yanked = bool(_parse_bool_flag(yanked_raw, f"{label}.yanked", default=withdrawn))
    is_latest = _parse_bool_flag(
        _pick_first(raw_item, ("isLatestVersion", "IsLatestVersion", "latest")),
        f"{label}.isLatestVersion",
        default=None,
    )
    is_abs_latest = _parse_bool_flag(
        _pick_first(raw_item, ("isAbsoluteLatestVersion", "IsAbsoluteLatestVersion")),
        f"{label}.isAbsoluteLatestVersion",
        default=None,
    )
    is_prerelease = _parse_bool_flag(
        _pick_first(raw_item, ("isPrerelease", "IsPrerelease", "prerelease")),
        f"{label}.isPrerelease",
        default=("-" in version),
    )

    download, dl_warning = _normalize_download(raw_item, label)
    material = _normalize_material(raw_item, label)

    homepage = _pick_first(raw_item, ("projectUrl", "ProjectUrl", "homepage"))
    if homepage is None and nuspec_record is not None:
        homepage = nuspec_record["parsed"].get("projectUrl") or None
    homepage_text = _sanitize_display_text(homepage) if isinstance(homepage, str) and homepage.strip() else None

    license_val = _pick_first(raw_item, ("license", "licenseUrl", "LicenseUrl"))
    if license_val is None and nuspec_record is not None:
        license_val = nuspec_record["parsed"].get("license") or None
    if license_val is not None and not isinstance(license_val, str):
        fail("metadata", f"{label}.license: must be string or null")
    license_text = _sanitize_display_text(license_val) if isinstance(license_val, str) and license_val.strip() else None

    entry_url = _pick_first(raw_item, ("entryUrl", "catalogEntry", "@id"))
    if entry_url is not None and not isinstance(entry_url, str):
        fail("metadata", f"{label}.entryUrl: must be string")

    source_coords: dict[str, Any] = {
        "feedUrl": feed_url,
        "pageUrl": page_meta["sourceUrl"],
        "pagePath": page_meta["path"],
        "pageFormat": page_meta["format"],
        "pageIndex": page_meta["pageIndex"],
        "pageSha256": page_meta["sha256"],
        "itemIndex": item_index,
    }
    if entry_url:
        source_coords["entryUrl"] = entry_url

    choco_meta: dict[str, Any] = {
        "id": pkg_id,
        "canonicalId": canonical_id,
        "version": version,
        "format": "nupkg",
        "mode": "metadata-only",
        "listed": bool(listed),
        "withdrawn": bool(withdrawn),
        "isLatestVersion": is_latest,
        "isAbsoluteLatestVersion": is_abs_latest,
        "isPrerelease": bool(is_prerelease),
        "dependencies": deepcopy(deps),
        "download": download,
        "material": material,
        "sourceCoordinates": source_coords,
        "observedPageCoordinates": [source_coords],
        "rawRecord": deepcopy(raw_item),
        "executesInstaller": False,
        "scriptsInterpreted": False,
        "targetsEvaluated": False,
        "binaryPlatformCoverage": False,
        "consumerReadiness": "metadata-only",
    }
    for extra_key in ("published", "created", "lastUpdated", "downloadCount", "versionDownloadCount", "tags", "authors", "owners"):
        val = _pick_first(raw_item, (extra_key, extra_key[0].upper() + extra_key[1:]))
        if val is not None and val != "":
            choco_meta[extra_key] = deepcopy(val)
    if nuspec_record is not None:
        choco_meta["nuspec"] = deepcopy(nuspec_record)

    metadata_warnings: list[str] = []
    if listed is False:
        metadata_warnings.append("Package version is marked listed=false (unlisted) in the Chocolatey/NuGet feed export.")
    if withdrawn:
        metadata_warnings.append("Package version is marked withdrawn in the Chocolatey/NuGet feed export.")
    if dl_warning:
        metadata_warnings.append(dl_warning)

    row: dict[str, Any] = {
        "format": catalog.RECORD_FORMAT,
        "registry": registry,
        "provider": "choco",
        "name": pkg_id,
        "version": version,
        "locator": f"{registry}:{pkg_id}@{version}",
        "provenance": {
            "transport": "snapshot",
            "format": "chocolatey-export",
            "ref": export_id,
            "path": page_meta["path"],
        },
        "dependencies": deps,
        "source": None,
        "yanked": yanked,
        "dependenciesResolved": False,
        "revision": None,
        "releases": [],
        "recipeWarning": (
            "Collector reads prepared Chocolatey/NuGet feed metadata only; "
            "no .nupkg, installer, or PowerShell script was downloaded or executed."
        ),
        "choco": choco_meta,
    }
    if description:
        row["description"] = description
    if homepage_text:
        row["homepage"] = homepage_text
    if license_text is not None:
        row["license"] = license_text
    if metadata_warnings:
        row["metadataWarning"] = " ".join(metadata_warnings)

    # Canonical payload excluding page-location coordinates used to verify identical overlaps vs conflicts.
    conflict_fingerprint = {
        "name": pkg_id,
        "canonicalId": canonical_id,
        "version": version,
        "description": description,
        "homepage": homepage_text,
        "license": license_text,
        "dependencies": deps,
        "listed": bool(listed),
        "withdrawn": bool(withdrawn),
        "yanked": yanked,
        "download": download,
        "material": material,
        "rawRecord": raw_item,
        "nuspecSha256": nuspec_record["sha256"] if nuspec_record is not None else None,
    }
    return row, canonical_id, conflict_fingerprint


def collect(
    manifest_path: Path | str,
    output: Path | str,
    *,
    url: str | None = None,
    registry: str = "choco",
    bounds: dict[str, int] | None = None,
    require_complete: bool = False,
) -> dict[str, Any]:
    """Collect metadata-only cx-package/1 records from a prepared local Chocolatey export manifest."""
    if bounds and (set(bounds) - set(DEFAULTS)):
        fail("arguments", "unknown collector bound")
    effective_bounds = dict(DEFAULTS, **(bounds or {}))
    if any(not _is_nonneg_int(v) or v == 0 for v in effective_bounds.values()):
        fail("arguments", "bounds must be positive integers")
    if any(v > DEFAULTS[k] for k, v in effective_bounds.items()):
        fail("arguments", "collector caps may be lowered, not raised")

    registry = _validate_registry(registry)
    manifest_file = Path(manifest_path)
    catalog.ensure_not_link(manifest_file, "export manifest")
    manifest_root = manifest_file.parent
    catalog.ensure_not_link(manifest_root, "export manifest root")

    manifest_raw = catalog.read_regular_file_bounded(
        manifest_file, effective_bounds["maxManifestBytes"], "export manifest"
    )
    total_input_bytes = len(manifest_raw)
    if total_input_bytes > effective_bounds["maxTotalInputBytes"]:
        fail("bounds", "total input byte budget exceeded by manifest")

    manifest = _parse_json_bounded(manifest_raw, "export manifest", effective_bounds["maxDepth"])
    if not isinstance(manifest, dict):
        fail("malformed", "export manifest must be a JSON object")
    if manifest.get("format") != MANIFEST_FORMAT or manifest.get("schema") != 1:
        fail("malformed", f"expected format={MANIFEST_FORMAT!r} and schema=1")

    manifest_feed_url = _pick_first(manifest, ("feedUrl", "sourceUrl", "url"))
    if manifest_feed_url is not None:
        manifest_feed_url = _validate_https_url(manifest_feed_url, "manifest.feedUrl", allow_query=False)
    cli_url = _validate_https_url(url, "--url", allow_query=False) if url is not None else None
    if cli_url and manifest_feed_url and cli_url != manifest_feed_url:
        fail("mismatch", f"--url {cli_url!r} disagrees with manifest feedUrl {manifest_feed_url!r}")
    feed_url = cli_url or manifest_feed_url
    if not feed_url:
        fail("arguments", "feed URL must be supplied in manifest.feedUrl or --url")

    scope = manifest.get("scope", "subset")
    if not isinstance(scope, str) or scope not in ALLOWED_SCOPES:
        fail("metadata", f"unsupported manifest.scope {scope!r}")

    pages = manifest.get("pages")
    if not isinstance(pages, list) or not pages:
        fail("malformed", "manifest.pages must be a non-empty array")
    if len(pages) > effective_bounds["maxPages"]:
        fail("bounds", f"page count {len(pages)} exceeds maxPages ({effective_bounds['maxPages']})")

    totals = manifest.get("totals", {})
    if totals is None:
        totals = {}
    if not isinstance(totals, dict):
        fail("malformed", "manifest.totals must be an object")

    continuation = manifest.get("continuation", {})
    if continuation is None:
        continuation = {}
    if not isinstance(continuation, dict):
        fail("malformed", "manifest.continuation must be an object")

    declared_cov = manifest.get("coverage", {})
    if declared_cov is None:
        declared_cov = {}
    if not isinstance(declared_cov, dict):
        fail("malformed", "manifest.coverage must be an object")

    if "targets" in declared_cov and declared_cov["targets"]:
        fail("coverage", "Chocolatey feed export cannot claim evaluated target platform coverage")

    inputs_seen: dict[str, dict[str, Any]] = {}
    input_bytes_cache: dict[str, bytes] = {}

    def read_manifest_input(rel_path: str, max_bytes: int, kind: str, source_url: str | None, expected_sha256: str | None) -> tuple[bytes, dict[str, Any]]:
        nonlocal total_input_bytes
        if rel_path in input_bytes_cache:
            raw = input_bytes_cache[rel_path]
            meta = inputs_seen[rel_path]
            if expected_sha256 and meta["sha256"] != expected_sha256:
                fail("integrity", f"{rel_path}: sha256 mismatch")
            return raw, meta
        resolved = catalog.resolve_safe_child(manifest_root, rel_path, f"{kind} {rel_path}")
        raw = catalog.read_regular_file_bounded(resolved, max_bytes, rel_path)
        total_input_bytes += len(raw)
        if total_input_bytes > effective_bounds["maxTotalInputBytes"]:
            fail("bounds", f"{rel_path}: total input byte budget exceeded ({effective_bounds['maxTotalInputBytes']})")
        actual_sha = catalog.sha256_bytes(raw)
        if expected_sha256 is not None:
            if not isinstance(expected_sha256, str) or not HEX64_RE.fullmatch(expected_sha256.lower()):
                fail("malformed", f"{rel_path}: invalid expected sha256")
            if actual_sha != expected_sha256.lower():
                fail("integrity", f"{rel_path}: SHA-256 mismatch (expected {expected_sha256.lower()}, got {actual_sha})")
        meta: dict[str, Any] = {
            "path": rel_path,
            "kind": kind,
            "sha256": actual_sha,
            "bytes": len(raw),
        }
        if source_url is not None:
            meta["sourceUrl"] = source_url
        inputs_seen[rel_path] = meta
        input_bytes_cache[rel_path] = raw
        return raw, meta

    # Load optional manifest-level raw .nuspec metadata files.
    nuspecs_by_coord: dict[tuple[str, str], dict[str, Any]] = {}
    matched_nuspec_coords: set[tuple[str, str]] = set()
    raw_nuspecs = manifest.get("nuspecs", [])
    if raw_nuspecs is None:
        raw_nuspecs = []
    if not isinstance(raw_nuspecs, list):
        fail("malformed", "manifest.nuspecs must be an array")
    for idx, entry in enumerate(raw_nuspecs):
        n_label = f"manifest.nuspecs[{idx}]"
        if not isinstance(entry, dict):
            fail("malformed", f"{n_label}: expected object")
        rel = _require_nonempty_str(entry.get("path"), f"{n_label}.path", max_len=1024)
        n_url = entry.get("sourceUrl")
        if n_url is not None:
            n_url = _validate_https_url(n_url, f"{n_label}.sourceUrl", allow_query=True)
        raw, _ = read_manifest_input(rel, effective_bounds["maxNuspecBytes"], "nuspec", n_url, entry.get("sha256"))
        parsed_nuspec = _parse_nuspec_document(raw, rel, n_url, effective_bounds)
        decl_id = entry.get("id")
        decl_ver = entry.get("version")
        if decl_id is not None and _validate_component(decl_id, f"{n_label}.id").lower() != parsed_nuspec["parsed"]["id"].lower():
            fail("conflict", f"{n_label}: declared id {decl_id!r} disagrees with .nuspec <id>")
        if decl_ver is not None and _validate_component(decl_ver, f"{n_label}.version") != parsed_nuspec["parsed"]["version"]:
            fail("conflict", f"{n_label}: declared version {decl_ver!r} disagrees with .nuspec <version>")
        coord = (parsed_nuspec["parsed"]["id"].lower(), parsed_nuspec["parsed"]["version"])
        if coord in nuspecs_by_coord:
            if nuspecs_by_coord[coord]["sha256"] != parsed_nuspec["sha256"]:
                fail("conflict", f"{n_label}: conflicting duplicate .nuspec for {coord[0]}@{coord[1]}")
        else:
            nuspecs_by_coord[coord] = parsed_nuspec

    # Validate page descriptors and detect continuation gaps before/during enumeration.
    explicit_indices = ["pageIndex" in p for p in pages if isinstance(p, dict)]
    if any(not isinstance(p, dict) for p in pages):
        fail("malformed", "every manifest.pages entry must be an object")
    if any(explicit_indices) and not all(explicit_indices):
        fail("malformed", "either all or no manifest.pages entries may specify pageIndex")

    page_records: list[dict[str, Any]] = []
    for idx, p in enumerate(pages):
        p_label = f"manifest.pages[{idx}]"
        rel = _require_nonempty_str(p.get("path"), f"{p_label}.path", max_len=1024)
        p_url = _validate_https_url(p.get("sourceUrl"), f"{p_label}.sourceUrl", allow_query=True)
        fmt = p.get("format")
        if fmt is None:
            fmt = "atom-xml" if rel.lower().endswith((".xml", ".atom")) else "json"
        if fmt not in ("json", "atom-xml"):
            fail("malformed", f"{p_label}.format: expected 'json' or 'atom-xml'")
        page_index = p.get("pageIndex", idx)
        if not _is_nonneg_int(page_index):
            fail("malformed", f"{p_label}.pageIndex: must be a non-negative integer")
        exp_count = _pick_first(p, ("expectedCount", "declaredCount"))
        if exp_count is not None and not _is_nonneg_int(exp_count):
            fail("malformed", f"{p_label}.expectedCount: must be a non-negative integer")
        trunc_flag = bool(_parse_bool_flag(p.get("truncated"), f"{p_label}.truncated", default=False))
        cont_tok = _pick_first(p, ("continuationToken", "skipToken"))
        if cont_tok is not None and not isinstance(cont_tok, str):
            fail("malformed", f"{p_label}.continuationToken: must be a string or null")
        next_tok = p.get("nextToken")
        if next_tok is not None and not isinstance(next_tok, str):
            fail("malformed", f"{p_label}.nextToken: must be a string or null")
        next_url = p.get("nextUrl")
        if next_url is not None:
            if not isinstance(next_url, str):
                fail("malformed", f"{p_label}.nextUrl: must be a string or null")
            if next_url.strip():
                next_url = _validate_https_url(next_url.strip(), f"{p_label}.nextUrl", allow_query=True)
            else:
                next_url = None
        raw, input_meta = read_manifest_input(rel, effective_bounds["maxPageBytes"], "page", p_url, p.get("sha256"))
        page_records.append(
            {
                "manifestOrder": idx,
                "pageIndex": page_index,
                "path": rel,
                "sourceUrl": p_url,
                "format": fmt,
                "sha256": input_meta["sha256"],
                "bytes": input_meta["bytes"],
                "manifestExpectedCount": exp_count,
                "manifestTruncated": trunc_flag,
                "continuationToken": cont_tok.strip() if isinstance(cont_tok, str) and cont_tok.strip() else None,
                "manifestNextToken": next_tok.strip() if isinstance(next_tok, str) and next_tok.strip() else None,
                "manifestNextUrl": next_url,
                "raw": raw,
            }
        )

    # Sort pages deterministically by pageIndex while rejecting duplicate pageIndex values.
    seen_page_indices: set[int] = set()
    for p in page_records:
        if p["pageIndex"] in seen_page_indices:
            fail("conflict", f"duplicate pageIndex {p['pageIndex']} in manifest.pages")
        seen_page_indices.add(p["pageIndex"])
    page_records.sort(key=lambda p: (p["pageIndex"], p["path"]))

    # Compute deterministic export snapshot ID & SHA-256 over all input artifacts.
    inputs_list = [inputs_seen[k] for k in sorted(inputs_seen)]
    inputs_digest = catalog.sha256_bytes(
        catalog.canonical_json_bytes({"manifestSha256": catalog.sha256_bytes(manifest_raw), "inputs": inputs_list})
    )
    export_id_raw = manifest.get("exportId")
    if export_id_raw is not None:
        export_id = _require_nonempty_str(export_id_raw, "manifest.exportId", max_len=256)
    else:
        export_id = f"choco-export-{inputs_digest[:16]}"

    schemas = catalog.SchemaRegistry()
    failures: list[dict[str, str]] = []
    gaps: list[str] = []
    page_summaries: list[dict[str, Any]] = []
    truncated = False

    def record_failure(scope_name: str, path: str, exc: Error) -> None:
        failures.append(
            {
                "scope": scope_name,
                "path": path,
                "code": exc.code,
                "message": exc.message[:1500],
            }
        )

    # Analyze continuation gaps across declared pages.
    if page_records[0]["pageIndex"] != 0:
        gaps.append(f"Initial pageIndex starts at {page_records[0]['pageIndex']} instead of 0 (missing leading pages).")
    for pos in range(1, len(page_records)):
        prev_idx = page_records[pos - 1]["pageIndex"]
        curr_idx = page_records[pos]["pageIndex"]
        if curr_idx != prev_idx + 1:
            gaps.append(f"Continuation gap between pageIndex {prev_idx} and {curr_idx}.")

    declared_pages = totals.get("declaredPages")
    if declared_pages is not None:
        if not _is_nonneg_int(declared_pages):
            fail("malformed", "manifest.totals.declaredPages: must be a non-negative integer")
        if len(page_records) > declared_pages or (page_records[-1]["pageIndex"] + 1) > declared_pages:
            fail("coverage", f"supplied pages exceed declaredPages={declared_pages}")
        if len(page_records) < declared_pages:
            gaps.append(f"Supplied {len(page_records)} page(s), fewer than declaredPages={declared_pages}.")

    raw_items_read = 0
    unique_by_coord: dict[tuple[str, str], dict[str, Any]] = {}
    fingerprints_by_coord: dict[tuple[str, str], bytes] = {}
    duplicate_collapsed = 0
    inline_nuspec_count = 0

    for pos, page in enumerate(page_records):
        raw = page.pop("raw")
        if page["format"] == "json":
            items, parsed_meta = _parse_json_page(raw, page["path"], effective_bounds)
        else:
            items, parsed_meta = _parse_atom_page(raw, page["path"], effective_bounds)

        next_url = page["manifestNextUrl"] or parsed_meta["nextUrl"]
        if next_url is not None:
            next_url = _validate_https_url(next_url, f"{page['path']} nextUrl", allow_query=True)
        next_token = page["manifestNextToken"] or parsed_meta["nextToken"]
        page_truncated = page["manifestTruncated"] or parsed_meta["truncated"]
        expected_count = (
            page["manifestExpectedCount"]
            if page["manifestExpectedCount"] is not None
            else parsed_meta["declaredCount"]
        )

        if expected_count is not None:
            if len(items) > expected_count:
                fail(
                    "coverage",
                    f"{page['path']}: parsed {len(items)} items exceeding declared page count {expected_count}",
                )
            if len(items) < expected_count:
                page_truncated = True
                gaps.append(
                    f"Page {page['path']} contains {len(items)} of {expected_count} expected items (truncated page)."
                )
        if page_truncated:
            truncated = True
            gaps.append(f"Page {page['path']} is marked truncated.")

        if pos < len(page_records) - 1:
            nxt = page_records[pos + 1]
            if next_url and nxt["sourceUrl"] != next_url:
                gaps.append(
                    f"Continuation mismatch after {page['path']}: declared nextUrl {next_url} does not match next page {nxt['sourceUrl']}."
                )
            if next_token and nxt["continuationToken"] != next_token:
                gaps.append(
                    f"Continuation token mismatch after {page['path']}: declared nextToken does not match next page."
                )
        else:
            if next_url or next_token:
                gaps.append(
                    f"Final supplied page {page['path']} retains an unfollowed continuation link/token."
                )

        page_summaries.append(
            {
                "pageIndex": page["pageIndex"],
                "path": page["path"],
                "sourceUrl": page["sourceUrl"],
                "format": page["format"],
                "sha256": page["sha256"],
                "bytes": page["bytes"],
                "itemCount": len(items),
                "expectedCount": expected_count,
                "truncated": page_truncated,
                "nextUrl": next_url,
                "nextToken": next_token,
            }
        )

        seen_on_page: set[tuple[str, str]] = set()
        for item_idx, raw_item in enumerate(items):
            raw_items_read += 1
            if raw_items_read > effective_bounds["maxRecords"]:
                fail("bounds", f"item count {raw_items_read} exceeds maxRecords ({effective_bounds['maxRecords']})")

            item_label = f"{page['path']}[{item_idx}]"
            try:
                # Resolve per-item .nuspec attachment if specified or matched from manifest.
                nuspec_rec: dict[str, Any] | None = None
                item_nuspec_path = raw_item.get("nuspecPath")
                item_nuspec_inline = raw_item.get("nuspec")

                raw_id = _pick_first(raw_item, ("id", "Id", "packageId"))
                raw_ver = _pick_first(raw_item, ("version", "Version", "normalizedVersion"))
                if raw_id is not None and raw_ver is not None:
                    coord_hint = (
                        _validate_component(raw_id, f"{item_label}.id").lower(),
                        _validate_component(raw_ver, f"{item_label}.version"),
                    )
                else:
                    coord_hint = None

                if item_nuspec_path is not None:
                    rel_np = _require_nonempty_str(item_nuspec_path, f"{item_label}.nuspecPath", max_len=1024)
                    np_raw, _ = read_manifest_input(
                        rel_np, effective_bounds["maxNuspecBytes"], "nuspec", None, None
                    )
                    nuspec_rec = _parse_nuspec_document(np_raw, rel_np, None, effective_bounds)
                    inline_nuspec_count += 1
                elif isinstance(item_nuspec_inline, str) and item_nuspec_inline.strip():
                    np_bytes = item_nuspec_inline.encode("utf-8")
                    if len(np_bytes) > effective_bounds["maxNuspecBytes"]:
                        fail("bounds", f"{item_label}.nuspec exceeds maxNuspecBytes")
                    nuspec_rec = _parse_nuspec_document(
                        np_bytes, f"{page['path']}#{item_idx}.nuspec", None, effective_bounds
                    )
                    inline_nuspec_count += 1
                elif coord_hint is not None and coord_hint in nuspecs_by_coord:
                    nuspec_rec = nuspecs_by_coord[coord_hint]
                    matched_nuspec_coords.add(coord_hint)

                row, canonical_id, conflict_fp = _normalize_item(
                    raw_item,
                    registry=registry,
                    export_id=export_id,
                    page_meta=page,
                    item_index=item_idx,
                    feed_url=feed_url,
                    nuspec_record=nuspec_rec,
                )
                coord = (canonical_id, row["version"])
                if coord in seen_on_page:
                    fail("conflict", f"duplicate coordinate {row['name']}@{row['version']} within {page['path']}")
                seen_on_page.add(coord)

                if nuspec_rec is not None and coord in nuspecs_by_coord:
                    if nuspecs_by_coord[coord]["sha256"] != nuspec_rec["sha256"]:
                        fail("conflict", f"conflicting .nuspec for {row['name']}@{row['version']}")
                    matched_nuspec_coords.add(coord)

                fp_bytes = catalog.canonical_json_bytes(conflict_fp)
                if coord in unique_by_coord:
                    if fingerprints_by_coord[coord] != fp_bytes:
                        fail(
                            "conflict",
                            f"conflicting duplicate coordinate {row['name']}@{row['version']} in {item_label}",
                        )
                    duplicate_collapsed += 1
                    unique_by_coord[coord]["choco"]["observedPageCoordinates"].append(
                        deepcopy(row["choco"]["sourceCoordinates"])
                    )
                else:
                    if len(unique_by_coord) >= effective_bounds["maxRecords"]:
                        fail("bounds", f"unique records exceed maxRecords ({effective_bounds['maxRecords']})")
                    unique_by_coord[coord] = row
                    fingerprints_by_coord[coord] = fp_bytes
            except Error as exc:
                if exc.code in ("bounds", "integrity", "conflict"):
                    raise
                record_failure("page-item", item_label, exc)

    # Check unmatched manifest-level .nuspec entries so nothing is silently ignored.
    unmatched_nuspecs = sorted(set(nuspecs_by_coord) - matched_nuspec_coords)
    for coord in unmatched_nuspecs:
        nu = nuspecs_by_coord[coord]
        record_failure(
            "nuspec",
            nu["path"],
            Error("missing", f"supplied .nuspec {coord[0]}@{coord[1]} has no matching feed export item"),
        )

    if not unique_by_coord:
        fail("coverage", "no valid Chocolatey package records collected from supplied pages")

    unique_packages = len({cid for cid, _ver in unique_by_coord})
    if unique_packages > effective_bounds["maxPackages"]:
        fail("bounds", f"unique package count {unique_packages} exceeds maxPackages ({effective_bounds['maxPackages']})")

    # Group observed versions per canonical package ID to populate package releases and history.jsonl.
    versions_by_pkg: dict[str, list[dict[str, Any]]] = {}
    for (cid, ver), row in sorted(unique_by_coord.items(), key=lambda kv: (kv[0][0], kv[0][1], kv[1]["name"])):
        versions_by_pkg.setdefault(cid, []).append(
            {
                "version": ver,
                "yanked": bool(row["yanked"]),
                "listed": bool(row["choco"]["listed"]),
                "withdrawn": bool(row["choco"]["withdrawn"]),
                "isLatestVersion": row["choco"]["isLatestVersion"],
                "isPrerelease": row["choco"]["isPrerelease"],
            }
        )

    # Check continuation & declared total completeness before assembling final records.
    if _parse_bool_flag(continuation.get("truncatedFinalPage"), "manifest.continuation.truncatedFinalPage", default=False):
        truncated = True
        gaps.append("Manifest declares truncatedFinalPage=true.")
    if not _parse_bool_flag(continuation.get("complete"), "manifest.continuation.complete", default=False):
        gaps.append("Manifest continuation.complete is false or omitted.")
    if continuation.get("nextToken") or continuation.get("nextUrl"):
        gaps.append("Manifest continuation retains an unfollowed nextToken or nextUrl.")
    for g in continuation.get("gaps", []) or []:
        gaps.append(_require_nonempty_str(g, "manifest.continuation.gaps[]", max_len=2048))
    for g in declared_cov.get("gaps", []) or []:
        gaps.append(_require_nonempty_str(g, "manifest.coverage.gaps[]", max_len=2048))

    server_total_unknown = bool(
        _parse_bool_flag(totals.get("serverTotalUnknown"), "manifest.totals.serverTotalUnknown", default=False)
    )
    if server_total_unknown:
        gaps.append("Manifest declares serverTotalUnknown=true; server-wide package enumeration is unverified.")

    declared_records = _pick_first(totals, ("declaredRecords", "declaredVersions"))
    if declared_records is not None:
        if not _is_nonneg_int(declared_records):
            fail("malformed", "manifest.totals.declaredRecords: must be a non-negative integer")
        if len(unique_by_coord) > declared_records:
            fail("coverage", f"collected {len(unique_by_coord)} records exceeding declaredRecords={declared_records}")
        if len(unique_by_coord) < declared_records:
            truncated = True
            gaps.append(f"Collected {len(unique_by_coord)} records, fewer than declaredRecords={declared_records}.")

    declared_packages = totals.get("declaredPackages")
    if declared_packages is not None:
        if not _is_nonneg_int(declared_packages):
            fail("malformed", "manifest.totals.declaredPackages: must be a non-negative integer")
        if unique_packages > declared_packages:
            fail("coverage", f"collected {unique_packages} packages exceeding declaredPackages={declared_packages}")
        if unique_packages < declared_packages:
            gaps.append(f"Collected {unique_packages} packages, fewer than declaredPackages={declared_packages}.")

    if declared_records is None and declared_packages is None and not server_total_unknown:
        gaps.append("Neither declaredRecords nor declaredPackages was provided for server-wide count reconciliation.")

    if scope == "subset":
        gaps.append("Manifest scope='subset' represents a partial export slice rather than full feed enumeration.")

    dedup_gaps = sorted(set(gaps))[:1000]
    errors = [f"{f['scope']}:{f['path']}: {f['message']}" for f in failures[:1000]]
    if len(failures) > 1000:
        errors.append(f"{len(failures) - 1000} additional failures are recorded in collection.json")
    for e in declared_cov.get("errors", []) or []:
        if len(errors) < 1000:
            errors.append(_require_nonempty_str(e, "manifest.coverage.errors[]", max_len=2048))

    is_complete = (
        scope != "subset"
        and not truncated
        and not dedup_gaps
        and not errors
        and len(unique_by_coord) > 0
    )
    status = "complete" if is_complete else "partial"

    latest_only = bool(_parse_bool_flag(declared_cov.get("latestOnly"), "manifest.coverage.latestOnly", default=False))
    current_catalog = bool(
        _parse_bool_flag(
            declared_cov.get("currentCatalog"),
            "manifest.coverage.currentCatalog",
            default=(scope in ("current", "current-and-history")),
        )
        and not truncated
        and not dedup_gaps
        and not failures
    )
    historical_versions = bool(
        _parse_bool_flag(
            declared_cov.get("historicalVersions"),
            "manifest.coverage.historicalVersions",
            default=(scope in ("history", "current-and-history")),
        )
        and not latest_only
        and not truncated
        and not dedup_gaps
    )

    if status == "complete" and dedup_gaps:
        fail("coverage", "internal error: complete status cannot carry gaps")

    coverage: dict[str, Any] = {
        "status": status,
        "scope": scope,
        "currentCatalog": current_catalog,
        "historicalVersions": historical_versions,
        "targets": [],
        "truncated": truncated,
        "expectedRecords": declared_records if declared_records is not None else len(unique_by_coord),
        "expectedPackages": declared_packages if declared_packages is not None else unique_packages,
        "actualScope": (
            "Prepared local Chocolatey/NuGet feed export pages (metadata-only; "
            "package versions enumerated separately from target platforms, binary payloads, and installer scripts)."
        ),
    }
    if dedup_gaps:
        coverage["gaps"] = dedup_gaps
    if errors:
        coverage["errors"] = errors

    if require_complete and status != "complete":
        fail(
            "coverage",
            f"Chocolatey export coverage is {status!r}, not 'complete': "
            + ("; ".join(dedup_gaps[:3] or errors[:3]) or "incomplete continuation/totals"),
        )

    # Finalize releases, validate every record against package.schema.json and shard_record schema, and sort.
    records: list[dict[str, Any]] = []
    for (cid, _ver), row in unique_by_coord.items():
        pkg_releases = [
            {"version": rel["version"], "yanked": rel["yanked"]}
            for rel in versions_by_pkg[cid]
        ]
        row["releases"] = pkg_releases
        row["choco"]["releasesComplete"] = historical_versions

        catalog.validate_package_record(
            row,
            schemas,
            row["locator"],
            expected_provider="choco",
            expected_registry=registry,
        )
        pkg_bytes = catalog.canonical_json_bytes(row)
        identity = catalog.extract_identity(row)
        downstream = {
            "format": catalog.RECORD_FORMAT,
            "id": catalog.compute_identity_id(identity),
            "sourceIds": ["choco-export" if registry == "choco" else f"choco-{registry}-export"],
            "identity": identity,
            "capability": catalog.classify_capability(row),
            "recordSha256": catalog.sha256_bytes(pkg_bytes),
            "package": row,
        }
        schemas.validate(schemas.shard_record, downstream, row["locator"] + " downstream record")
        if len(catalog.canonical_json_bytes(downstream)) + 1 > effective_bounds["maxRecordBytes"]:
            fail("bounds", f"{row['locator']}: normalized record byte budget exceeded")
        records.append(row)

    records.sort(key=lambda r: (r["provider"], r["registry"], r["name"], r["version"], r["locator"]))

    history_rows = [
        {
            "canonicalId": cid,
            "names": sorted({r["name"] for r in records if r["choco"]["canonicalId"] == cid}),
            "versionCount": len(vlist),
            "versions": vlist,
            "historyComplete": historical_versions,
        }
        for cid, vlist in sorted(versions_by_pkg.items())
    ]

    source_id = "choco-export" if registry == "choco" else f"choco-{registry}-export"
    snapshot_meta: dict[str, Any] = {
        "transport": "export",
        "exportId": export_id,
        "snapshotSha256": inputs_digest,
        "url": feed_url,
        "adapterVersion": ADAPTER_VERSION,
    }
    if isinstance(manifest.get("revision"), str) and manifest["revision"].strip():
        snapshot_meta["revision"] = _require_nonempty_str(
            manifest["revision"].strip(), "manifest.revision", max_len=256
        )

    ingest = {
        "format": catalog.INGEST_FORMAT,
        "schema": 1,
        "compression": "gzip",
        "sources": [
            {
                "id": source_id,
                "provider": "choco",
                "registry": registry,
                "snapshot": snapshot_meta,
                "coverage": coverage,
                "files": ["records.jsonl"],
            }
        ],
    }
    catalog._check_no_host_paths(ingest, "ingest")
    schemas.validate(schemas.ingest, ingest, "collector ingest")

    payload = {
        "records.jsonl": b"".join(catalog.canonical_json_bytes(r) + b"\n" for r in records),
        "history.jsonl": b"".join(catalog.canonical_json_bytes(h) + b"\n" for h in history_rows),
        "ingest.json": catalog.pretty_json_bytes(ingest),
    }

    boundaries = {
        "enumerationBasis": "prepared-local-export-pages",
        "packageDirectoryEnumerated": len(page_records) > 0,
        "versionEnumerationComplete": historical_versions,
        "binaryPlatformCoverage": False,
        "targetsEvaluated": False,
        "consumerReadiness": "metadata-only",
        "scriptsAndInstallersExecuted": False,
        "unavailableServerWideAndHistoryBoundaries": [
            "Only prepared local export pages listed in the input manifest were read; no live HTTP crawling occurred.",
            "Server-wide deletion, moderation, unlisted history gaps, and unexported feed pages are unavailable offline.",
            "Binary architecture variants, MSI/EXE installer behavior, and PowerShell scripts remain uninterpreted metadata.",
        ],
    }

    counts = {
        "declaredPages": declared_pages,
        "pagesEnumerated": len(page_records),
        "jsonPages": sum(1 for p in page_summaries if p["format"] == "json"),
        "atomXmlPages": sum(1 for p in page_summaries if p["format"] == "atom-xml"),
        "truncatedPages": sum(1 for p in page_summaries if p["truncated"]),
        "rawItemsRead": raw_items_read,
        "records": len(records),
        "uniquePackages": unique_packages,
        "duplicateCoordinatesCollapsed": duplicate_collapsed,
        "listedRecords": sum(1 for r in records if r["choco"]["listed"]),
        "unlistedRecords": sum(1 for r in records if not r["choco"]["listed"]),
        "prereleaseRecords": sum(1 for r in records if r["choco"]["isPrerelease"]),
        "nuspecFilesRead": len(nuspecs_by_coord) + inline_nuspec_count,
        "nuspecMatchedRecords": sum(1 for r in records if "nuspec" in r["choco"]),
        "unmatchedNuspecs": len(unmatched_nuspecs),
        "recordsWithDownloadMetadata": sum(1 for r in records if r["choco"]["download"] is not None),
        "recordsWithMaterialMetadata": sum(1 for r in records if r["choco"]["material"] is not None),
        "failures": len(failures),
        "readInputBytes": total_input_bytes,
    }

    report: dict[str, Any] = {
        "format": COLLECTION_FORMAT,
        "schema": 1,
        "exportId": export_id,
        "feedUrl": feed_url,
        "registry": registry,
        "bounds": effective_bounds,
        "coverage": coverage,
        "boundaries": boundaries,
        "counts": counts,
        "pages": page_summaries,
        "failures": failures,
        "inputs": inputs_list,
        "files": {
            key: {"sha256": catalog.sha256_bytes(val), "bytes": len(val)}
            for key, val in payload.items()
        },
    }
    catalog._check_no_host_paths(report, "collection")
    report["collectionId"] = catalog.sha256_bytes(catalog.canonical_json_bytes(report))
    payload["collection.json"] = catalog.pretty_json_bytes(report)

    if sum(len(v) for v in payload.values()) > effective_bounds["maxOutputBytes"]:
        fail("bounds", "collection output byte budget exceeded")

    out_dir = Path(output).absolute()
    out_dir.parent.mkdir(parents=True, exist_ok=True)
    catalog.ensure_not_link(out_dir, "collection output")
    if out_dir.exists():
        if not out_dir.is_dir() or {p.name for p in out_dir.iterdir()} != set(payload):
            fail("immutable", "existing output is not this collection")
        if any(
            catalog.read_regular_file_bounded(out_dir / k, len(v), k) != v
            for k, v in payload.items()
        ):
            fail("immutable", "existing output is a different collection")
        changed = False
    else:
        staging = Path(tempfile.mkdtemp(prefix="." + out_dir.name + ".staging-", dir=out_dir.parent))
        try:
            for key, raw in payload.items():
                catalog._write_file_durable(staging / key, raw)
            catalog._rename_snapshot_exclusive(staging, out_dir)
            catalog._fsync_dir_best_effort(out_dir.parent)
        except OSError as exc:
            fail("publication", str(exc))
        finally:
            if staging.exists():
                catalog.ensure_not_link(staging, "private staging directory")
                if staging.resolve().parent != out_dir.parent.resolve():
                    fail("path", "staging cleanup escaped its intended parent")
                shutil.rmtree(staging)
        changed = True

    return {
        "format": RESULT_FORMAT,
        "ok": True,
        "changed": changed,
        "collectionId": report["collectionId"],
        "out": str(out_dir),
        "counts": counts,
        "coverage": coverage,
        "boundaries": boundaries,
        "collectionSha256": catalog.sha256_bytes(payload["collection.json"]),
    }


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--manifest", required=True, type=Path, help="local Chocolatey export manifest JSON")
    parser.add_argument("--out", required=True, type=Path, help="immutable output collection directory")
    parser.add_argument("--url", default=None, help="explicit credential-free HTTPS feed identity")
    parser.add_argument("--registry", default="choco", help="logical CX registry name (default: choco)")
    parser.add_argument(
        "--require-complete",
        action="store_true",
        help="fail unless coverage.status is 'complete' with no continuation gaps or truncation",
    )
    for key, value in DEFAULTS.items():
        flag = "--" + re.sub(r"([A-Z])", lambda m: "-" + m.group(0).lower(), key)
        parser.add_argument(flag, type=int, default=value, dest=key)
    args = parser.parse_args(argv)
    try:
        result = collect(
            args.manifest,
            args.out,
            url=args.url,
            registry=args.registry,
            require_complete=args.require_complete,
            bounds={key: getattr(args, key) for key in DEFAULTS},
        )
        print(json.dumps(result, ensure_ascii=True, indent=2))
        return 0
    except (Error, OSError, UnicodeError) as exc:
        print(
            json.dumps(
                {
                    "format": ERROR_FORMAT,
                    "ok": False,
                    "error": {"code": getattr(exc, "code", "io"), "message": str(exc)},
                },
                ensure_ascii=True,
            )
        )
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
