#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Collect bounded Conan remote bulk metadata from explicit exports or explicit HTTPS remotes; never export credentials or execute recipes."""
from __future__ import annotations

import argparse
import ast
import hashlib
import http.client
import json
import os
from pathlib import Path
import re
import ssl
import sys
import tempfile
import time
from typing import Any, Callable
from urllib.error import HTTPError, URLError
from urllib.parse import quote, urlencode, urlsplit
import urllib.request

sys.path.insert(0, str(Path(__file__).resolve().parent))
import upstream_catalog as catalog

DECLARED_DEPENDENCIES = ("PyYAML",)

REGISTRY_RE = re.compile(r"[a-z][a-z0-9_-]{0,62}\Z")
CONAN_PART_RE = re.compile(r"[A-Za-z0-9_+-][A-Za-z0-9_.+-]{0,127}\Z")
CONAN_REV_RE = re.compile(r"[A-Za-z0-9_-]{1,128}\Z")
CONAN_DEP_NAME_RE = re.compile(r"[A-Za-z0-9_+][A-Za-z0-9_.+-]{0,127}\Z")
CONAN_RANGE_CHARS_RE = re.compile(r"[A-Za-z0-9 =<>|^~*.,_+-]+\Z")

DYNAMIC_METHODS = {
    "requirements",
    "build_requirements",
    "configure",
    "config_options",
    "package_id",
    "validate",
    "validate_build",
}
DEPENDENCY_ROLES = {
    "requires": "target",
    "build_requires": "build",
    "tool_requires": "build",
    "python_requires": "build",
    "test_requires": "dev",
}
ALLOWED_YAML_TAGS = {
    "tag:yaml.org,2002:str",
    "tag:yaml.org,2002:int",
    "tag:yaml.org,2002:float",
    "tag:yaml.org,2002:bool",
    "tag:yaml.org,2002:null",
}
SENSITIVE_KEYS = {
    "password",
    "passwd",
    "secret",
    "token",
    "access_token",
    "refresh_token",
    "id_token",
    "api_key",
    "apikey",
    "authorization",
    "proxy_authorization",
    "proxy-authorization",
    "cookie",
    "set-cookie",
    "set_cookie",
    "credentials",
    "credential",
    "private_key",
    "client_secret",
}
TRANSIENT_HTTP_STATUSES = {429, 500, 502, 503, 504}
BLOCKING_HTTP_STATUSES = {401, 403, 405, 501}

DEFAULTS = {
    "pageSize": 100,
    "maxPages": 1000,
    "maxRetries": 3,
    "retryBackoffMs": 500,
    "maxRetryDelayMs": 10000,
    "requestTimeoutS": 15,
    "maxResponseBytes": 16 * 1024 * 1024,
    "maxTotalInputBytes": 256 * 1024 * 1024,
    "maxPackages": 100000,
    "maxVersions": 500000,
    "maxRevisions": 500000,
    "maxRecords": 500000,
    "maxRecordBytes": 1024 * 1024,
    "maxOutputBytes": 512 * 1024 * 1024,
}

BOUND_LIMITS = {
    "pageSize": (1, 1000),
    "maxPages": (1, 100000),
    "maxRetries": (0, 10),
    "retryBackoffMs": (0, 30000),
    "maxRetryDelayMs": (0, 60000),
    "requestTimeoutS": (1, 120),
    "maxResponseBytes": (1024, 64 * 1024 * 1024),
    "maxTotalInputBytes": (1024, 1024 * 1024 * 1024),
    "maxPackages": (1, 500000),
    "maxVersions": (1, 1000000),
    "maxRevisions": (1, 2000000),
    "maxRecords": (1, 2000000),
    "maxRecordBytes": (1024, 16 * 1024 * 1024),
    "maxOutputBytes": (4096, 1024 * 1024 * 1024),
}

YAML_LIMITS = {
    "maxNodes": 90000,
    "maxDepth": 32,
    "maxScalarBytes": 1024 * 1024,
    "maxTotalBytes": 12 * 1024 * 1024,
}

AST_LIMITS = {
    "maxNodes": 50000,
    "maxDepth": 64,
    "maxFileBytes": 4 * 1024 * 1024,
    "maxCollectionItems": 2000,
}

MAX_FAILURES_IN_REPORT = 10000
_UNRESOLVED = object()

Error = catalog.CatalogError


def fail(code: str, message: str) -> None:
    raise Error(code, message)


def nonnegative(value: Any) -> bool:
    return isinstance(value, int) and not isinstance(value, bool) and value >= 0


def clean_text(value: str) -> str:
    return "".join(" " if ord(c) < 32 or ord(c) == 127 else c for c in value)


def check_conan_part(value: Any, label: str) -> str:
    if (
        not isinstance(value, str)
        or not value
        or len(value) > 128
        or value.startswith(".")
        or value.endswith(".")
        or ".." in value
        or not CONAN_PART_RE.fullmatch(value)
    ):
        fail("metadata", f"{label}: invalid Conan coordinate component")
    return value


def check_conan_revision(value: Any, label: str) -> str:
    if not isinstance(value, str) or not CONAN_REV_RE.fullmatch(value):
        fail("metadata", f"{label}: invalid Conan revision identifier")
    return value


def check_registry(value: Any, label: str) -> str:
    if not isinstance(value, str) or not REGISTRY_RE.fullmatch(value):
        fail("arguments", f"{label}: invalid registry alias")
    return value


def is_conan_range(value: str) -> bool:
    return (
        3 <= len(value) <= 128
        and value.startswith("[")
        and value.endswith("]")
        and bool(CONAN_RANGE_CHARS_RE.fullmatch(value[1:-1]))
    )


def validate_bounds(bounds: dict[str, Any] | None) -> dict[str, int]:
    merged = dict(DEFAULTS)
    if bounds is not None:
        if not isinstance(bounds, dict):
            fail("arguments", "bounds must be a mapping")
        for key, value in bounds.items():
            if key not in BOUND_LIMITS:
                fail("arguments", f"unknown bound: {key}")
            if not isinstance(value, int) or isinstance(value, bool):
                fail("arguments", f"bound {key} must be an integer")
            low, high = BOUND_LIMITS[key]
            if value < low or value > high:
                fail("bounds", f"bound {key}={value} outside allowed range [{low}, {high}]")
            merged[key] = value
    if merged["retryBackoffMs"] > merged["maxRetryDelayMs"]:
        fail("arguments", "retryBackoffMs cannot exceed maxRetryDelayMs")
    if merged["maxResponseBytes"] > merged["maxTotalInputBytes"]:
        fail("arguments", "maxResponseBytes cannot exceed maxTotalInputBytes")
    if merged["maxRecordBytes"] > merged["maxOutputBytes"]:
        fail("arguments", "maxRecordBytes cannot exceed maxOutputBytes")
    return merged


def validate_remote_url(url: Any, label: str = "remoteUrl") -> str:
    if not isinstance(url, str) or not url or len(url) > 1024:
        fail("arguments", f"{label}: expected non-empty HTTPS URL")
    if any(ord(c) < 32 or ord(c) == 127 for c in url):
        fail("arguments", f"{label}: control characters are not allowed in URL")
    parsed = urlsplit(url)
    if parsed.scheme != "https":
        fail("security", f"{label}: only https:// remote URLs are allowed")
    if not parsed.netloc or not parsed.hostname:
        fail("arguments", f"{label}: missing hostname")
    if "@" in parsed.netloc or parsed.username is not None or parsed.password is not None:
        fail("security", f"{label}: embedded credentials/userinfo in remote URL are forbidden")
    if parsed.query or parsed.fragment:
        fail("arguments", f"{label}: remote base URL must not contain query or fragment")
    path = parsed.path.rstrip("/")
    return f"https://{parsed.netloc}{path}"


def validate_search_query(query: Any) -> str:
    if not isinstance(query, str) or not query or len(query) > 128:
        fail("arguments", "query must be a non-empty string up to 128 characters")
    if any(ord(c) < 32 or ord(c) == 127 or c.isspace() for c in query):
        fail("arguments", "query must not contain whitespace or control characters")
    return query


def assert_no_credentials(obj: Any, label: str, *, _depth: int = 0) -> None:
    if _depth > 32:
        fail("bounds", f"{label}: object nesting exceeds depth limit")
    if isinstance(obj, dict):
        for key, value in obj.items():
            key_str = str(key).strip().lower()
            if key_str in SENSITIVE_KEYS and value not in (None, "", [], {}):
                fail("security", f"{label}: credential or secret field '{key}' is forbidden")
            if key_str in {"url", "remoteurl", "remote_url", "href", "next", "nexturl", "next_url"} and isinstance(value, str):
                parsed = urlsplit(value)
                if "@" in parsed.netloc or parsed.username is not None or parsed.password is not None:
                    fail("security", f"{label}: embedded credentials in URL field '{key}' are forbidden")
            assert_no_credentials(value, label, _depth=_depth + 1)
    elif isinstance(obj, list):
        for item in obj:
            assert_no_credentials(item, label, _depth=_depth + 1)


def parse_strict_json_bytes(raw: bytes, label: str) -> Any:
    if b"\x00" in raw:
        fail("metadata", f"{label}: unexpected NUL byte in JSON input")
    try:
        text = raw.decode("utf-8", errors="strict")
    except UnicodeDecodeError as exc:
        fail("metadata", f"{label}: invalid UTF-8 ({exc})")

    def reject_constant(val: str) -> None:
        fail("metadata", f"{label}: non-standard JSON constant {val}")

    try:
        return json.loads(text, parse_constant=reject_constant)
    except json.JSONDecodeError as exc:
        fail("metadata", f"{label}: malformed JSON ({exc})")


def _require_pyyaml():
    try:
        import yaml
    except ImportError as exc:
        fail(
            "dependency",
            "PyYAML (yaml) is required for Conan YAML parsing and cannot be skipped: "
            + str(exc),
        )
    return yaml


def parse_yaml_bytes(raw: bytes, label: str, *, allow_empty: bool = False) -> dict[str, Any]:
    """Decode a single bounded YAML mapping without implicit scalar coercion or cycles."""
    if b"\x00" in raw:
        fail("metadata", f"{label}: unexpected NUL byte in YAML input")
    try:
        content = raw.decode("utf-8", errors="strict")
    except UnicodeDecodeError as exc:
        fail("metadata", f"{label}: invalid UTF-8 ({exc})")

    yaml = _require_pyyaml()
    if not content.strip():
        if allow_empty:
            return {}
        fail("metadata", f"{label}: empty YAML document")

    try:
        docs = []
        for doc in yaml.compose_all(content, Loader=yaml.BaseLoader):
            docs.append(doc)
            if len(docs) > 1:
                fail("metadata", f"{label}: expected a single YAML document")
    except yaml.YAMLError as exc:
        fail("metadata", f"{label}: malformed YAML ({exc})")

    if not docs or docs[0] is None:
        if allow_empty:
            return {}
        fail("metadata", f"{label}: empty YAML document")

    remaining_nodes = YAML_LIMITS["maxNodes"]
    remaining_bytes = YAML_LIMITS["maxTotalBytes"]
    active_nodes: set[int] = set()

    def decode(node: Any, depth: int) -> Any:
        nonlocal remaining_nodes, remaining_bytes
        if node is None:
            fail("metadata", f"{label}: invalid null YAML node")
        if depth > YAML_LIMITS["maxDepth"]:
            fail("bounds", f"{label}: YAML nesting exceeds {YAML_LIMITS['maxDepth']}")
        remaining_nodes -= 1
        if remaining_nodes < 0:
            fail("bounds", f"{label}: YAML node budget exceeded")
        node_id = id(node)
        if node_id in active_nodes:
            fail("metadata", f"{label}: recursive YAML alias")

        if isinstance(node, yaml.ScalarNode):
            if node.tag not in ALLOWED_YAML_TAGS:
                fail("metadata", f"{label}: disallowed YAML scalar tag {node.tag}")
            raw_val = str(node.value)
            raw_bytes = len(raw_val.encode("utf-8"))
            if raw_bytes > YAML_LIMITS["maxScalarBytes"]:
                fail("bounds", f"{label}: YAML scalar exceeds byte limit")
            remaining_bytes -= raw_bytes
            if remaining_bytes < 0:
                fail("bounds", f"{label}: YAML total byte budget exceeded")
            if node.tag == "tag:yaml.org,2002:null":
                return None
            return clean_text(raw_val)

        active_nodes.add(node_id)
        try:
            if isinstance(node, yaml.SequenceNode):
                if node.tag not in {"tag:yaml.org,2002:seq"}:
                    fail("metadata", f"{label}: disallowed YAML sequence tag {node.tag}")
                return [decode(child, depth + 1) for child in node.value]
            if isinstance(node, yaml.MappingNode):
                if node.tag not in {"tag:yaml.org,2002:map"}:
                    fail("metadata", f"{label}: disallowed YAML mapping tag {node.tag}")
                out: dict[str, Any] = {}
                for k_node, v_node in node.value:
                    k = decode(k_node, depth + 1)
                    if not isinstance(k, str):
                        fail("metadata", f"{label}: YAML mapping keys must be strings")
                    out[k] = decode(v_node, depth + 1)
                return out
            fail("metadata", f"{label}: unsupported YAML node type")
        finally:
            active_nodes.remove(node_id)

    root = decode(docs[0], 0)
    if not isinstance(root, dict):
        fail("metadata", f"{label}: root YAML value must be a mapping")
    return root


def parse_conan_reference(raw: Any, label: str = "reference") -> dict[str, Any]:
    if not isinstance(raw, str) or not raw or len(raw) > 512:
        fail("metadata", f"{label}: invalid Conan reference")
    if any(ord(c) < 32 or ord(c) == 127 or c.isspace() for c in raw):
        fail("metadata", f"{label}: whitespace or control characters in Conan reference")

    ref_part = raw
    revision = None
    if "#" in ref_part:
        ref_part, revision_str = ref_part.split("#", 1)
        revision = check_conan_revision(revision_str, f"{label}.revision")

    user = None
    channel = None
    if "@" in ref_part:
        nv_part, uc_part = ref_part.split("@", 1)
        if uc_part:
            if "/" not in uc_part:
                fail("metadata", f"{label}: expected user/channel after '@'")
            user_str, channel_str = uc_part.split("/", 1)
            if user_str != "_" or channel_str != "_":
                user = check_conan_part(user_str, f"{label}.user")
                channel = check_conan_part(channel_str, f"{label}.channel")
    else:
        nv_part = ref_part

    if "/" not in nv_part:
        fail("metadata", f"{label}: expected name/version")
    name_str, version_str = nv_part.split("/", 1)
    name = check_conan_part(name_str, f"{label}.name")
    version = check_conan_part(version_str, f"{label}.version")
    canonical = f"{name}/{version}" if user is None else f"{name}/{version}@{user}/{channel}"
    return {
        "name": name,
        "version": version,
        "user": user,
        "channel": channel,
        "revision": revision,
        "canonical": canonical,
        "v2PathUser": user if user is not None else "_",
        "v2PathChannel": channel if channel is not None else "_",
    }


def _eval_ast_literal(node: ast.AST, depth: int = 0) -> Any:
    if depth > 16:
        return _UNRESOLVED
    if isinstance(node, ast.Constant):
        if isinstance(node.value, (str, int, float, bool)) or node.value is None:
            if isinstance(node.value, str):
                if "\x00" in node.value:
                    return _UNRESOLVED
                return clean_text(node.value)
            return node.value
        return _UNRESOLVED
    if isinstance(node, (ast.List, ast.Tuple)):
        if len(node.elts) > AST_LIMITS["maxCollectionItems"]:
            return _UNRESOLVED
        items = []
        for elt in node.elts:
            val = _eval_ast_literal(elt, depth + 1)
            if val is _UNRESOLVED:
                return _UNRESOLVED
            items.append(val)
        return items
    if isinstance(node, ast.Set):
        if len(node.elts) > AST_LIMITS["maxCollectionItems"]:
            return _UNRESOLVED
        items = []
        for elt in node.elts:
            val = _eval_ast_literal(elt, depth + 1)
            if val is _UNRESOLVED or not isinstance(val, str):
                return _UNRESOLVED
            items.append(val)
        return sorted(set(items))
    if isinstance(node, ast.Dict):
        if len(node.keys) > AST_LIMITS["maxCollectionItems"]:
            return _UNRESOLVED
        out: dict[str, Any] = {}
        for k_node, v_node in zip(node.keys, node.values):
            if k_node is None:
                return _UNRESOLVED
            k_val = _eval_ast_literal(k_node, depth + 1)
            v_val = _eval_ast_literal(v_node, depth + 1)
            if not isinstance(k_val, str) or v_val is _UNRESOLVED:
                return _UNRESOLVED
            out[k_val] = v_val
        return out
    return _UNRESOLVED


def _normalize_dep_entry(raw: str, role: str) -> dict[str, Any] | None:
    text = raw.strip()
    if not text or len(text) > 512:
        return None
    base = text.split("@", 1)[0].split("#", 1)[0]
    if "/" in base:
        dep_name, dep_ver = base.split("/", 1)
        if not CONAN_DEP_NAME_RE.fullmatch(dep_name):
            return None
        if not (is_conan_range(dep_ver) or CONAN_PART_RE.fullmatch(dep_ver)):
            return None
        return {"name": dep_name, "requirement": text, "role": role}
    if CONAN_DEP_NAME_RE.fullmatch(base):
        return {"name": base, "requirement": text, "role": role}
    return None


def extract_conanfile_static(raw: bytes, label: str) -> dict[str, Any]:
    """Statically parse a Conan recipe Python file via AST without executing any code."""
    if len(raw) > AST_LIMITS["maxFileBytes"]:
        fail("bounds", f"{label}: conanfile.py exceeds static AST byte limit")
    if b"\x00" in raw:
        fail("metadata", f"{label}: unexpected NUL byte in conanfile.py")
    try:
        source = raw.decode("utf-8", errors="strict")
    except UnicodeDecodeError as exc:
        fail("metadata", f"{label}: invalid UTF-8 in conanfile.py ({exc})")

    try:
        tree = ast.parse(source, filename=label, type_comments=False)
    except SyntaxError as exc:
        fail("metadata", f"{label}: invalid Python syntax in conanfile.py ({exc})")

    node_count = 0
    for _ in ast.walk(tree):
        node_count += 1
        if node_count > AST_LIMITS["maxNodes"]:
            fail("bounds", f"{label}: conanfile.py AST node budget exceeded")

    def is_conanfile_class(cls: ast.ClassDef) -> bool:
        for base in cls.bases:
            if isinstance(base, ast.Name) and base.id == "ConanFile":
                return True
            if isinstance(base, ast.Attribute) and base.attr == "ConanFile":
                return True
        return False

    conan_classes = [n for n in tree.body if isinstance(n, ast.ClassDef) and is_conanfile_class(n)]
    if not conan_classes:
        fail("metadata", f"{label}: no ConanFile subclass found in conanfile.py")

    cls = conan_classes[0]
    attrs: dict[str, Any] = {}
    dependencies: list[dict[str, Any]] = []
    unparsed_dep_attrs: list[str] = []
    dynamic_methods: list[str] = []

    scalar_fields = {"name", "version", "license", "url", "homepage", "description", "package_type"}
    seq_fields = {"topics", "settings"}

    for stmt in cls.body:
        if isinstance(stmt, ast.FunctionDef):
            if stmt.name in DYNAMIC_METHODS:
                dynamic_methods.append(stmt.name)
            continue
        if isinstance(stmt, ast.Assign) and len(stmt.targets) == 1 and isinstance(stmt.targets[0], ast.Name):
            target = stmt.targets[0].id
            val_node = stmt.value
        elif isinstance(stmt, ast.AnnAssign) and isinstance(stmt.target, ast.Name) and stmt.value is not None:
            target = stmt.target.id
            val_node = stmt.value
        else:
            continue

        if target in scalar_fields:
            val = _eval_ast_literal(val_node)
            if isinstance(val, str):
                attrs[target] = val
            elif isinstance(val, list) and target == "license" and all(isinstance(x, str) for x in val):
                attrs[target] = val
        elif target in seq_fields:
            val = _eval_ast_literal(val_node)
            if isinstance(val, list) and all(isinstance(x, str) for x in val):
                attrs[target] = val
            elif isinstance(val, str):
                attrs[target] = [val]
        elif target == "options":
            val = _eval_ast_literal(val_node)
            if isinstance(val, dict):
                attrs["optionKeys"] = sorted(val.keys())
        elif target in DEPENDENCY_ROLES:
            role = DEPENDENCY_ROLES[target]
            val = _eval_ast_literal(val_node)
            if isinstance(val, str):
                dep = _normalize_dep_entry(val, role)
                if dep is not None:
                    dependencies.append(dep)
                else:
                    unparsed_dep_attrs.append(target)
            elif isinstance(val, list) and all(isinstance(x, str) for x in val):
                for item in val:
                    dep = _normalize_dep_entry(item, role)
                    if dep is not None:
                        dependencies.append(dep)
                    else:
                        unparsed_dep_attrs.append(target)
            else:
                unparsed_dep_attrs.append(target)

    dependencies.sort(key=lambda d: (d["role"], d["name"], d["requirement"]))
    dynamic_methods = sorted(set(dynamic_methods))
    return {
        "className": cls.name,
        "attributes": attrs,
        "dependencies": dependencies,
        "dynamic": bool(dynamic_methods),
        "dynamicMethods": dynamic_methods,
        "unparsedDependencyAttrs": sorted(set(unparsed_dep_attrs)),
        "sha256": hashlib.sha256(raw).hexdigest(),
        "bytes": len(raw),
    }


def extract_conandata_static(raw: bytes, label: str) -> dict[str, Any]:
    data = parse_yaml_bytes(raw, label, allow_empty=True)
    sources = data.get("sources")
    source_versions: list[str] = []
    if isinstance(sources, dict):
        source_versions = sorted(str(k) for k in sources.keys())
    return {
        "topKeys": sorted(data.keys()),
        "sourceVersions": source_versions,
        "sha256": hashlib.sha256(raw).hexdigest(),
        "bytes": len(raw),
    }


class InputBudget:
    def __init__(self, max_response_bytes: int, max_total_bytes: int) -> None:
        self.max_response_bytes = max_response_bytes
        self.max_total_bytes = max_total_bytes
        self.total_bytes = 0

    def consume(self, size: int, label: str) -> None:
        if size > self.max_response_bytes:
            fail("bounds", f"{label}: response/input exceeds maxResponseBytes ({self.max_response_bytes})")
        if self.total_bytes + size > self.max_total_bytes:
            fail("bounds", f"{label}: cumulative input exceeds maxTotalInputBytes ({self.max_total_bytes})")
        self.total_bytes += size


class _RedirectBlockedError(Exception):
    pass


class _NoRedirectHandler(urllib.request.HTTPRedirectHandler):
    def redirect_request(self, req, fp, code, msg, headers, newurl):
        raise _RedirectBlockedError(f"HTTP redirect ({code}) blocked for security")


def _validate_next_url(remote_url: str, next_url: str) -> str:
    base_parsed = urlsplit(remote_url)
    if next_url.startswith("/"):
        candidate = f"https://{base_parsed.netloc}{next_url}"
    else:
        candidate = next_url
    next_parsed = urlsplit(candidate)
    if next_parsed.scheme != "https":
        fail("security", "pagination next URL downgraded off https://")
    if "@" in next_parsed.netloc or next_parsed.username is not None or next_parsed.password is not None:
        fail("security", "pagination next URL contains forbidden userinfo")
    if next_parsed.netloc.lower() != base_parsed.netloc.lower():
        fail("security", "pagination next URL points to a different origin")
    base_prefix = base_parsed.path.rstrip("/")
    if base_prefix and not next_parsed.path.startswith(base_prefix + "/"):
        fail("security", "pagination next URL escapes remote base path")
    return candidate


def _parse_link_next(headers: dict[str, str]) -> str | None:
    link_val = headers.get("link")
    if not link_val:
        return None
    for part in link_val.split(","):
        segments = [s.strip() for s in part.split(";")]
        if not segments:
            continue
        url_part = segments[0]
        if not (url_part.startswith("<") and url_part.endswith(">")):
            continue
        is_next = any(
            seg.lower().replace(" ", "") in {'rel="next"', "rel='next'", "rel=next"}
            for seg in segments[1:]
        )
        if is_next:
            return url_part[1:-1]
    return None


def _extract_pagination_meta(
    payload: Any,
    headers: dict[str, str],
    page_size: int,
    label: str,
) -> tuple[list[Any], dict[str, Any]]:
    if isinstance(payload, list):
        items = payload
        obj: dict[str, Any] = {}
    elif isinstance(payload, dict):
        assert_no_credentials(payload, label)
        obj = payload
        raw_items = None
        for key in ("results", "items", "packages", "references"):
            if key in obj:
                raw_items = obj[key]
                break
        if raw_items is None:
            fail("metadata", f"{label}: search response missing results/items list")
        if not isinstance(raw_items, list):
            fail("metadata", f"{label}: search results must be a list")
        items = raw_items
    else:
        fail("metadata", f"{label}: search response must be a JSON object or array")

    total = None
    for key in ("total", "totalCount", "total_count"):
        if key in obj and obj[key] is not None:
            if not nonnegative(obj[key]):
                fail("metadata", f"{label}: invalid non-negative {key}")
            total = obj[key]
            break
    if total is None and "x-total-count" in headers:
        raw_total = headers["x-total-count"].strip()
        if raw_total.isdigit():
            total = int(raw_total)

    truncated = bool(
        obj.get("truncated") is True
        or obj.get("incomplete") is True
        or obj.get("partial") is True
        or headers.get("x-truncated", "").strip().lower() in {"1", "true", "yes"}
    )
    has_more = None
    for key in ("hasMore", "has_more"):
        if key in obj and obj[key] is not None:
            if not isinstance(obj[key], bool):
                fail("metadata", f"{label}: {key} must be a boolean")
            has_more = obj[key]
            break

    next_cursor = None
    for key in ("nextCursor", "next_cursor", "cursor"):
        val = obj.get(key)
        if isinstance(val, str) and val:
            next_cursor = val
            break
    if next_cursor is None and headers.get("x-conan-next-cursor"):
        next_cursor = headers["x-conan-next-cursor"].strip() or None

    next_url = None
    for key in ("next", "nextUrl", "next_url"):
        val = obj.get(key)
        if isinstance(val, str) and val:
            next_url = val
            break
    if next_url is None:
        next_url = _parse_link_next(headers)

    next_page = None
    for key in ("nextPage", "next_page"):
        val = obj.get(key)
        if isinstance(val, int) and not isinstance(val, bool) and val > 0:
            next_page = val
            break

    enum_complete = obj.get("enumerationComplete") is True or obj.get("complete") is True

    if has_more is None and (next_cursor is not None or next_url is not None or next_page is not None):
        has_more = True

    return items, {
        "total": total,
        "truncated": truncated,
        "hasMore": has_more,
        "nextCursor": next_cursor,
        "nextUrl": next_url,
        "nextPage": next_page,
        "enumerationComplete": enum_complete,
        "pageSizeHint": page_size,
    }


class ConanRemoteHttpClient:
    """Bounded, credential-free HTTPS client for Conan Remote REST v2."""

    def __init__(
        self,
        remote_url: str,
        bounds: dict[str, int],
        budget: InputBudget,
        *,
        sleep_fn: Callable[[float], None] = time.sleep,
    ) -> None:
        self.remote_url = validate_remote_url(remote_url)
        self.bounds = bounds
        self.budget = budget
        self.sleep_fn = sleep_fn
        self.retries_performed = 0
        self.exhausted_retries = 0
        self.ssl_context = ssl.create_default_context()
        self.opener = urllib.request.build_opener(
            urllib.request.HTTPSHandler(context=self.ssl_context),
            _NoRedirectHandler(),
        )

    def _compute_retry_delay_ms(self, attempt: int, headers: dict[str, str]) -> int:
        delay_ms = min(
            self.bounds["retryBackoffMs"] * (2 ** attempt),
            self.bounds["maxRetryDelayMs"],
        )
        retry_after = headers.get("retry-after", "").strip()
        if retry_after.isdigit():
            delay_ms = min(max(delay_ms, int(retry_after) * 1000), self.bounds["maxRetryDelayMs"])
        return delay_ms

    def _read_bounded(self, resp: Any, label: str) -> bytes:
        chunks: list[bytes] = []
        total = 0
        max_resp = self.bounds["maxResponseBytes"]
        while True:
            chunk = resp.read(65536)
            if not chunk:
                break
            total += len(chunk)
            if total > max_resp:
                fail("bounds", f"{label}: response exceeds maxResponseBytes ({max_resp})")
            chunks.append(chunk)
        data = b"".join(chunks)
        self.budget.consume(len(data), label)
        return data

    def request(self, full_url: str, *, accept: str = "application/json", label: str = "remote") -> dict[str, Any]:
        parsed = urlsplit(full_url)
        if parsed.scheme != "https" or "@" in parsed.netloc:
            fail("security", f"{label}: invalid remote request URL")

        max_retries = self.bounds["maxRetries"]
        timeout_s = self.bounds["requestTimeoutS"]

        for attempt in range(max_retries + 1):
            req = urllib.request.Request(
                full_url,
                headers={
                    "Accept": accept,
                    "User-Agent": "cx-conan-remote-catalog/1",
                },
                method="GET",
            )
            try:
                with self.opener.open(req, timeout=timeout_s) as resp:
                    headers = {
                        str(k).lower(): clean_text(str(v))
                        for k, v in resp.headers.items()
                        if str(k).lower() not in {"set-cookie", "authorization", "proxy-authorization"}
                    }
                    body = self._read_bounded(resp, label)
                    return {
                        "ok": True,
                        "status": int(getattr(resp, "status", 200)),
                        "headers": headers,
                        "body": body,
                    }
            except _RedirectBlockedError as exc:
                return {
                    "ok": False,
                    "status": 302,
                    "headers": {},
                    "code": "redirect_blocked",
                    "message": str(exc),
                }
            except HTTPError as exc:
                status = int(exc.code)
                headers = {
                    str(k).lower(): clean_text(str(v))
                    for k, v in (exc.headers.items() if exc.headers else [])
                    if str(k).lower() not in {"set-cookie", "authorization", "proxy-authorization"}
                }
                if status in TRANSIENT_HTTP_STATUSES and attempt < max_retries:
                    delay_ms = self._compute_retry_delay_ms(attempt, headers)
                    self.retries_performed += 1
                    if delay_ms > 0:
                        self.sleep_fn(delay_ms / 1000.0)
                    continue
                if status in TRANSIENT_HTTP_STATUSES:
                    self.exhausted_retries += 1
                return {
                    "ok": False,
                    "status": status,
                    "headers": headers,
                    "code": f"http_{status}",
                    "message": clean_text(str(exc.reason or f"HTTP {status}")),
                }
            except (URLError, TimeoutError, http.client.HTTPException, OSError) as exc:
                if attempt < max_retries:
                    delay_ms = self._compute_retry_delay_ms(attempt, {})
                    self.retries_performed += 1
                    if delay_ms > 0:
                        self.sleep_fn(delay_ms / 1000.0)
                    continue
                self.exhausted_retries += 1
                return {
                    "ok": False,
                    "status": None,
                    "headers": {},
                    "code": "transport_error",
                    "message": clean_text(str(exc)),
                }
        return {
            "ok": False,
            "status": None,
            "headers": {},
            "code": "transport_error",
            "message": "retry loop terminated unexpectedly",
        }

    def ping(self) -> dict[str, Any]:
        res = self.request(f"{self.remote_url}/v2/ping", label="v2/ping")
        caps_raw = res.get("headers", {}).get("x-conan-server-capabilities", "")
        caps = sorted({c.strip().lower() for c in caps_raw.split(",") if c.strip()})
        res["capabilities"] = caps
        return res

    def search_page(
        self,
        query: str,
        *,
        pagination_mode: str,
        page_size: int,
        page_index: int,
        cursor: str | None,
        offset: int,
        next_url: str | None,
    ) -> dict[str, Any]:
        if next_url is not None:
            url = _validate_next_url(self.remote_url, next_url)
        else:
            params: dict[str, Any] = {"q": query}
            if pagination_mode == "cursor":
                params["limit"] = page_size
                if cursor is not None:
                    params["cursor"] = cursor
            elif pagination_mode == "offset":
                params["limit"] = page_size
                params["offset"] = offset
            elif pagination_mode == "page":
                params["page"] = page_index + 1
                params["page_size"] = page_size
            elif cursor is not None:
                params["cursor"] = cursor
            url = f"{self.remote_url}/v2/conans/search?{urlencode(params)}"
        return self.request(url, label=f"search-page-{page_index}")

    def list_revisions(self, coord: dict[str, Any]) -> dict[str, Any]:
        n = quote(coord["name"], safe="")
        v = quote(coord["version"], safe="")
        u = quote(coord["v2PathUser"], safe="")
        c = quote(coord["v2PathChannel"], safe="")
        url = f"{self.remote_url}/v2/conans/{n}/{v}/{u}/{c}/revisions"
        return self.request(url, label=f"revisions:{coord['canonical']}")

    def get_recipe_file(self, coord: dict[str, Any], revision: str, filename: str) -> dict[str, Any]:
        n = quote(coord["name"], safe="")
        v = quote(coord["version"], safe="")
        u = quote(coord["v2PathUser"], safe="")
        c = quote(coord["v2PathChannel"], safe="")
        r = quote(revision, safe="")
        f = quote(filename, safe="")
        url = f"{self.remote_url}/v2/conans/{n}/{v}/{u}/{c}/revisions/{r}/files/{f}"
        return self.request(url, accept="text/plain, application/octet-stream", label=f"{coord['canonical']}#{revision}/{filename}")


def _resolve_safe_child(root: Path, rel: str, label: str) -> Path:
    if not isinstance(rel, str) or not rel or "\x00" in rel:
        fail("arguments", f"{label}: invalid relative path")
    rel_path = Path(rel)
    if rel_path.is_absolute() or ".." in rel_path.parts:
        fail("security", f"{label}: path escapes export directory")
    candidate = root / rel_path
    if candidate.is_symlink():
        fail("security", f"{label}: symlinks inside export directory are forbidden")
    try:
        resolved = candidate.resolve(strict=True)
        resolved.relative_to(root)
    except (OSError, ValueError) as exc:
        fail("input", f"{label}: unreadable or out-of-bounds path ({exc})")
    if not resolved.is_file():
        fail("input", f"{label}: expected regular file")
    return resolved


def _read_bounded_file(path: Path, budget: InputBudget, label: str) -> bytes:
    if path.is_symlink():
        fail("security", f"{label}: symlinked input file is forbidden")
    size = path.stat().st_size
    if size > budget.max_response_bytes:
        fail("bounds", f"{label}: file exceeds maxResponseBytes")
    with path.open("rb") as fh:
        data = fh.read(budget.max_response_bytes + 1)
    budget.consume(len(data), label)
    return data


def _publish_collection(output: Path, payload: dict[str, bytes]) -> bool:
    if output.is_symlink():
        fail("security", "output directory cannot be a symlink")
    if output.exists() and not output.is_dir():
        fail("io", "output path exists and is not a directory")

    if output.exists():
        unchanged = True
        for name, expected in payload.items():
            target = output / name
            if target.is_symlink() or not target.is_file():
                unchanged = False
                break
            if target.stat().st_size != len(expected) or target.read_bytes() != expected:
                unchanged = False
                break
        if unchanged:
            return False

    output.mkdir(parents=True, exist_ok=True)
    created_temps: list[Path] = []
    try:
        for name, content in payload.items():
            with tempfile.NamedTemporaryFile(
                mode="wb",
                dir=output,
                prefix=f".{name}.",
                suffix=".tmp",
                delete=False,
            ) as tmp:
                tmp_path = Path(tmp.name)
                created_temps.append(tmp_path)
                tmp.write(content)
                tmp.flush()
            os.replace(tmp_path, output / name)
            created_temps.remove(tmp_path)
    finally:
        for leftover in created_temps:
            try:
                leftover.unlink(missing_ok=True)
            except OSError:
                pass
    return True


def _record_failure(
    failures: list[dict[str, Any]],
    total_failures_ref: list[int],
    *,
    stage: str,
    code: str,
    message: str,
    reference: str | None = None,
) -> None:
    total_failures_ref[0] += 1
    if len(failures) < MAX_FAILURES_IN_REPORT:
        entry: dict[str, Any] = {
            "stage": stage,
            "code": code,
            "message": clean_text(message),
        }
        if reference is not None:
            entry["reference"] = reference
        failures.append(entry)


def _normalize_search_item(item: Any, label: str) -> dict[str, Any]:
    if isinstance(item, str):
        return {"coord": parse_conan_reference(item, label), "revisions": None, "recipeFiles": None, "binaryPackagesCount": None}
    if isinstance(item, dict):
        assert_no_credentials(item, label)
        ref_val = item.get("reference") or item.get("ref")
        if isinstance(ref_val, str):
            coord = parse_conan_reference(ref_val, label)
        else:
            name = check_conan_part(item.get("name"), f"{label}.name")
            version = check_conan_part(item.get("version"), f"{label}.version")
            user = check_conan_part(item["user"], f"{label}.user") if item.get("user") else None
            channel = check_conan_part(item["channel"], f"{label}.channel") if item.get("channel") else None
            if (user is None) != (channel is None):
                fail("metadata", f"{label}: user and channel must appear together")
            rev = check_conan_revision(item["revision"], f"{label}.revision") if item.get("revision") else None
            canonical = f"{name}/{version}" if user is None else f"{name}/{version}@{user}/{channel}"
            coord = {
                "name": name,
                "version": version,
                "user": user,
                "channel": channel,
                "revision": rev,
                "canonical": canonical,
                "v2PathUser": user if user is not None else "_",
                "v2PathChannel": channel if channel is not None else "_",
            }
        revisions = item.get("revisions")
        if revisions is not None and not isinstance(revisions, list):
            fail("metadata", f"{label}: revisions must be a list")
        recipe_files = item.get("recipeFiles")
        if recipe_files is not None and not isinstance(recipe_files, dict):
            fail("metadata", f"{label}: recipeFiles must be a mapping")
        bin_count = item.get("binaryPackagesCount")
        if bin_count is not None and not nonnegative(bin_count):
            fail("metadata", f"{label}: binaryPackagesCount must be non-negative")
        return {
            "coord": coord,
            "revisions": revisions,
            "recipeFiles": recipe_files,
            "binaryPackagesCount": bin_count,
        }
    fail("metadata", f"{label}: unsupported search item type")


def _load_export_inputs(
    export_dir: Path | None,
    export_manifest: Path | None,
    remote_url_arg: str | None,
    budget: InputBudget,
) -> dict[str, Any]:
    if export_manifest is not None:
        if export_manifest.is_symlink():
            fail("security", "export manifest cannot be a symlink")
        if not export_manifest.is_file():
            fail("input", "export manifest file does not exist")
        manifest_resolved = export_manifest.resolve(strict=True)
        root = export_dir.resolve(strict=True) if export_dir is not None else manifest_resolved.parent
        if export_dir is not None:
            if export_dir.is_symlink() or not export_dir.is_dir():
                fail("input", "export-dir must be a real directory")
            try:
                manifest_resolved.relative_to(root)
            except ValueError:
                fail("security", "export-manifest must reside inside export-dir")
        manifest_path = manifest_resolved
        input_mode = "export-manifest"
    else:
        assert export_dir is not None
        if export_dir.is_symlink() or not export_dir.is_dir():
            fail("input", "export-dir must be a real directory")
        root = export_dir.resolve(strict=True)
        candidate = root / "manifest.json"
        manifest_path = candidate if candidate.exists() else None
        if manifest_path is not None and manifest_path.is_symlink():
            fail("security", "manifest.json inside export-dir cannot be a symlink")
        input_mode = "export-dir"

    inputs_meta: list[dict[str, Any]] = []
    manifest: dict[str, Any] = {}
    if manifest_path is not None:
        raw = _read_bounded_file(manifest_path, budget, "export-manifest")
        parsed = parse_strict_json_bytes(raw, "export-manifest")
        if not isinstance(parsed, dict):
            fail("metadata", "export-manifest must be a JSON object")
        assert_no_credentials(parsed, "export-manifest")
        manifest = parsed
        inputs_meta.append({
            "path": str(manifest_path.relative_to(root)),
            "sha256": hashlib.sha256(raw).hexdigest(),
            "bytes": len(raw),
        })

    remote_info = manifest.get("remote") if isinstance(manifest.get("remote"), dict) else {}
    manifest_url = remote_info.get("url") or manifest.get("remoteUrl")
    if remote_url_arg is not None:
        remote_url = validate_remote_url(remote_url_arg, "--remote-url")
        if manifest_url is not None and validate_remote_url(manifest_url, "manifest.remote.url") != remote_url:
            fail("arguments", "--remote-url conflicts with export manifest remote URL")
    elif manifest_url is not None:
        remote_url = validate_remote_url(manifest_url, "manifest.remote.url")
    else:
        fail("arguments", "--remote-url is required when export manifest does not specify remote.url")

    page_payloads: list[tuple[str, Any]] = []
    if isinstance(manifest.get("searchPages"), list):
        for idx, rel in enumerate(manifest["searchPages"]):
            page_file = _resolve_safe_child(root, rel, f"searchPages[{idx}]")
            raw = _read_bounded_file(page_file, budget, rel)
            page_payloads.append((rel, parse_strict_json_bytes(raw, rel)))
            inputs_meta.append({
                "path": rel,
                "sha256": hashlib.sha256(raw).hexdigest(),
                "bytes": len(raw),
            })
    elif isinstance(manifest.get("pages"), list):
        for idx, page_obj in enumerate(manifest["pages"]):
            page_payloads.append((f"manifest.pages[{idx}]", page_obj))
    elif isinstance(manifest.get("references"), list):
        page_payloads.append((
            "manifest.references",
            {
                "results": manifest["references"],
                **(manifest.get("enumeration") if isinstance(manifest.get("enumeration"), dict) else {}),
            },
        ))
    elif manifest_path is None:
        search_pages_dir = root / "search_pages"
        if search_pages_dir.is_dir() and not search_pages_dir.is_symlink():
            files = sorted(
                p for p in search_pages_dir.iterdir()
                if p.suffix == ".json" and not p.is_symlink() and p.is_file()
            )
            for p in files:
                rel = str(p.relative_to(root))
                raw = _read_bounded_file(p, budget, rel)
                page_payloads.append((rel, parse_strict_json_bytes(raw, rel)))
                inputs_meta.append({"path": rel, "sha256": hashlib.sha256(raw).hexdigest(), "bytes": len(raw)})
        elif (root / "search.json").exists():
            p = _resolve_safe_child(root, "search.json", "search.json")
            raw = _read_bounded_file(p, budget, "search.json")
            page_payloads.append(("search.json", parse_strict_json_bytes(raw, "search.json")))
            inputs_meta.append({"path": "search.json", "sha256": hashlib.sha256(raw).hexdigest(), "bytes": len(raw)})
        else:
            fail("input", "no manifest.json, search.json, or search_pages/*.json found in export-dir")

    revisions_by_ref: dict[str, Any] = {}
    if isinstance(manifest.get("revisionsFile"), str):
        rev_file = _resolve_safe_child(root, manifest["revisionsFile"], "revisionsFile")
        raw = _read_bounded_file(rev_file, budget, manifest["revisionsFile"])
        rev_obj = parse_strict_json_bytes(raw, manifest["revisionsFile"])
        if not isinstance(rev_obj, dict):
            fail("metadata", "revisionsFile must contain a JSON object")
        assert_no_credentials(rev_obj, "revisionsFile")
        revisions_by_ref = rev_obj
        inputs_meta.append({"path": manifest["revisionsFile"], "sha256": hashlib.sha256(raw).hexdigest(), "bytes": len(raw)})
    elif isinstance(manifest.get("revisionsByRef"), dict):
        assert_no_credentials(manifest["revisionsByRef"], "revisionsByRef")
        revisions_by_ref = manifest["revisionsByRef"]
    elif (root / "revisions.json").exists():
        p = _resolve_safe_child(root, "revisions.json", "revisions.json")
        raw = _read_bounded_file(p, budget, "revisions.json")
        rev_obj = parse_strict_json_bytes(raw, "revisions.json")
        if not isinstance(rev_obj, dict):
            fail("metadata", "revisions.json must contain a JSON object")
        assert_no_credentials(rev_obj, "revisions.json")
        revisions_by_ref = rev_obj
        inputs_meta.append({"path": "revisions.json", "sha256": hashlib.sha256(raw).hexdigest(), "bytes": len(raw)})

    return {
        "inputMode": input_mode,
        "root": root,
        "remoteUrl": remote_url,
        "manifest": manifest,
        "pages": page_payloads,
        "revisionsByRef": revisions_by_ref,
        "inputsMeta": inputs_meta,
    }


def _parse_recipe_files_from_export(
    root: Path,
    rel_map: dict[str, Any],
    budget: InputBudget,
    inputs_meta: list[dict[str, Any]],
    seen_inputs: set[str],
    label: str,
) -> dict[str, Any]:
    out: dict[str, Any] = {}
    conanfile_rel = rel_map.get("conanfile.py") or rel_map.get("conanfile")
    if isinstance(conanfile_rel, str):
        p = _resolve_safe_child(root, conanfile_rel, f"{label}.conanfile.py")
        raw = _read_bounded_file(p, budget, conanfile_rel)
        if conanfile_rel not in seen_inputs:
            seen_inputs.add(conanfile_rel)
            inputs_meta.append({"path": conanfile_rel, "sha256": hashlib.sha256(raw).hexdigest(), "bytes": len(raw)})
        out["conanfile"] = extract_conanfile_static(raw, conanfile_rel)
    conandata_rel = rel_map.get("conandata.yml") or rel_map.get("conandata")
    if isinstance(conandata_rel, str):
        p = _resolve_safe_child(root, conandata_rel, f"{label}.conandata.yml")
        raw = _read_bounded_file(p, budget, conandata_rel)
        if conandata_rel not in seen_inputs:
            seen_inputs.add(conandata_rel)
            inputs_meta.append({"path": conandata_rel, "sha256": hashlib.sha256(raw).hexdigest(), "bytes": len(raw)})
        out["conandata"] = extract_conandata_static(raw, conandata_rel)
    return out


def collect(
    out_dir: str | Path,
    *,
    remote_url: str | None = None,
    registry: str = "conan-remote",
    export_dir: str | Path | None = None,
    export_manifest: str | Path | None = None,
    live: bool = False,
    query: str = "*",
    pagination_mode: str = "auto",
    skip_revisions: bool = False,
    fetch_recipe_files: bool = False,
    skip_recipe_files: bool = False,
    require_complete: bool = False,
    fail_on_blocked: bool = False,
    bounds: dict[str, Any] | None = None,
    http_client: ConanRemoteHttpClient | None = None,
) -> dict[str, Any]:
    output = Path(out_dir)
    checked_registry = check_registry(registry, "--registry")
    checked_query = validate_search_query(query)
    if pagination_mode not in {"auto", "cursor", "offset", "page"}:
        fail("arguments", f"unsupported pagination mode: {pagination_mode}")
    checked_bounds = validate_bounds(bounds)
    budget = InputBudget(checked_bounds["maxResponseBytes"], checked_bounds["maxTotalInputBytes"])

    use_export = export_dir is not None or export_manifest is not None
    if use_export and live:
        fail("arguments", "--live cannot be combined with --export-dir or --export-manifest")
    if not use_export and not live:
        fail(
            "network_disabled",
            "Live remote collection is disabled by default; pass --export-dir/--export-manifest for offline snapshot ingestion or --live to enable bounded HTTPS requests without credentials",
        )

    failures: list[dict[str, Any]] = []
    total_failures_ref = [0]
    limitations: set[str] = set()
    limits_hit: set[str] = set()
    page_summaries: list[dict[str, Any]] = []
    inputs_meta: list[dict[str, Any]] = []
    seen_inputs: set[str] = set()
    capabilities: list[str] = []

    if checked_query != "*":
        limitations.add("filtered_search_query")

    blocked_reason: str | None = None
    search_truncated = False
    total_reported: int | None = None
    last_has_more: bool | None = None
    last_enum_complete = False
    retries_performed = 0
    exhausted_retries = 0

    discovered_items: dict[str, dict[str, Any]] = {}
    ordered_refs: list[str] = []
    unique_packages: set[str] = set()
    unique_versions: set[tuple[str, str]] = set()
    revisions_by_ref: dict[str, Any] = {}
    export_root: Path | None = None
    client: ConanRemoteHttpClient | None = None

    if use_export:
        loaded = _load_export_inputs(
            Path(export_dir) if export_dir is not None else None,
            Path(export_manifest) if export_manifest is not None else None,
            remote_url,
            budget,
        )
        input_mode = loaded["inputMode"]
        resolved_remote_url = loaded["remoteUrl"]
        export_root = loaded["root"]
        manifest = loaded["manifest"]
        inputs_meta.extend(loaded["inputsMeta"])
        seen_inputs.update(item["path"] for item in inputs_meta)
        revisions_by_ref = loaded["revisionsByRef"]

        enum_info = manifest.get("enumeration") if isinstance(manifest.get("enumeration"), dict) else {}
        remote_info = manifest.get("remote") if isinstance(manifest.get("remote"), dict) else {}
        if isinstance(remote_info.get("capabilities"), list):
            capabilities = sorted(str(c).lower() for c in remote_info["capabilities"])
        if nonnegative(manifest.get("retriesPerformed")):
            retries_performed = int(manifest["retriesPerformed"])
        if nonnegative(manifest.get("exhaustedRetries")):
            exhausted_retries = int(manifest["exhaustedRetries"])
            if exhausted_retries > 0:
                limitations.add("retries_exhausted")
        if isinstance(manifest.get("failures"), list):
            for f_item in manifest["failures"]:
                if isinstance(f_item, dict):
                    _record_failure(
                        failures,
                        total_failures_ref,
                        stage=str(f_item.get("stage", "export")),
                        code=str(f_item.get("code", "upstream_error")),
                        message=str(f_item.get("message", "upstream failure recorded in export")),
                        reference=f_item.get("reference") if isinstance(f_item.get("reference"), str) else None,
                    )

        if enum_info.get("status") == "blocked":
            blocked_reason = str(enum_info.get("blockedReason") or "remote_enumeration_blocked")
            limitations.add(blocked_reason)
        if enum_info.get("truncated") is True:
            search_truncated = True
            limits_hit.add("search_results_truncated")
            limitations.add("search_results_truncated")
        if enum_info.get("enumerationComplete") is True:
            last_enum_complete = True
        if nonnegative(enum_info.get("total")):
            total_reported = int(enum_info["total"])
        if isinstance(enum_info.get("nextCursor"), str) and enum_info["nextCursor"]:
            last_has_more = True
            limitations.add("unfollowed_next_cursor")
        if isinstance(enum_info.get("query"), str) and enum_info["query"] != checked_query:
            if enum_info["query"] != "*":
                limitations.add("filtered_search_query")

        pages = loaded["pages"]
        for page_index, (page_label, page_payload) in enumerate(pages):
            if page_index >= checked_bounds["maxPages"]:
                limits_hit.add("max_pages_reached")
                limitations.add("max_pages_reached")
                last_has_more = True
                break
            items, meta = _extract_pagination_meta(
                page_payload,
                {},
                checked_bounds["pageSize"],
                page_label,
            )
            if meta["truncated"]:
                search_truncated = True
                limits_hit.add("search_results_truncated")
                limitations.add("search_results_truncated")
            if meta["total"] is not None:
                total_reported = meta["total"]
            if meta["enumerationComplete"]:
                last_enum_complete = True
            last_has_more = meta["hasMore"]

            page_summaries.append({
                "pageIndex": page_index,
                "source": page_label,
                "itemCount": len(items),
                "hasMore": meta["hasMore"],
                "truncated": meta["truncated"],
                "totalReported": meta["total"],
            })

            for idx, item in enumerate(items):
                norm = _normalize_search_item(item, f"{page_label}[{idx}]")
                coord = norm["coord"]
                key = coord["canonical"]
                if key not in discovered_items:
                    if len(unique_packages | {coord["name"]}) > checked_bounds["maxPackages"]:
                        limits_hit.add("max_packages_reached")
                        limitations.add("max_packages_reached")
                        break
                    if len(unique_versions | {(coord["name"], coord["version"])}) > checked_bounds["maxVersions"]:
                        limits_hit.add("max_versions_reached")
                        limitations.add("max_versions_reached")
                        break
                    unique_packages.add(coord["name"])
                    unique_versions.add((coord["name"], coord["version"]))
                    discovered_items[key] = norm
                    ordered_refs.append(key)
            if "max_packages_reached" in limits_hit or "max_versions_reached" in limits_hit:
                break

        if enum_info.get("status") == "partial" and not limits_hit and not search_truncated:
            limitations.add("export_marked_partial")
    else:
        assert remote_url is not None
        input_mode = "live-remote"
        resolved_remote_url = validate_remote_url(remote_url, "--remote-url")
        client = http_client or ConanRemoteHttpClient(resolved_remote_url, checked_bounds, budget)

        ping_res = client.ping()
        if ping_res.get("ok"):
            capabilities = ping_res.get("capabilities", [])
        else:
            status = ping_res.get("status")
            if status in {401, 403}:
                blocked_reason = f"ping_http_{status}"
                limitations.add("remote_auth_blocked")
                _record_failure(
                    failures,
                    total_failures_ref,
                    stage="ping",
                    code=ping_res.get("code", "blocked"),
                    message=ping_res.get("message", "ping unauthorized"),
                )
            elif status in {404, 405, 501}:
                limitations.add("ping_unsupported")
            else:
                limitations.add("ping_failed")
                _record_failure(
                    failures,
                    total_failures_ref,
                    stage="ping",
                    code=ping_res.get("code", "ping_error"),
                    message=ping_res.get("message", "ping failed"),
                )

        if blocked_reason is None:
            cursor: str | None = None
            next_url: str | None = None
            offset = 0
            seen_cursors: set[str] = set()
            page_index = 0

            while True:
                if page_index >= checked_bounds["maxPages"]:
                    limits_hit.add("max_pages_reached")
                    limitations.add("max_pages_reached")
                    last_has_more = True
                    break

                page_res = client.search_page(
                    checked_query,
                    pagination_mode=pagination_mode,
                    page_size=checked_bounds["pageSize"],
                    page_index=page_index,
                    cursor=cursor,
                    offset=offset,
                    next_url=next_url,
                )
                if not page_res.get("ok"):
                    status = page_res.get("status")
                    _record_failure(
                        failures,
                        total_failures_ref,
                        stage="search",
                        code=page_res.get("code", "search_error"),
                        message=page_res.get("message", "search request failed"),
                    )
                    if page_index == 0 and (status in BLOCKING_HTTP_STATUSES or not discovered_items):
                        blocked_reason = page_res.get("code", "search_blocked")
                        limitations.add("search_endpoint_blocked")
                    else:
                        limitations.add("search_pagination_interrupted")
                        last_has_more = True
                    break

                payload_obj = parse_strict_json_bytes(page_res["body"], f"search-page-{page_index}")
                items, meta = _extract_pagination_meta(
                    payload_obj,
                    page_res.get("headers", {}),
                    checked_bounds["pageSize"],
                    f"search-page-{page_index}",
                )
                if meta["truncated"]:
                    search_truncated = True
                    limits_hit.add("search_results_truncated")
                    limitations.add("search_results_truncated")
                if meta["total"] is not None:
                    total_reported = meta["total"]
                if meta["enumerationComplete"]:
                    last_enum_complete = True
                last_has_more = meta["hasMore"]

                page_summaries.append({
                    "pageIndex": page_index,
                    "itemCount": len(items),
                    "hasMore": meta["hasMore"],
                    "truncated": meta["truncated"],
                    "totalReported": meta["total"],
                    "sha256": hashlib.sha256(page_res["body"]).hexdigest(),
                })

                hit_cap = False
                for idx, item in enumerate(items):
                    norm = _normalize_search_item(item, f"search-page-{page_index}[{idx}]")
                    coord = norm["coord"]
                    key = coord["canonical"]
                    if key not in discovered_items:
                        if len(unique_packages | {coord["name"]}) > checked_bounds["maxPackages"]:
                            limits_hit.add("max_packages_reached")
                            limitations.add("max_packages_reached")
                            hit_cap = True
                            break
                        if len(unique_versions | {(coord["name"], coord["version"])}) > checked_bounds["maxVersions"]:
                            limits_hit.add("max_versions_reached")
                            limitations.add("max_versions_reached")
                            hit_cap = True
                            break
                        unique_packages.add(coord["name"])
                        unique_versions.add((coord["name"], coord["version"]))
                        discovered_items[key] = norm
                        ordered_refs.append(key)
                if hit_cap:
                    last_has_more = True
                    break

                next_cursor = meta["nextCursor"]
                next_link = meta["nextUrl"]
                if next_link is not None:
                    marker = f"url:{next_link}"
                    if marker in seen_cursors:
                        limitations.add("pagination_loop_detected")
                        last_has_more = True
                        break
                    seen_cursors.add(marker)
                    next_url = next_link
                    cursor = None
                elif next_cursor is not None:
                    marker = f"cursor:{next_cursor}"
                    if marker in seen_cursors:
                        limitations.add("pagination_loop_detected")
                        last_has_more = True
                        break
                    seen_cursors.add(marker)
                    cursor = next_cursor
                    next_url = None
                elif pagination_mode == "offset":
                    if not items or len(items) < checked_bounds["pageSize"] or meta["hasMore"] is False:
                        last_has_more = False
                        break
                    offset += len(items)
                elif pagination_mode == "page":
                    if not items or len(items) < checked_bounds["pageSize"] or meta["hasMore"] is False:
                        last_has_more = False
                        break
                else:
                    break

                page_index += 1

        retries_performed = client.retries_performed
        exhausted_retries = client.exhausted_retries
        if exhausted_retries > 0:
            limitations.add("retries_exhausted")

    records: list[dict[str, Any]] = []
    package_summary: dict[str, dict[str, Any]] = {}
    revisions_collected = 0
    recipes_parsed_static = 0
    dynamic_recipes = 0
    revision_auth_blocked = 0

    for key in sorted(ordered_refs):
        item = discovered_items[key]
        coord = item["coord"]
        pkg_entry = package_summary.setdefault(
            coord["name"],
            {
                "format": "cx-conan-remote-package/1",
                "name": coord["name"],
                "versions": set(),
                "references": set(),
                "revisionsCount": 0,
                "recordsCount": 0,
                "failuresCount": 0,
            },
        )
        pkg_entry["versions"].add(coord["version"])
        pkg_entry["references"].add(coord["canonical"])

        rev_entries: list[dict[str, Any]] = []
        if item["revisions"] is not None:
            rev_entries = item["revisions"]
        elif key in revisions_by_ref:
            val = revisions_by_ref[key]
            if isinstance(val, dict) and isinstance(val.get("revisions"), list):
                rev_entries = val["revisions"]
            elif isinstance(val, list):
                rev_entries = val
            else:
                fail("metadata", f"revisions for {key} must be a list or mapping with 'revisions'")
        elif coord["revision"] is not None:
            rev_entries = [{"revision": coord["revision"]}]
        elif not skip_revisions and client is not None:
            rev_res = client.list_revisions(coord)
            if rev_res.get("ok"):
                rev_payload = parse_strict_json_bytes(rev_res["body"], f"revisions:{key}")
                if not isinstance(rev_payload, dict) or not isinstance(rev_payload.get("revisions"), list):
                    _record_failure(
                        failures,
                        total_failures_ref,
                        stage="revisions",
                        code="invalid_revisions_payload",
                        message="expected JSON object with 'revisions' list",
                        reference=key,
                    )
                    pkg_entry["failuresCount"] += 1
                    limitations.add("incomplete_revision_enumeration")
                else:
                    assert_no_credentials(rev_payload, f"revisions:{key}")
                    rev_entries = rev_payload["revisions"]
            else:
                status = rev_res.get("status")
                _record_failure(
                    failures,
                    total_failures_ref,
                    stage="revisions",
                    code=rev_res.get("code", "revisions_error"),
                    message=rev_res.get("message", "failed to list revisions"),
                    reference=key,
                )
                pkg_entry["failuresCount"] += 1
                if status in {401, 403}:
                    revision_auth_blocked += 1
                    limitations.add("revision_auth_blocked")
                else:
                    limitations.add("incomplete_revision_enumeration")
        elif skip_revisions:
            limitations.add("revisions_skipped")

        if not rev_entries:
            rev_entries = [{"revision": None}]
        else:
            normalized_revs = []
            for r_idx, r_item in enumerate(rev_entries):
                if isinstance(r_item, str):
                    normalized_revs.append({"revision": check_conan_revision(r_item, f"{key}.revisions[{r_idx}]")})
                elif isinstance(r_item, dict):
                    assert_no_credentials(r_item, f"{key}.revisions[{r_idx}]")
                    rev_id = check_conan_revision(r_item.get("revision"), f"{key}.revisions[{r_idx}].revision")
                    normalized_revs.append({
                        "revision": rev_id,
                        "time": clean_text(str(r_item["time"])) if r_item.get("time") is not None else None,
                        "recipeFiles": r_item.get("recipeFiles"),
                        "binaryPackagesCount": r_item.get("binaryPackagesCount"),
                    })
                else:
                    fail("metadata", f"{key}: invalid revision entry")
            rev_entries = sorted(normalized_revs, key=lambda r: r["revision"] or "")

        for r_entry in rev_entries:
            if len(records) >= checked_bounds["maxRecords"]:
                limits_hit.add("max_records_reached")
                limitations.add("max_records_reached")
                break
            rev_id = r_entry.get("revision")
            if rev_id is not None:
                if revisions_collected >= checked_bounds["maxRevisions"]:
                    limits_hit.add("max_revisions_reached")
                    limitations.add("max_revisions_reached")
                    break
                revisions_collected += 1
                pkg_entry["revisionsCount"] += 1

            recipe_meta: dict[str, Any] = {}
            if not skip_recipe_files:
                rel_files = r_entry.get("recipeFiles") or item.get("recipeFiles")
                if export_root is not None and isinstance(rel_files, dict) and rel_files:
                    try:
                        recipe_meta = _parse_recipe_files_from_export(
                            export_root,
                            rel_files,
                            budget,
                            inputs_meta,
                            seen_inputs,
                            key,
                        )
                    except Error as exc:
                        _record_failure(
                            failures,
                            total_failures_ref,
                            stage="recipe_static",
                            code=exc.code,
                            message=str(exc),
                            reference=f"{key}#{rev_id}" if rev_id else key,
                        )
                        pkg_entry["failuresCount"] += 1
                        limitations.add("recipe_static_parse_failures")
                elif fetch_recipe_files and client is not None and rev_id is not None:
                    for fname, parser_key in (("conanfile.py", "conanfile"), ("conandata.yml", "conandata")):
                        f_res = client.get_recipe_file(coord, rev_id, fname)
                        if f_res.get("ok"):
                            try:
                                if parser_key == "conanfile":
                                    recipe_meta[parser_key] = extract_conanfile_static(f_res["body"], f"{key}#{rev_id}/{fname}")
                                else:
                                    recipe_meta[parser_key] = extract_conandata_static(f_res["body"], f"{key}#{rev_id}/{fname}")
                            except Error as exc:
                                _record_failure(
                                    failures,
                                    total_failures_ref,
                                    stage="recipe_static",
                                    code=exc.code,
                                    message=str(exc),
                                    reference=f"{key}#{rev_id}",
                                )
                                pkg_entry["failuresCount"] += 1
                                limitations.add("recipe_static_parse_failures")
                        elif f_res.get("status") != 404:
                            _record_failure(
                                failures,
                                total_failures_ref,
                                stage="recipe_fetch",
                                code=f_res.get("code", "recipe_fetch_error"),
                                message=f_res.get("message", f"failed to fetch {fname}"),
                                reference=f"{key}#{rev_id}",
                            )
                            pkg_entry["failuresCount"] += 1
                            limitations.add("incomplete_recipe_files")

            if "conanfile" in recipe_meta:
                recipes_parsed_static += 1
                if recipe_meta["conanfile"].get("dynamic"):
                    dynamic_recipes += 1

            rec_completeness = "complete" if (rev_id is not None and not skip_revisions) else "partial"
            if failures and pkg_entry["failuresCount"] > 0:
                rec_completeness = "partial"

            record = {
                "format": "cx-conan-remote-record/1",
                "provider": "conan-remote",
                "registry": checked_registry,
                "remoteUrl": resolved_remote_url,
                "coordinate": {
                    "name": coord["name"],
                    "version": coord["version"],
                    "user": coord["user"],
                    "channel": coord["channel"],
                    "revision": rev_id,
                    "canonical": coord["canonical"],
                },
                "timestamp": r_entry.get("time"),
                "binaryPackagesCount": r_entry.get("binaryPackagesCount", item.get("binaryPackagesCount")),
                "recipe": recipe_meta or None,
                "completeness": rec_completeness,
            }
            records.append(record)
            pkg_entry["recordsCount"] += 1
        if "max_records_reached" in limits_hit or "max_revisions_reached" in limits_hit:
            break

    if client is not None:
        retries_performed = client.retries_performed
        exhausted_retries = client.exhausted_retries
        if exhausted_retries > 0:
            limitations.add("retries_exhausted")

    if total_reported is not None and len(ordered_refs) < total_reported:
        limits_hit.add("total_count_mismatch")
        limitations.add("total_count_mismatch")

    if (
        blocked_reason is None
        and len(ordered_refs) > 0
        and revision_auth_blocked == len(ordered_refs)
    ):
        blocked_reason = "all_recipe_revisions_auth_blocked"

    has_completeness_proof = (
        last_enum_complete
        or (total_reported is not None and len(ordered_refs) == total_reported and not search_truncated and last_has_more is not True)
        or (last_has_more is False and not search_truncated)
    )
    if blocked_reason is None and not has_completeness_proof:
        limitations.add("unverified_search_completeness")

    if blocked_reason is not None:
        coverage_status = "blocked"
    elif (
        search_truncated
        or bool(limits_hit)
        or last_has_more is True
        or exhausted_retries > 0
        or total_failures_ref[0] > 0
        or checked_query != "*"
        or skip_revisions
        or "unverified_search_completeness" in limitations
        or "export_marked_partial" in limitations
        or "pagination_loop_detected" in limitations
        or "search_pagination_interrupted" in limitations
        or "incomplete_revision_enumeration" in limitations
        or "revision_auth_blocked" in limitations
    ):
        coverage_status = "partial"
    else:
        coverage_status = "complete"

    coverage = {
        "status": coverage_status,
        "complete": coverage_status == "complete",
        "enumerationMode": "blocked" if coverage_status == "blocked" else ("full_remote_index" if coverage_status == "complete" else "partial_remote_index"),
        "truncated": search_truncated,
        "blockedReason": blocked_reason,
        "searchPattern": checked_query,
        "pagesFetched": len(page_summaries),
        "totalReported": total_reported,
        "packagesDiscovered": len(unique_packages),
        "referencesCollected": len(ordered_refs),
        "revisionsCollected": revisions_collected,
        "retryCount": retries_performed,
        "exhaustedRetries": exhausted_retries,
        "limitsHit": sorted(limits_hit),
    }

    if require_complete and coverage_status != "complete":
        fail(
            "coverage",
            f"collection coverage is '{coverage_status}' (limitations: {', '.join(sorted(limitations)) or 'none'})",
        )
    if fail_on_blocked and coverage_status == "blocked":
        fail(
            "blocked",
            f"remote enumeration blocked ({blocked_reason or 'unknown'})",
        )

    record_lines: list[bytes] = []
    for rec in records:
        line = catalog.canonical_json_bytes(rec)
        if len(line) > checked_bounds["maxRecordBytes"]:
            fail("bounds", f"record for {rec['coordinate']['canonical']} exceeds maxRecordBytes")
        record_lines.append(line)
    records_jsonl = b"\n".join(record_lines) + (b"\n" if record_lines else b"")

    package_lines: list[bytes] = []
    for name in sorted(package_summary):
        entry = dict(package_summary[name])
        entry["versions"] = sorted(entry["versions"])
        entry["references"] = sorted(entry["references"])
        package_lines.append(catalog.canonical_json_bytes(entry))
    packages_jsonl = b"\n".join(package_lines) + (b"\n" if package_lines else b"")

    payload = {
        "records.jsonl": records_jsonl,
        "packages.jsonl": packages_jsonl,
    }

    sorted_limitations = sorted(limitations)
    counts = {
        "pagesFetched": len(page_summaries),
        "totalReported": total_reported,
        "packagesUnique": len(unique_packages),
        "versionsUnique": len(unique_versions),
        "referencesCollected": len(ordered_refs),
        "revisionsCollected": revisions_collected,
        "records": len(records),
        "recipesParsedStatic": recipes_parsed_static,
        "dynamicRecipes": dynamic_recipes,
        "failures": total_failures_ref[0],
        "retriesPerformed": retries_performed,
        "exhaustedRetries": exhausted_retries,
        "readInputBytes": budget.total_bytes,
    }

    report: dict[str, Any] = {
        "format": "cx-conan-remote-collection/1",
        "schema": 1,
        "inputMode": input_mode,
        "remoteUrl": resolved_remote_url,
        "registry": checked_registry,
        "query": checked_query,
        "paginationMode": pagination_mode,
        "capabilities": capabilities,
        "bounds": checked_bounds,
        "coverage": coverage,
        "limitations": sorted_limitations,
        "counts": counts,
        "pages": page_summaries,
        "failures": failures,
        "inputs": sorted(inputs_meta, key=lambda item: item["path"]),
        "files": {
            key: {"sha256": hashlib.sha256(value).hexdigest(), "bytes": len(value)}
            for key, value in payload.items()
        },
    }
    report["collectionId"] = hashlib.sha256(catalog.canonical_json_bytes(report)).hexdigest()
    payload["collection.json"] = catalog.pretty_json_bytes(report)

    if sum(len(value) for value in payload.values()) > checked_bounds["maxOutputBytes"]:
        fail("bounds", "collection output byte budget exceeded")

    changed = _publish_collection(output, payload)
    return {
        "format": "cx-conan-remote-collect-result/1",
        "ok": True,
        "changed": changed,
        "collectionId": report["collectionId"],
        "out": str(output.absolute()),
        "inputMode": input_mode,
        "remoteUrl": resolved_remote_url,
        "registry": checked_registry,
        "counts": counts,
        "coverage": coverage,
        "limitations": sorted_limitations,
        "collectionSha256": hashlib.sha256(payload["collection.json"]).hexdigest(),
    }


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--out", required=True, type=Path, help="output collection directory")
    parser.add_argument("--remote-url", default=None, help="explicit logical or live https:// Conan remote URL (never include credentials)")
    parser.add_argument("--registry", default="conan-remote", help="explicit registry alias")
    parser.add_argument("--export-dir", default=None, type=Path, help="offline exported remote snapshot directory")
    parser.add_argument("--export-manifest", default=None, type=Path, help="offline exported remote manifest JSON file")
    parser.add_argument("--live", action="store_true", help="enable bounded credential-free HTTPS requests to --remote-url")
    parser.add_argument("--query", default="*", help="explicit Conan search pattern (non-'*' marks coverage partial)")
    parser.add_argument("--pagination-mode", choices=["auto", "cursor", "offset", "page"], default="auto")
    parser.add_argument("--skip-revisions", action="store_true", help="do not enumerate per-reference recipe revisions (marks coverage partial)")
    parser.add_argument("--fetch-recipe-files", action="store_true", help="in --live mode, fetch conanfile.py/conandata.yml for static AST/YAML inspection")
    parser.add_argument("--skip-recipe-files", action="store_true", help="skip static recipe file parsing even if exported")
    parser.add_argument("--require-complete", action="store_true", help="fail unless coverage.status == 'complete'")
    parser.add_argument("--fail-on-blocked", action="store_true", help="fail if coverage.status == 'blocked'")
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
            args.out,
            remote_url=args.remote_url,
            registry=args.registry,
            export_dir=args.export_dir,
            export_manifest=args.export_manifest,
            live=args.live,
            query=args.query,
            pagination_mode=args.pagination_mode,
            skip_revisions=args.skip_revisions,
            fetch_recipe_files=args.fetch_recipe_files,
            skip_recipe_files=args.skip_recipe_files,
            require_complete=args.require_complete,
            fail_on_blocked=args.fail_on_blocked,
            bounds={key: getattr(args, key) for key in DEFAULTS},
        )
        print(json.dumps(result, ensure_ascii=True, indent=2))
        return 0
    except (Error, OSError, UnicodeError) as exc:
        print(
            json.dumps(
                {
                    "format": "cx-conan-remote-collect-error/1",
                    "ok": False,
                    "error": {
                        "code": getattr(exc, "code", "io"),
                        "message": clean_text(str(exc)),
                    },
                },
                ensure_ascii=True,
            )
        )
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
