#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Collect current Conan Center Index metadata from a pinned local Git commit; never run recipes."""
from __future__ import annotations

import argparse
import ast
from copy import deepcopy
import hashlib
import json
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

DECLARED_DEPENDENCIES = ("jsonschema", "PyYAML")

OID = re.compile(r"[0-9a-f]{40}\Z")
REGISTRY_RE = re.compile(r"[a-z][a-z0-9_-]{0,62}\Z")
CONAN_PART_RE = re.compile(r"[A-Za-z0-9_+-][A-Za-z0-9_.+-]{0,127}\Z")
CONAN_DEP_NAME_RE = re.compile(r"[A-Za-z0-9_+][A-Za-z0-9_.+-]{0,127}\Z")
CONAN_RANGE_CHARS_RE = re.compile(r"[A-Za-z0-9 =<>|^~*.,_+-]+\Z")
IDENT_RE = re.compile(r"[A-Za-z_][A-Za-z0-9_]*\Z")

STRING_PREFIXES = {"r", "f", "b", "u", "rf", "fr", "rb", "br"}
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

DEFAULTS = {
    "maxTreeBytes": 64 * 1024 * 1024,
    "maxBlobBytes": 4 * 1024 * 1024,
    "maxTotalBlobBytes": 256 * 1024 * 1024,
    "maxOutputBytes": 512 * 1024 * 1024,
    "maxRecordBytes": 1024 * 1024,
    "maxEntries": 500000,
    "maxPackages": 50000,
    "maxVersions": 500000,
}

YAML_LIMITS = {
    "maxNodes": 90000,
    "maxDepth": 32,
    "maxScalarBytes": 1024 * 1024,
    "maxTotalBytes": 12 * 1024 * 1024,
}

Error = catalog.CatalogError


def fail(code: str, message: str):
    raise Error(code, message)


def nonnegative(value) -> bool:
    return isinstance(value, int) and not isinstance(value, bool) and value >= 0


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


def clean_text(value: str) -> str:
    return "".join(" " if ord(c) < 32 or ord(c) == 127 else c for c in value)


def check_conan_part(value, label: str) -> str:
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


def check_registry(value, label: str) -> str:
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


def parse_yaml_bytes(raw: bytes, label: str, *, allow_empty: bool = False) -> dict:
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

    def decode(node, depth: int):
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
                fail("metadata", f"{label}: unsupported YAML tag {node.tag!r}")
            val = node.value
            if not isinstance(val, str):
                fail("metadata", f"{label}: expected string scalar")
            size = len(val.encode("utf-8", errors="strict"))
            if size > YAML_LIMITS["maxScalarBytes"] or size > remaining_bytes:
                fail("bounds", f"{label}: YAML scalar byte budget exceeded")
            remaining_bytes -= size
            return val

        active_nodes.add(node_id)
        try:
            if isinstance(node, yaml.MappingNode):
                if node.tag != "tag:yaml.org,2002:map":
                    fail("metadata", f"{label}: unsupported YAML mapping tag {node.tag!r}")
                out = {}
                for k_node, v_node in node.value:
                    if not isinstance(k_node, yaml.ScalarNode):
                        fail("metadata", f"{label}: non-scalar YAML mapping key")
                    key = decode(k_node, depth + 1)
                    if not key or any(ord(c) < 32 or ord(c) == 127 for c in key):
                        fail("metadata", f"{label}: invalid YAML mapping key")
                    if key in out:
                        fail("metadata", f"{label}: duplicate YAML key {key!r}")
                    out[key] = decode(v_node, depth + 1)
                return out

            if isinstance(node, yaml.SequenceNode):
                if node.tag != "tag:yaml.org,2002:seq":
                    fail("metadata", f"{label}: unsupported YAML sequence tag {node.tag!r}")
                return [decode(item, depth + 1) for item in node.value]

            fail("metadata", f"{label}: unsupported YAML node")
        finally:
            active_nodes.remove(node_id)

    decoded = decode(docs[0], 0)
    if not isinstance(decoded, dict):
        if allow_empty and decoded == "":
            return {}
        fail("metadata", f"{label}: expected a YAML mapping")
    return decoded


AST_LIMITS = {
    "maxSourceBytes": 1024 * 1024,
    "maxNodes": 20000,
    "maxDepth": 64,
    "maxLiterals": 128,
    "maxExprLen": 200,
}
MAX_HISTORY_COMMITS = 64
MAX_HISTORY_FILES = 2000
CONAN_HELPER_PREDICATES = {
    "is_msvc",
    "is_msvc_static_runtime",
    "is_apple_os",
    "cross_building",
    "can_run",
    "check_min_cppstd",
    "valid_min_cppstd",
    "stdcpp_library",
    "microsoft_crt",
    "is_mingw",
}
SOURCE_HASH_KEYS = ("sha256", "sha1", "md5", "sha512")
_UNRESOLVED = object()


def _read_exact(stream, length: int) -> bytes:
    chunks = []
    remaining = length
    while remaining > 0:
        chunk = stream.read(remaining)
        if not chunk:
            fail("snapshot", "unexpected EOF reading git cat-file stream")
        chunks.append(chunk)
        remaining -= len(chunk)
    return b"".join(chunks)


class _BoundedGitBatch:
    """Dedicated bounded git cat-file --batch reader reusing snapshot git settings."""

    def __init__(self, command: list[str], env: dict[str, str], bounds: dict):
        self.command = command
        self.env = env
        self.bounds = bounds
        self.total = 0
        self.stderr = tempfile.TemporaryFile()
        self.batch = subprocess.Popen(
            self.command + ["cat-file", "--batch"],
            env=self.env,
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            stderr=self.stderr,
        )
        self._cache: dict[str, bytes] = {}

    def run_cmd(self, args: list[str], limit: int) -> bytes:
        with tempfile.TemporaryFile() as err:
            process = subprocess.Popen(
                self.command + args, env=self.env, stdout=subprocess.PIPE, stderr=err
            )
            try:
                data = process.stdout.read(limit + 1)
                if len(data) > limit:
                    fail("bounds", "Git output exceeded configured byte limit")
                code = process.wait()
                if code:
                    err.seek(0)
                    msg = clean_text(err.read(1024).decode("utf-8", errors="replace").strip())
                    fail("git", msg or f"git {args[0]} failed with exit code {code}")
                return data
            finally:
                if process.stdout:
                    process.stdout.close()

    def read_blob(self, oid: str, label: str) -> bytes:
        if not OID.fullmatch(oid):
            fail("snapshot", f"{label}: invalid Git blob OID")
        cached = self._cache.get(oid)
        if cached is not None:
            return cached
        if self.batch.stdin is None or self.batch.stdout is None:
            fail("git", "git cat-file --batch stream closed")
        self.batch.stdin.write((oid + "\n").encode("ascii"))
        self.batch.stdin.flush()
        header = self.batch.stdout.readline()
        if not header:
            fail("git", f"{label}: git cat-file --batch returned EOF")
        parts = header.rstrip(b"\r\n").decode("ascii", errors="replace").split()
        if len(parts) == 2 and parts[1] == "missing":
            fail("snapshot", f"{label}: missing Git object {oid}")
        if len(parts) != 3:
            fail("git", f"{label}: malformed git cat-file header")
        resp_oid, kind, size_str = parts
        if resp_oid != oid or kind != "blob":
            fail("snapshot", f"{label}: expected blob for {oid}, got {kind}")
        size = int(size_str)
        if size < 0 or size > self.bounds["maxBlobBytes"]:
            fail("bounds", f"{label}: blob size exceeds maxBlobBytes")
        if self.total + size > self.bounds["maxTotalBlobBytes"]:
            fail("bounds", f"{label}: enrichment blob byte budget exceeded")
        data = _read_exact(self.batch.stdout, size)
        nl = _read_exact(self.batch.stdout, 1)
        if nl not in (b"\n", b"\r"):
            fail("git", f"{label}: malformed git cat-file trailer")
        if nl == b"\r":
            _read_exact(self.batch.stdout, 1)
        self.total += size
        if len(self._cache) < 4096:
            self._cache[oid] = data
        return data

    def close(self) -> None:
        try:
            if self.batch.stdin:
                self.batch.stdin.close()
            if self.batch.stdout:
                self.batch.stdout.close()
            if self.batch.poll() is None:
                self.batch.terminate()
                self.batch.wait(timeout=5)
        except OSError:
            pass
        finally:
            self.stderr.close()


def _normalize_rel_subpath(rel_path: str) -> str | None:
    if (
        not isinstance(rel_path, str)
        or not rel_path
        or rel_path.startswith("/")
        or "\\" in rel_path
        or any(ord(c) < 32 or ord(c) == 127 for c in rel_path)
    ):
        return None
    parts = [p for p in rel_path.split("/") if p and p != "."]
    if not parts or any(p == ".." for p in parts):
        return None
    return "/".join(parts)


def _split_conan_ref(ref_str: str) -> tuple[str, str | None, str | None]:
    base = ref_str.strip()
    channel_part = None
    if "@" in base:
        base, channel_part = base.split("@", 1)
    if "/" in base:
        name, ver = base.split("/", 1)
        return name, ver or None, channel_part or None
    return base, None, channel_part or None


def _classify_version_kind(ver_key: str) -> str:
    if ver_key == "system" or re.fullmatch(r"cci\.\d{8}", ver_key):
        return "cci_symbolic"
    if is_conan_range(ver_key):
        return "version_range"
    if re.fullmatch(r"v?\d+(?:\.\d+)*(?:[+-][A-Za-z0-9_.+-]+)?", ver_key):
        return "semver_or_numeric"
    return "other"


def _ast_literal(node, depth: int = 0):
    if depth > 8:
        return _UNRESOLVED
    if isinstance(node, ast.Constant):
        if isinstance(node.value, (str, int, float, bool)) or node.value is None:
            return node.value
        return _UNRESOLVED
    if isinstance(node, ast.UnaryOp) and isinstance(node.op, (ast.UAdd, ast.USub)):
        inner = _ast_literal(node.operand, depth + 1)
        if isinstance(inner, (int, float)) and not isinstance(inner, bool):
            return inner if isinstance(node.op, ast.UAdd) else -inner
        return _UNRESOLVED
    if isinstance(node, (ast.List, ast.Tuple, ast.Set)):
        if len(node.elts) > AST_LIMITS["maxLiterals"]:
            return _UNRESOLVED
        items = []
        for elt in node.elts:
            val = _ast_literal(elt, depth + 1)
            if val is _UNRESOLVED:
                return _UNRESOLVED
            items.append(val)
        return items
    if isinstance(node, ast.Dict):
        if len(node.keys) > AST_LIMITS["maxLiterals"]:
            return _UNRESOLVED
        out = {}
        for k_node, v_node in zip(node.keys, node.values):
            if k_node is None:
                return _UNRESOLVED
            k_val = _ast_literal(k_node, depth + 1)
            v_val = _ast_literal(v_node, depth + 1)
            if k_val is _UNRESOLVED or v_val is _UNRESOLVED:
                return _UNRESOLVED
            if not isinstance(k_val, (str, int, bool)):
                return _UNRESOLVED
            out[str(k_val)] = v_val
        return out
    return _UNRESOLVED


def _format_ast_expr(node, depth: int = 0) -> str:
    if depth > 10:
        return "<expr>"
    if isinstance(node, ast.Name):
        return node.id
    if isinstance(node, ast.Constant):
        if isinstance(node.value, (str, int, float, bool)) or node.value is None:
            text = repr(node.value)
            return text[:80]
        return "<const>"
    if isinstance(node, ast.Attribute):
        base = _format_ast_expr(node.value, depth + 1)
        res = f"{base}.{node.attr}"
        return res[: AST_LIMITS["maxExprLen"]]
    if isinstance(node, ast.Subscript):
        base = _format_ast_expr(node.value, depth + 1)
        sl = _format_ast_expr(node.slice, depth + 1)
        return f"{base}[{sl}]"[: AST_LIMITS["maxExprLen"]]
    if isinstance(node, ast.UnaryOp):
        op_map = {ast.Not: "not ", ast.USub: "-", ast.UAdd: "+", ast.Invert: "~"}
        prefix = op_map.get(type(node.op), "")
        return f"{prefix}{_format_ast_expr(node.operand, depth + 1)}"[: AST_LIMITS["maxExprLen"]]
    if isinstance(node, ast.BoolOp):
        joiner = " and " if isinstance(node.op, ast.And) else " or "
        parts = [_format_ast_expr(v, depth + 1) for v in node.values[:6]]
        if len(node.values) > 6:
            parts.append("...")
        return ("(" + joiner.join(parts) + ")")[: AST_LIMITS["maxExprLen"]]
    if isinstance(node, ast.Compare):
        op_map = {
            ast.Eq: "==",
            ast.NotEq: "!=",
            ast.Lt: "<",
            ast.LtE: "<=",
            ast.Gt: ">",
            ast.GtE: ">=",
            ast.In: "in",
            ast.NotIn: "not in",
            ast.Is: "is",
            ast.IsNot: "is not",
        }
        chunks = [_format_ast_expr(node.left, depth + 1)]
        for op, comp in zip(node.ops[:4], node.comparators[:4]):
            chunks.append(op_map.get(type(op), "?"))
            chunks.append(_format_ast_expr(comp, depth + 1))
        return " ".join(chunks)[: AST_LIMITS["maxExprLen"]]
    if isinstance(node, ast.Call):
        fn = _format_ast_expr(node.func, depth + 1)
        args = [_format_ast_expr(a, depth + 1) for a in node.args[:3]]
        if len(node.args) > 3 or node.keywords:
            args.append("...")
        return f"{fn}({', '.join(args)})"[: AST_LIMITS["maxExprLen"]]
    if isinstance(node, (ast.List, ast.Tuple, ast.Set)):
        elts = [_format_ast_expr(e, depth + 1) for e in node.elts[:4]]
        if len(node.elts) > 4:
            elts.append("...")
        return ("[" + ", ".join(elts) + "]")[: AST_LIMITS["maxExprLen"]]
    return "<expr>"


def _attr_chain(node) -> list[str] | None:
    parts = []
    cur = node
    for _ in range(12):
        if isinstance(cur, ast.Attribute):
            parts.append(cur.attr)
            cur = cur.value
        elif isinstance(cur, ast.Name):
            parts.append(cur.id)
            parts.reverse()
            return parts
        else:
            return None
    return None


def _collect_condition_axes(node, axes: set[str]) -> None:
    for sub in ast.walk(node):
        if isinstance(sub, ast.Attribute):
            chain = _attr_chain(sub)
            if not chain:
                continue
            if len(chain) >= 3 and chain[0] == "self" and chain[1] in ("settings", "options"):
                axes.add(".".join(chain[1:4]))
            elif (
                len(chain) >= 4
                and chain[0] == "self"
                and chain[1] == "info"
                and chain[2] in ("settings", "options")
            ):
                axes.add(".".join(chain[1:5]))
            elif chain == ["self", "version"]:
                axes.add("recipe.version")
            elif chain[:2] in (["os", "name"], ["sys", "platform"], ["platform", "system"]):
                axes.add("host." + ".".join(chain[:2]))
        elif isinstance(sub, ast.Call):
            fn_chain = _attr_chain(sub.func)
            if not fn_chain:
                continue
            if (
                len(fn_chain) == 4
                and fn_chain[0] == "self"
                and fn_chain[1] in ("options", "settings")
                and fn_chain[2] == "get_safe"
                and sub.args
            ):
                lit = _ast_literal(sub.args[0])
                if isinstance(lit, str) and IDENT_RE.fullmatch(lit):
                    axes.add(f"{fn_chain[1]}.{lit}")
            elif (
                len(fn_chain) == 3
                and fn_chain[0] == "self"
                and fn_chain[1] == "options"
                and fn_chain[2] == "get_safe"
                and sub.args
            ):
                lit = _ast_literal(sub.args[0])
                if isinstance(lit, str) and IDENT_RE.fullmatch(lit):
                    axes.add(f"options.{lit}")
            elif len(fn_chain) == 1:
                name = fn_chain[0]
                if name in CONAN_HELPER_PREDICATES:
                    axes.add(f"helper.{name}")
                elif name == "Version":
                    axes.add("recipe.version_compare")


def _extract_dep_entries(role: str, value) -> list[dict]:
    out = []
    items = value if isinstance(value, list) else [value]
    for item in items[:64]:
        if isinstance(item, str):
            name, ver_c, channel = _split_conan_ref(item)
            out.append(
                {
                    "role": role,
                    "ref": item[:256],
                    "name": name,
                    "versionConstraint": ver_c,
                    "channel": channel,
                }
            )
    return out


def analyze_conanfile_ast(raw: bytes, label: str) -> dict:
    """Purely static Python AST inspection for conanfile.py; never compiles or executes recipe code."""
    if b"\x00" in raw:
        return {"parsed": False, "reason": "nul_byte"}
    if len(raw) > AST_LIMITS["maxSourceBytes"]:
        return {"parsed": False, "reason": "source_bytes_exceeded"}
    try:
        source = raw.decode("utf-8", errors="strict")
    except UnicodeDecodeError:
        return {"parsed": False, "reason": "invalid_utf8"}
    try:
        tree = ast.parse(source, mode="exec")
    except SyntaxError as exc:
        return {"parsed": False, "reason": f"syntax_error:{exc.lineno}"}

    node_count = 0
    stack = [(tree, 0)]
    while stack:
        cur, depth = stack.pop()
        node_count += 1
        if node_count > AST_LIMITS["maxNodes"]:
            return {"parsed": False, "reason": "ast_node_budget_exceeded"}
        if depth > AST_LIMITS["maxDepth"]:
            return {"parsed": False, "reason": "ast_depth_exceeded"}
        for child in ast.iter_child_nodes(cur):
            stack.append((child, depth + 1))

    recipe_classes: list[ast.ClassDef] = []
    fallback_classes: list[ast.ClassDef] = []
    for stmt in tree.body:
        if isinstance(stmt, ast.ClassDef):
            base_names = []
            for base in stmt.bases:
                chain = _attr_chain(base)
                if chain:
                    base_names.append(chain[-1])
            if any(b == "ConanFile" or b.endswith("ConanFile") for b in base_names):
                recipe_classes.append(stmt)
            else:
                fallback_classes.append(stmt)
    if not recipe_classes:
        for cls in fallback_classes:
            mnames = {s.name for s in cls.body if isinstance(s, ast.FunctionDef)}
            if mnames & (DYNAMIC_METHODS | {"source", "build", "package", "package_info", "layout"}):
                recipe_classes.append(cls)

    package_type = None
    settings_decl = None
    options_decl: dict[str, object] = {}
    default_options_decl: dict[str, object] = {}
    exports_decl = None
    exports_sources_decl = None
    deprecated_decl = None
    provides_decl = None
    static_deps: list[dict] = []
    methods_present: list[str] = []
    condition_axes: set[str] = set()
    conditional_deps: list[dict] = []
    option_mutations: list[dict] = []
    validation_conditions: list[dict] = []
    uses_conandata_sources = False
    uses_conandata_patches = False
    uses_conandata_reqs = False
    uses_patch_helpers = False

    def _inspect_stmt_list(stmts: list[ast.stmt], method_name: str, cond_stack: list[str]) -> None:
        nonlocal uses_conandata_sources, uses_conandata_patches, uses_conandata_reqs, uses_patch_helpers
        for st in stmts:
            if isinstance(st, ast.If):
                _collect_condition_axes(st.test, condition_axes)
                cond_str = _format_ast_expr(st.test)
                next_true = (cond_stack + [cond_str])[:6]
                _inspect_stmt_list(st.body, method_name, next_true)
                if st.orelse:
                    if len(st.orelse) == 1 and isinstance(st.orelse[0], ast.If):
                        next_else = cond_stack + ([f"!({cond_str[:80]})"] if len(cond_stack) < 2 else [])
                        _inspect_stmt_list(st.orelse, method_name, next_else)
                    else:
                        next_else = (cond_stack + [f"not ({cond_str[:80]})"])[:6]
                        _inspect_stmt_list(st.orelse, method_name, next_else)
                continue

            match_cls = getattr(ast, "Match", None)
            if match_cls is not None and isinstance(st, match_cls):
                _collect_condition_axes(st.subject, condition_axes)
                subj_str = _format_ast_expr(st.subject)
                for case in st.cases[:16]:
                    if case.guard is not None:
                        _collect_condition_axes(case.guard, condition_axes)
                    _inspect_stmt_list(case.body, method_name, (cond_stack + [f"match({subj_str})"])[:6])
                continue

            if isinstance(st, (ast.For, ast.AsyncFor, ast.While, ast.With, ast.AsyncWith)):
                for sub_body in (st.body, getattr(st, "orelse", [])):
                    if sub_body:
                        _inspect_stmt_list(sub_body, method_name, cond_stack)
            elif isinstance(st, ast.Try):
                _inspect_stmt_list(st.body, method_name, cond_stack)
                for h in st.handlers:
                    _inspect_stmt_list(h.body, method_name, cond_stack)
                _inspect_stmt_list(st.orelse, method_name, cond_stack)
                _inspect_stmt_list(st.finalbody, method_name, cond_stack)

            if isinstance(st, ast.Delete):
                for tgt in st.targets:
                    chain = _attr_chain(tgt)
                    if chain and len(chain) >= 3 and chain[0] == "self" and chain[1] == "options":
                        option_mutations.append(
                            {
                                "method": method_name,
                                "action": "del",
                                "option": ".".join(chain[2:]),
                                "condition": " and ".join(cond_stack) if cond_stack else None,
                            }
                        )

            if isinstance(st, ast.Raise) and isinstance(st.exc, ast.Call):
                fn_chain = _attr_chain(st.exc.func)
                if fn_chain and fn_chain[-1] == "ConanInvalidConfiguration":
                    msg_lit = _ast_literal(st.exc.args[0]) if st.exc.args else None
                    validation_conditions.append(
                        {
                            "method": method_name,
                            "condition": " and ".join(cond_stack) if cond_stack else None,
                            "message": msg_lit[:200] if isinstance(msg_lit, str) else None,
                        }
                    )

            for sub in ast.walk(st):
                if isinstance(sub, ast.IfExp):
                    _collect_condition_axes(sub.test, condition_axes)
                elif isinstance(sub, ast.Subscript):
                    chain = _attr_chain(sub.value)
                    if chain and (chain == ["self", "conan_data"] or chain[-1] == "conan_data"):
                        key_lit = _ast_literal(sub.slice)
                        if key_lit == "sources":
                            uses_conandata_sources = True
                        elif key_lit == "patches":
                            uses_conandata_patches = True
                        elif key_lit == "requirements":
                            uses_conandata_reqs = True
                elif isinstance(sub, ast.Call):
                    fn_chain = _attr_chain(sub.func)
                    if not fn_chain:
                        continue
                    if fn_chain[-1] in ("apply_conandata_patches", "export_conandata_patches"):
                        uses_conandata_patches = True
                    elif fn_chain[-1] in ("patch", "replace_in_file"):
                        uses_patch_helpers = True
                    elif (
                        len(fn_chain) == 2
                        and fn_chain[0] == "self"
                        and fn_chain[1] in DEPENDENCY_ROLES
                    ):
                        dep_method = fn_chain[1]
                        role = DEPENDENCY_ROLES[dep_method]
                        ref_arg = sub.args[0] if sub.args else None
                        if ref_arg is None:
                            for kw in sub.keywords:
                                if kw.arg == "ref":
                                    ref_arg = kw.value
                                    break
                        ref_lit = _ast_literal(ref_arg) if ref_arg is not None else _UNRESOLVED
                        traits = {}
                        for kw in sub.keywords:
                            if kw.arg and kw.arg != "ref":
                                kw_val = _ast_literal(kw.value)
                                if kw_val is not _UNRESOLVED:
                                    traits[kw.arg] = kw_val
                        if isinstance(ref_lit, str):
                            dep_name, dep_ver, dep_chan = _split_conan_ref(ref_lit)
                        else:
                            dep_name, dep_ver, dep_chan = "<dynamic>", None, None
                        conditional_deps.append(
                            {
                                "inMethod": method_name,
                                "method": dep_method,
                                "role": role,
                                "ref": ref_lit[:256] if isinstance(ref_lit, str) else "<dynamic>",
                                "name": dep_name,
                                "versionConstraint": dep_ver,
                                "channel": dep_chan,
                                "condition": " and ".join(cond_stack) if cond_stack else None,
                                "traits": traits,
                            }
                        )
                    elif (
                        len(fn_chain) >= 3
                        and fn_chain[0] == "self"
                        and fn_chain[1] == "options"
                        and fn_chain[-1] == "rm_safe"
                    ):
                        opt_target = ".".join(fn_chain[2:-1])
                        if not opt_target and sub.args:
                            arg_lit = _ast_literal(sub.args[0])
                            if isinstance(arg_lit, str):
                                opt_target = arg_lit
                        option_mutations.append(
                            {
                                "method": method_name,
                                "action": "rm_safe",
                                "option": opt_target or "<dynamic>",
                                "condition": " and ".join(cond_stack) if cond_stack else None,
                            }
                        )

    for cls in recipe_classes:
        for stmt in cls.body:
            if isinstance(stmt, ast.Assign) and len(stmt.targets) == 1 and isinstance(stmt.targets[0], ast.Name):
                attr_name = stmt.targets[0].id
                lit = _ast_literal(stmt.value)
                if attr_name == "package_type" and isinstance(lit, str):
                    package_type = lit
                elif attr_name == "settings" and lit is not _UNRESOLVED:
                    settings_decl = lit
                elif attr_name == "options" and isinstance(lit, dict):
                    options_decl = lit
                elif attr_name == "default_options" and isinstance(lit, dict):
                    default_options_decl = lit
                elif attr_name == "exports" and lit is not _UNRESOLVED:
                    exports_decl = lit
                elif attr_name == "exports_sources" and lit is not _UNRESOLVED:
                    exports_sources_decl = lit
                elif attr_name == "deprecated" and lit is not _UNRESOLVED:
                    deprecated_decl = lit
                elif attr_name == "provides" and lit is not _UNRESOLVED:
                    provides_decl = lit
                elif attr_name in DEPENDENCY_ROLES and lit is not _UNRESOLVED:
                    static_deps.extend(_extract_dep_entries(DEPENDENCY_ROLES[attr_name], lit))
            elif isinstance(stmt, (ast.FunctionDef, ast.AsyncFunctionDef)):
                methods_present.append(stmt.name)
                _inspect_stmt_list(stmt.body, stmt.name, [])

    methods_sorted = sorted(set(methods_present))
    dynamic_present = sorted(set(methods_sorted) & DYNAMIC_METHODS)
    return {
        "parsed": True,
        "classNames": [c.name for c in recipe_classes],
        "packageType": package_type,
        "settings": settings_decl,
        "options": options_decl,
        "defaultOptions": default_options_decl,
        "exports": exports_decl,
        "exportsSources": exports_sources_decl,
        "deprecated": deprecated_decl,
        "provides": provides_decl,
        "methodsPresent": methods_sorted,
        "dynamicMethodsPresent": dynamic_present,
        "conditionAxes": sorted(condition_axes),
        "staticDependencies": static_deps[:128],
        "conditionalDependencies": conditional_deps[:256],
        "conditionalOptionMutations": option_mutations[:128],
        "validationConditions": validation_conditions[:64],
        "recipeFeatures": {
            "usesConandataSources": uses_conandata_sources,
            "usesConandataPatches": uses_conandata_patches,
            "usesConandataRequirements": uses_conandata_reqs,
            "usesPatchHelpers": uses_patch_helpers,
            "hasCustomPackageId": "package_id" in methods_sorted,
            "hasValidation": bool({"validate", "validate_build"} & set(methods_sorted)),
        },
    }


def _collect_source_nodes(node, urls: list[str], hashes: dict[str, set[str]], depth: int = 0) -> None:
    if depth > 4:
        return
    if isinstance(node, dict):
        url_val = node.get("url")
        if isinstance(url_val, str) and url_val:
            urls.append(url_val[:512])
        elif isinstance(url_val, list):
            for u in url_val[:16]:
                if isinstance(u, str) and u:
                    urls.append(u[:512])
        for alg in SOURCE_HASH_KEYS:
            hv = node.get(alg)
            if isinstance(hv, str) and hv:
                hashes.setdefault(alg, set()).add(hv[:160])
        for k, v in node.items():
            if k not in ("url", *SOURCE_HASH_KEYS) and isinstance(v, (dict, list)):
                _collect_source_nodes(v, urls, hashes, depth + 1)
    elif isinstance(node, list):
        for item in node[:32]:
            _collect_source_nodes(item, urls, hashes, depth + 1)


def extract_conandata_boundaries(
    conandata_doc: dict | None,
    ver_key: str,
    folder_path: str,
    reader_entries: dict[str, tuple[str, str, str]],
) -> dict:
    """Extract declared upstream sources, snapshot/remote patches, and requirements for ver_key."""
    if not isinstance(conandata_doc, dict):
        return {
            "hasConandata": False,
            "hasSourceEntry": False,
            "hasPatchEntry": False,
            "hasRequirementsEntry": False,
            "declaredSources": {
                "present": False,
                "urls": [],
                "declaredHashes": {},
                "fetched": False,
                "verified": False,
            },
            "patches": [],
            "snapshotPatchesMissing": 0,
            "remotePatchesDeclared": 0,
            "conandataRequirements": [],
        }

    sources_sec = conandata_doc.get("sources")
    ver_sources = sources_sec.get(ver_key) if isinstance(sources_sec, dict) else None
    urls: list[str] = []
    hashes: dict[str, set[str]] = {}
    if ver_sources is not None:
        _collect_source_nodes(ver_sources, urls, hashes)

    patches_sec = conandata_doc.get("patches")
    ver_patches = patches_sec.get(ver_key) if isinstance(patches_sec, dict) else None
    patch_items = []
    if isinstance(ver_patches, dict):
        patch_items = [ver_patches]
    elif isinstance(ver_patches, list):
        patch_items = [p for p in ver_patches if isinstance(p, dict)]

    patches_out = []
    missing_snapshot_patches = 0
    remote_patches = 0
    for p in patch_items[:128]:
        p_file = p.get("patch_file")
        p_url = p.get("url")
        if isinstance(p_file, str):
            norm = _normalize_rel_subpath(p_file)
            resolved = f"{folder_path}/{norm}" if norm else None
            entry = reader_entries.get(resolved) if resolved else None
            in_snapshot = bool(entry and entry[1] == "blob")
            if not in_snapshot:
                missing_snapshot_patches += 1
            patches_out.append(
                {
                    "kind": "snapshot_patch_file",
                    "patchFile": p_file[:256],
                    "resolvedPath": resolved,
                    "inSnapshot": in_snapshot,
                    "blobOid": entry[2] if in_snapshot else None,
                    "patchType": p.get("patch_type") if isinstance(p.get("patch_type"), str) else None,
                    "basePath": p.get("base_path") if isinstance(p.get("base_path"), str) else None,
                }
            )
        elif isinstance(p_url, str):
            remote_patches += 1
            patches_out.append(
                {
                    "kind": "remote_patch_url",
                    "url": p_url[:512],
                    "inSnapshot": False,
                    "fetched": False,
                    "verified": False,
                    "hasDeclaredSha256": isinstance(p.get("sha256"), str) and bool(p.get("sha256")),
                }
            )

    reqs_sec = conandata_doc.get("requirements")
    ver_reqs = reqs_sec.get(ver_key) if isinstance(reqs_sec, dict) else None
    reqs_out = []
    if isinstance(ver_reqs, list):
        for r in ver_reqs[:64]:
            if isinstance(r, str):
                name, ver_c, chan = _split_conan_ref(r)
                reqs_out.append({"ref": r[:256], "name": name, "versionConstraint": ver_c, "channel": chan})
    elif isinstance(ver_reqs, dict):
        for rk, rv in list(ver_reqs.items())[:64]:
            if isinstance(rk, str) and isinstance(rv, str):
                reqs_out.append({"ref": f"{rk}/{rv}"[:256], "name": rk, "versionConstraint": rv, "channel": None})

    return {
        "hasConandata": True,
        "hasSourceEntry": ver_sources is not None,
        "hasPatchEntry": ver_patches is not None,
        "hasRequirementsEntry": ver_reqs is not None,
        "declaredSources": {
            "present": ver_sources is not None,
            "urls": sorted(set(urls))[:32],
            "declaredHashes": {k: sorted(v)[:8] for k, v in sorted(hashes.items())},
            "fetched": False,
            "verified": False,
        },
        "patches": patches_out,
        "snapshotPatchesMissing": missing_snapshot_patches,
        "remotePatchesDeclared": remote_patches,
        "conandataRequirements": reqs_out,
    }


class _ConanMetadataEnricher:
    """Enriches Conan Center recipe versions with revisions, static AST conditions, and material boundaries."""

    def __init__(self, reader: "GitSnapshot", bounds: dict):
        self.reader = reader
        self.bounds = bounds
        self.git_batch = _BoundedGitBatch(reader.command, reader.env, bounds)
        self._ast_cache: dict[str, dict] = {}
        self._conandata_cache: dict[str, dict] = {}
        self._pkg_test_cache: dict[str, list[str]] = {}

    def close(self) -> None:
        self.git_batch.close()

    def _get_ast(self, conanfile_path: str, blob_oid: str | None) -> dict:
        if not blob_oid:
            return {"parsed": False, "reason": "missing_conanfile_blob"}
        cached = self._ast_cache.get(blob_oid)
        if cached is not None:
            return cached
        raw = self.git_batch.read_blob(blob_oid, conanfile_path)
        parsed = analyze_conanfile_ast(raw, conanfile_path)
        if len(self._ast_cache) < 8192:
            self._ast_cache[blob_oid] = parsed
        return parsed

    def _get_conandata(self, conandata_path: str, blob_oid: str | None) -> dict | None:
        if not blob_oid:
            return None
        cached = self._conandata_cache.get(blob_oid)
        if cached is not None:
            return cached
        raw = self.git_batch.read_blob(blob_oid, conandata_path)
        try:
            doc = parse_yaml_bytes(raw, conandata_path, allow_empty=True)
        except Error:
            doc = {}
        if len(self._conandata_cache) < 8192:
            self._conandata_cache[blob_oid] = doc
        return doc

    def _find_test_packages(self, pkg: str) -> list[str]:
        cached = self._pkg_test_cache.get(pkg)
        if cached is not None:
            return cached
        prefix = f"recipes/{pkg}/"
        found = sorted(
            path
            for path, (_mode, kind, _oid) in self.reader.entries.items()
            if kind == "tree" and path.startswith(prefix) and path.rsplit("/", 1)[-1] == "test_package"
        )
        self._pkg_test_cache[pkg] = found
        return found

    def build_version_meta(
        self,
        pkg: str,
        ver_key: str,
        folder_path: str,
        config_path: str,
        row: dict,
        downstream: dict,
    ) -> dict:
        entries = self.reader.entries
        folder_entry = entries.get(folder_path)
        config_entry = entries.get(config_path)
        conanfile_path = f"{folder_path}/conanfile.py"
        conandata_path = f"{folder_path}/conandata.yml"
        conanfile_entry = entries.get(conanfile_path)
        conandata_entry = entries.get(conandata_path)

        folder_tree_oid = folder_entry[2] if folder_entry and folder_entry[1] == "tree" else None
        config_blob_oid = config_entry[2] if config_entry and config_entry[1] == "blob" else None
        conanfile_blob_oid = conanfile_entry[2] if conanfile_entry and conanfile_entry[1] == "blob" else None
        conandata_blob_oid = conandata_entry[2] if conandata_entry and conandata_entry[1] == "blob" else None

        ast_info = self._get_ast(conanfile_path, conanfile_blob_oid)
        conandata_doc = self._get_conandata(conandata_path, conandata_blob_oid)
        cd_bounds = extract_conandata_boundaries(conandata_doc, ver_key, folder_path, entries)

        folder_prefix = folder_path + "/"
        snapshot_files = []
        snapshot_patch_blobs: dict[str, str] = {}
        for rel_p, (_mode, kind, oid) in entries.items():
            if kind == "blob" and rel_p.startswith(folder_prefix):
                sub = rel_p[len(folder_prefix):]
                snapshot_files.append(sub)
                if sub.startswith("patches/") or "/patches/" in sub:
                    snapshot_patch_blobs[sub] = oid

        for p in cd_bounds["patches"]:
            if p["kind"] == "snapshot_patch_file" and p["inSnapshot"] and p["blobOid"]:
                snapshot_patch_blobs.setdefault(p["patchFile"], p["blobOid"])

        snapshot_digest_input = {
            "folderTreeOid": folder_tree_oid,
            "configBlobOid": config_blob_oid,
            "conanfileBlobOid": conanfile_blob_oid,
            "conandataBlobOid": conandata_blob_oid,
        }
        recipe_snapshot_digest = hashlib.sha256(
            catalog.canonical_json_bytes(snapshot_digest_input)
        ).hexdigest()

        test_packages = self._find_test_packages(pkg)
        folder_test_pkg = f"{folder_path}/test_package"
        pkg_test_pkg = f"recipes/{pkg}/test_package"
        relevant_tests = [p for p in test_packages if p in (folder_test_pkg, pkg_test_pkg)]

        return {
            "version": ver_key,
            "folder": folder_path,
            "folderName": folder_path.rsplit("/", 1)[-1],
            "coordinate": f"{pkg}/{ver_key}",
            "versionKind": _classify_version_kind(ver_key),
            "catalogScope": "current",
            "dynamicMetadata": row["conan"]["dynamicMetadata"],
            "producerRecord": {
                "format": downstream["format"],
                "id": downstream["id"],
                "recordSha256": downstream["recordSha256"],
                "capability": downstream["capability"],
            },
            "revisions": {
                "gitCommit": self.reader.commit,
                "folderTreeOid": folder_tree_oid,
                "configBlobOid": config_blob_oid,
                "conanfileBlobOid": conanfile_blob_oid,
                "conandataBlobOid": conandata_blob_oid,
                "patchBlobOids": dict(sorted(snapshot_patch_blobs.items())),
                "recipeSnapshotDigest": recipe_snapshot_digest,
                "serverRecipeRevision": None,
                "serverRecipeRevisionAvailable": False,
                "serverBinaryRevisionsAvailable": False,
                "rrevOrigin": "unavailable_offline_git_only",
            },
            "conditions": ast_info,
            "materialBoundaries": {
                "recipeSnapshotPresent": True,
                "recipeFileCount": len(snapshot_files),
                "hasConanfile": conanfile_blob_oid is not None,
                "hasConandata": cd_bounds["hasConandata"],
                "hasConandataSourceEntry": cd_bounds["hasSourceEntry"],
                "hasConandataPatchEntry": cd_bounds["hasPatchEntry"],
                "hasConandataRequirementsEntry": cd_bounds["hasRequirementsEntry"],
                "declaredSources": cd_bounds["declaredSources"],
                "patches": cd_bounds["patches"],
                "snapshotPatchesMissing": cd_bounds["snapshotPatchesMissing"],
                "remotePatchesDeclared": cd_bounds["remotePatchesDeclared"],
                "conandataRequirements": cd_bounds["conandataRequirements"],
                "testPackageBoundary": {
                    "present": bool(relevant_tests),
                    "paths": relevant_tests,
                    "materialRole": "test_only_not_runtime_package",
                },
                "recipePythonExecuted": False,
                "upstreamSourcesFetched": False,
                "upstreamSourcesVerified": False,
                "prebuiltBinariesAvailable": False,
                "boundaryState": (
                    "declared_sources_not_fetched"
                    if cd_bounds["declaredSources"]["present"]
                    else "recipe_metadata_only"
                ),
            },
        }

    def build_package_extra(self, pkg: str, config_path: str, unreferenced: list) -> dict:
        pkg_tree = self.reader.entries.get(f"recipes/{pkg}")
        cfg_entry = self.reader.entries.get(config_path)
        unreferenced_details = []
        for item in unreferenced:
            raw_name = item if isinstance(item, str) else (item.get("folder") or item.get("path") or "" if isinstance(item, dict) else "")
            if not raw_name:
                continue
            full_path = raw_name if raw_name.startswith(f"recipes/{pkg}/") else f"recipes/{pkg}/{raw_name.lstrip('/')}"
            leaf = full_path.rsplit("/", 1)[-1]
            has_conanfile = f"{full_path}/conanfile.py" in self.reader.entries
            folder_entry = self.reader.entries.get(full_path)
            if leaf == "test_package":
                kind = "test_package"
            elif has_conanfile:
                kind = "unreferenced_recipe_folder"
            else:
                kind = "support_or_other_directory"
            unreferenced_details.append(
                {
                    "folder": full_path,
                    "kind": kind,
                    "treeOid": folder_entry[2] if folder_entry and folder_entry[1] == "tree" else None,
                    "hasConanfile": has_conanfile,
                }
            )
        test_packages = self._find_test_packages(pkg)
        return {
            "catalogScope": "current",
            "revisions": {
                "gitCommit": self.reader.commit,
                "packageTreeOid": pkg_tree[2] if pkg_tree and pkg_tree[1] == "tree" else None,
                "configBlobOid": cfg_entry[2] if cfg_entry and cfg_entry[1] == "blob" else None,
                "serverRecipeRevisionsAvailable": False,
            },
            "unreferencedFolderDetails": unreferenced_details,
            "materialBoundaries": {
                "testPackagePaths": test_packages,
                "testPackageExcludedFromRuntime": True,
                "recipePythonExecuted": False,
                "upstreamSourcesFetched": False,
            },
        }

    def aggregate_stats(self, package_summaries: list[dict]) -> dict:
        ast_parsed = 0
        conditional_dep_versions = 0
        versions_with_axes = 0
        versions_with_sources = 0
        versions_with_patches = 0
        versions_missing_patches = 0
        unreferenced_test_pkgs = 0
        unreferenced_recipe_dirs = 0
        for summary in package_summaries:
            for u in summary.get("unreferencedFolderDetails", []):
                if u.get("kind") == "test_package":
                    unreferenced_test_pkgs += 1
                elif u.get("kind") == "unreferenced_recipe_folder":
                    unreferenced_recipe_dirs += 1
            for v in summary.get("versions", []):
                cond = v.get("conditions") or {}
                if cond.get("parsed"):
                    ast_parsed += 1
                if cond.get("conditionalDependencies"):
                    conditional_dep_versions += 1
                if cond.get("conditionAxes"):
                    versions_with_axes += 1
                mb = v.get("materialBoundaries") or {}
                if mb.get("hasConandataSourceEntry"):
                    versions_with_sources += 1
                if mb.get("hasConandataPatchEntry"):
                    versions_with_patches += 1
                if mb.get("snapshotPatchesMissing", 0) > 0:
                    versions_missing_patches += 1
        return {
            "astParsedVersions": ast_parsed,
            "versionsWithConditionAxes": versions_with_axes,
            "versionsWithConditionalDependencies": conditional_dep_versions,
            "versionsWithDeclaredSources": versions_with_sources,
            "versionsWithDeclaredPatches": versions_with_patches,
            "versionsWithMissingSnapshotPatches": versions_missing_patches,
            "unreferencedTestPackages": unreferenced_test_pkgs,
            "unreferencedRecipeFolders": unreferenced_recipe_dirs,
            "enrichmentBlobBytes": self.git_batch.total,
        }


def _get_enricher(reader: "GitSnapshot", bounds: dict) -> _ConanMetadataEnricher:
    enricher = getattr(reader, "_cx_enricher", None)
    if enricher is None:
        enricher = _ConanMetadataEnricher(reader, bounds)
        setattr(reader, "_cx_enricher", enricher)
    return enricher


def collect_git_history(
    reader: "GitSnapshot",
    enricher: _ConanMetadataEnricher,
    package_summaries: list[dict],
    history_commits: int,
    bounds: dict,
) -> dict:
    """Walk bounded prior first-parent Git commits to collect history separated from current catalog."""
    if history_commits <= 0:
        for summary in package_summaries:
            summary["historicalVersions"] = []
        return {
            "enabled": False,
            "requestedCommits": 0,
            "commitsWalked": 0,
            "commits": [],
            "entries": [],
            "byPackage": {},
            "historicalVersionsCount": 0,
            "removedInCurrentCount": 0,
            "priorConfigRevisionCount": 0,
            "truncated": False,
        }

    current_map: dict[str, dict[str, dict]] = {}
    for summary in package_summaries:
        pkg = summary["name"]
        ver_map: dict[str, dict] = {}
        for v in summary.get("versions", []):
            revs = v.get("revisions") or {}
            ver_map[v["version"]] = {
                "folderName": v.get("folderName"),
                "configBlobOid": revs.get("configBlobOid"),
                "folderTreeOid": revs.get("folderTreeOid"),
            }
        current_map[pkg] = ver_map

    log_raw = enricher.git_batch.run_cmd(
        [
            "log",
            "--first-parent",
            "--skip=1",
            f"-n{history_commits}",
            "--format=%H%x00%P%x00%ct",
            reader.commit,
            "--",
            "recipes",
        ],
        bounds["maxTreeBytes"],
    )
    commits = []
    for line in log_raw.decode("utf-8", errors="strict").splitlines():
        if not line:
            continue
        parts = line.split("\x00")
        if len(parts) != 3:
            fail("git", "unexpected git log history line")
        c_oid, p_str, ts_str = parts
        if not OID.fullmatch(c_oid):
            fail("git", "invalid historical commit OID")
        parents = [p for p in p_str.split() if OID.fullmatch(p)]
        commits.append({"commit": c_oid, "parents": parents, "timestamp": int(ts_str)})

    seen_entries: dict[tuple[str, str, str, str], dict] = {}
    history_files_scanned = 0
    truncated = False

    for c_info in commits:
        c_oid = c_info["commit"]
        diff_raw = enricher.git_batch.run_cmd(
            [
                "diff-tree",
                "--root",
                "--no-commit-id",
                "--no-renames",
                "--no-abbrev",
                "-r",
                "-z",
                c_oid,
                "--",
                "recipes",
            ],
            bounds["maxTreeBytes"],
        )
        tokens = diff_raw.split(b"\0")
        idx = 0
        changed_configs: list[tuple[str, str, list[tuple[str, str]]]] = []
        changed_recipe_blobs: dict[tuple[str, str], dict[str, str]] = {}
        while idx + 1 < len(tokens):
            meta_b = tokens[idx]
            path_b = tokens[idx + 1]
            idx += 2
            if not meta_b or not path_b:
                continue
            meta_s = meta_b.decode("ascii", errors="replace")
            if not meta_s.startswith(":"):
                continue
            m_parts = meta_s[1:].split()
            if len(m_parts) < 5:
                continue
            old_oid, new_oid, status = m_parts[2], m_parts[3], m_parts[4]
            rel_path = path_b.decode("utf-8", errors="strict")
            segments = rel_path.split("/")
            if len(segments) == 3 and segments[0] == "recipes" and segments[2] == "config.yml":
                pkg_name = segments[1]
                oids = []
                for tag, oid_val in (("commit_state", new_oid), ("pre_commit_state", old_oid)):
                    if OID.fullmatch(oid_val) and oid_val != "0" * 40:
                        oids.append((tag, oid_val))
                if oids:
                    changed_configs.append((pkg_name, rel_path, oids))
            elif len(segments) == 4 and segments[0] == "recipes" and segments[3] in ("conanfile.py", "conandata.yml"):
                pkg_name, folder_name, fname = segments[1], segments[2], segments[3]
                if OID.fullmatch(new_oid) and new_oid != "0" * 40:
                    changed_recipe_blobs.setdefault((pkg_name, folder_name), {})[fname] = new_oid

        for pkg_name, cfg_rel, oids in changed_configs:
            if history_files_scanned >= MAX_HISTORY_FILES:
                truncated = True
                break
            try:
                check_conan_part(pkg_name, cfg_rel)
            except Error:
                continue
            for state_tag, cfg_oid in oids:
                if history_files_scanned >= MAX_HISTORY_FILES:
                    truncated = True
                    break
                history_files_scanned += 1
                try:
                    cfg_raw = enricher.git_batch.read_blob(cfg_oid, f"{c_oid}:{cfg_rel}")
                    cfg_doc = parse_yaml_bytes(cfg_raw, f"{c_oid}:{cfg_rel}")
                except Error as exc:
                    if exc.code in ("bounds", "git"):
                        raise
                    continue
                versions_map = cfg_doc.get("versions")
                if not isinstance(versions_map, dict):
                    continue
                cur_pkg_versions = current_map.get(pkg_name, {})
                for ver_key, ver_meta in versions_map.items():
                    if not isinstance(ver_meta, dict):
                        continue
                    folder_name = ver_meta.get("folder")
                    if not isinstance(folder_name, str) or not folder_name:
                        continue
                    cur_ver = cur_pkg_versions.get(ver_key)
                    if cur_ver is None:
                        h_status = "removed_in_current"
                    elif cur_ver.get("folderName") != folder_name or cur_ver.get("configBlobOid") != cfg_oid:
                        h_status = "prior_config_revision"
                    else:
                        continue
                    dedup_key = (pkg_name, ver_key, folder_name, cfg_oid)
                    existing = seen_entries.get(dedup_key)
                    commit_obs = {
                        "commit": c_oid,
                        "timestamp": c_info["timestamp"],
                        "state": state_tag,
                    }
                    if existing is None:
                        blob_hints = changed_recipe_blobs.get((pkg_name, folder_name), {})
                        seen_entries[dedup_key] = {
                            "catalogScope": "history",
                            "package": pkg_name,
                            "version": ver_key,
                            "folder": f"recipes/{pkg_name}/{folder_name}",
                            "folderName": folder_name,
                            "coordinate": f"{pkg_name}/{ver_key}",
                            "historyStatus": h_status,
                            "presentInCurrent": cur_ver is not None,
                            "configBlobOid": cfg_oid,
                            "observedConanfileBlobOid": blob_hints.get("conanfile.py"),
                            "observedConandataBlobOid": blob_hints.get("conandata.yml"),
                            "serverRecipeRevisionAvailable": False,
                            "recipePythonExecuted": False,
                            "observedCommits": [commit_obs],
                        }
                    elif len(existing["observedCommits"]) < 16:
                        existing["observedCommits"].append(commit_obs)
        if truncated:
            break

    entries = sorted(
        seen_entries.values(),
        key=lambda e: (e["package"], e["version"], e["folderName"], e["configBlobOid"]),
    )
    by_package: dict[str, list[dict]] = {}
    removed_cnt = 0
    prior_cnt = 0
    for entry in entries:
        by_package.setdefault(entry["package"], []).append(entry)
        if entry["historyStatus"] == "removed_in_current":
            removed_cnt += 1
        else:
            prior_cnt += 1
    for summary in package_summaries:
        summary["historicalVersions"] = by_package.get(summary["name"], [])

    return {
        "enabled": True,
        "requestedCommits": history_commits,
        "commitsWalked": len(commits),
        "commits": commits,
        "entries": entries,
        "byPackage": by_package,
        "historicalVersionsCount": len(entries),
        "removedInCurrentCount": removed_cnt,
        "priorConfigRevisionCount": prior_cnt,
        "truncated": truncated,
    }


class GitSnapshot:
    """Only commit/tree/blob reads for recipes/. No checkout, filters, recipes, or lazy fetch."""

    def __init__(self, repo, revision, git, bounds, paths=("recipes",)):
        if not OID.fullmatch(revision):
            fail("arguments", "--revision must be a full 40-character commit ID")
        self.command = [str(git), "--no-pager", "--no-replace-objects", "-C", str(repo)]
        self.env = {k: v for k, v in os.environ.items() if not k.upper().startswith("GIT_")}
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
            ["ls-tree", "-r", "-t", "-z", "--full-tree", revision, "--", *paths],
            bounds["maxTreeBytes"],
        )
        self.entries: dict[str, tuple[str, str, str]] = {}
        for row in listing.split(b"\0"):
            if not row:
                continue
            try:
                meta, path_bytes = row.split(b"\t", 1)
                mode, kind, oid = meta.decode("ascii").split()
                rel_path = path_bytes.decode("utf-8", errors="strict")
            except (ValueError, UnicodeError):
                fail("snapshot", "invalid Git tree entry")
            if (
                rel_path.startswith("/")
                or "\\" in rel_path
                or any(ord(c) < 32 or ord(c) == 127 for c in rel_path)
                or any(part in ("", ".", "..") for part in rel_path.split("/"))
            ):
                fail("snapshot", "invalid source-relative Git path")
            if not OID.fullmatch(oid) or rel_path in self.entries:
                fail("snapshot", "invalid or duplicate Git tree entry")
            self.entries[rel_path] = (mode, kind, oid)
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
                self.command + args, env=self.env, stdout=subprocess.PIPE, stderr=err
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
            actual, kind, size_str = header.decode("ascii").strip().split()
            size = int(size_str)
        except ValueError:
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


class _Token:
    __slots__ = ("text", "literal")

    def __init__(self, text: str, literal: bool = False):
        self.text = text
        self.literal = literal


def _scan_python_string(text: str, i: int, quote: str, is_raw: bool) -> tuple[str, int]:
    n = len(text)
    triple = i + 1 < n and text[i] == quote and text[i + 1] == quote
    if triple:
        i += 2
    chars: list[str] = []
    while i < n:
        ch = text[i]
        i += 1
        if ch == quote and (not triple or (i + 1 < n and text[i] == quote and text[i + 1] == quote)):
            if triple:
                i += 2
            return "".join(chars), i
        if ch == "\\":
            if i >= n:
                raise ValueError("unterminated Python string escape")
            nxt = text[i]
            i += 1
            if is_raw:
                chars.append("\\")
                chars.append(nxt)
            elif nxt == "\n":
                continue
            elif nxt in ("n", "t", "r"):
                chars.append(" ")
            elif nxt in ("\\", "'", '"'):
                chars.append(nxt)
            else:
                chars.append("\\" + nxt)
        else:
            chars.append(ch)
    raise ValueError("unterminated Python string literal")


def _python_lines(text: str) -> list[tuple[int, list[_Token]]]:
    """Lex logical Python lines without executing or importing anything."""
    text = text.replace("\r\n", "\n").replace("\r", "\n")
    lines: list[tuple[int, list[_Token]]] = []
    line: list[_Token] = []
    depth = 0
    indent = 0
    continuation = False
    i = 0
    n = len(text)

    while i < n:
        c = text[i]
        i += 1
        if c == "#":
            while i < n and text[i] != "\n":
                i += 1
        elif c == "\\" and i < n and text[i] == "\n":
            continuation = True
            i += 1
        elif c == "\n" or (c == ";" and depth == 0):
            if depth == 0 and not continuation:
                if line:
                    lines.append((indent, line))
                    line = []
                if c == "\n":
                    indent = 0
            elif c == "\n" and not line:
                indent = 0
            continuation = False
        elif c.isspace():
            if not line and depth == 0 and not continuation:
                indent += 8 if c == "\t" else 1
        elif c in ("'", '"'):
            val, i = _scan_python_string(text, i, c, is_raw=False)
            line.append(_Token(val, True))
        elif c.isalnum() or c == "_":
            begin = i - 1
            while i < n and (text[i].isalnum() or text[i] == "_"):
                i += 1
            ident = text[begin:i]
            if i < n and text[i] in ("'", '"') and ident.lower() in STRING_PREFIXES:
                prefix = ident.lower()
                quote = text[i]
                i += 1
                val, i = _scan_python_string(text, i, quote, is_raw=("r" in prefix))
                if "f" in prefix:
                    line.append(_Token("f", False))
                line.append(_Token(val, True))
            else:
                line.append(_Token(ident, False))
        else:
            if c in "([{":
                depth += 1
            elif c in ")]}":
                depth -= 1
            if depth < 0 or depth > 128:
                raise ValueError("unbalanced recipe declaration")
            line.append(_Token(c, False))

        if len(line) > 32768:
            raise ValueError("oversized Python declaration")

    if depth != 0:
        raise ValueError("incomplete recipe declaration")
    if line:
        lines.append((indent, line))
    return lines


def _match(line: list[_Token], idx: int, token: str) -> bool:
    return idx < len(line) and not line[idx].literal and line[idx].text == token


def _parse_literal_strings(tokens: list[_Token]) -> tuple[list[str], bool]:
    """Extract literal strings from simple scalar, tuple, or list assignment expressions."""
    values: list[str] = []
    exact = True
    i = 0
    while i < len(tokens):
        tok = tokens[i]
        if tok.literal:
            buf = [tok.text]
            while i + 1 < len(tokens) and tokens[i + 1].literal:
                i += 1
                buf.append(tokens[i].text)
            values.append("".join(buf))
        elif tok.text in (",", "(", ")", "[", "]"):
            pass
        else:
            exact = False
        i += 1
    return values, exact


def _parse_options_dicts(line: list[_Token], is_options_decl: bool) -> dict:
    """Extract literal optionNames, booleanOptions, optionDefaults, and literal default values."""
    out: dict = {}
    if not (_match(line, 2, "{") and _match(line, len(line) - 1, "}")):
        out["dynamic"] = True
        return out
    depth = 0
    names: list[str] = []
    booleans: list[str] = []
    bool_defaults: dict[str, bool] = {}
    raw_defaults: dict[str, object] = {}
    i = 3
    while i + 1 < len(line):
        tok = line[i]
        if not tok.literal and tok.text in "{[(":
            depth += 1
        elif not tok.literal and tok.text in "}])":
            depth -= 1
        elif depth == 0 and tok.literal and _match(line, i + 1, ":") and IDENT_RE.fullmatch(tok.text):
            key = tok.text
            if is_options_decl:
                names.append(key)
                if (
                    i + 7 < len(line)
                    and (_match(line, i + 2, "[") or _match(line, i + 2, "("))
                    and _match(line, i + 4, ",")
                    and (_match(line, i + 6, "]") or _match(line, i + 6, ")"))
                    and (
                        (_match(line, i + 3, "True") and _match(line, i + 5, "False"))
                        or (_match(line, i + 3, "False") and _match(line, i + 5, "True"))
                    )
                ):
                    booleans.append(key)
            else:
                if i + 3 < len(line) and (_match(line, i + 3, ",") or _match(line, i + 3, "}")):
                    val_tok = line[i + 2]
                    if not val_tok.literal and val_tok.text in ("True", "False"):
                        bval = val_tok.text == "True"
                        bool_defaults[key] = bval
                        raw_defaults[key] = bval
                    elif not val_tok.literal and val_tok.text == "None":
                        raw_defaults[key] = None
                    elif val_tok.literal:
                        raw_defaults[key] = val_tok.text
        i += 1

    if is_options_decl:
        if names:
            out["optionNames"] = names
        if booleans:
            out["booleanOptions"] = booleans
    else:
        if bool_defaults:
            out["optionDefaults"] = bool_defaults
        if raw_defaults:
            out["defaultOptions"] = raw_defaults
    return out


class _RequirementState:
    def __init__(self):
        self.guards: list[tuple[int, str, bool]] = []
        self.aliases: dict[str, tuple[int, str, str]] = {}

    def update(self, line: list[_Token], indent: int, conandata: dict, version: str) -> None:
        def attr(idx: int, key: str) -> bool:
            return _match(line, idx, "self") and _match(line, idx + 1, ".") and _match(line, idx + 2, key)

        self.aliases = {k: v for k, v in self.aliases.items() if v[0] <= indent}
        previous = (-1, "", False)
        while self.guards and self.guards[-1][0] >= indent:
            previous = self.guards.pop()

        if _match(line, len(line) - 1, ":"):
            option = ""
            positive = True
            if _match(line, 0, "if"):
                positive = not _match(line, 1, "not")
                idx = 1 if positive else 2
                if attr(idx, "options") and _match(line, idx + 3, "."):
                    if len(line) == idx + 6 and not line[idx + 4].literal and IDENT_RE.fullmatch(line[idx + 4].text):
                        option = line[idx + 4].text
                    elif (
                        len(line) == idx + 9
                        and _match(line, idx + 4, "get_safe")
                        and _match(line, idx + 5, "(")
                        and line[idx + 6].literal
                        and _match(line, idx + 7, ")")
                    ):
                        option = line[idx + 6].text
            elif _match(line, 0, "else") and previous[0] == indent and len(line) == 2:
                option = previous[1]
                positive = not previous[2]
            self.guards.append((indent, option, positive))

        if len(line) >= 3 and not line[0].literal and IDENT_RE.fullmatch(line[0].text) and _match(line, 1, "="):
            key = line[0].text
            self.aliases.pop(key, None)
            if (
                len(line) == 13
                and attr(2, "conan_data")
                and _match(line, 5, "[")
                and line[6].literal
                and _match(line, 7, "]")
                and _match(line, 8, "[")
                and attr(9, "version")
                and _match(line, 12, "]")
            ):
                mapping = line[6].text
                table = conandata.get(mapping)
                if isinstance(table, dict) and isinstance(table.get(version), str):
                    self.aliases[key] = (indent, table[version], f"{mapping}[{version}]")
            elif len(line) == 3 and line[2].literal:
                self.aliases[key] = (indent, line[2].text, "literal")

    def expand(self, text: str) -> tuple[bool, str, dict[str, str]]:
        pos = 0
        out: list[str] = []
        origins: dict[str, str] = {}
        while True:
            start = text.find("{", pos)
            if start < 0:
                out.append(text[pos:])
                break
            out.append(text[pos:start])
            end = text.find("}", start + 1)
            if end < 0:
                return False, "", {}
            key = text[start + 1 : end]
            bound = self.aliases.get(key)
            if bound is None or len(bound[1]) > 128:
                return False, "", {}
            out.append(bound[1])
            origins[key] = bound[2]
            pos = end + 1
        joined = "".join(out)
        if len(joined) > 512 or "}" in joined:
            return False, "", {}
        return True, joined, origins

    def conditions(self, conditional: bool, statement_indent: int, indent: int) -> tuple[bool, list[dict]]:
        when: list[dict] = []
        if not self.guards and statement_indent != indent:
            conditional = True
        for _, option, positive in self.guards:
            if not option:
                conditional = True
            else:
                when.append({"option": option, "equals": positive})
        return conditional, when


def _literal_ref(dependencies: list[dict], value: str, role: str, conditional: bool) -> bool:
    slash = value.find("/")
    if slash <= 0 or slash + 1 >= len(value) or len(value) > 512:
        return False
    dep_name = value[:slash]
    dep_ver = value[slash + 1 :]
    if not CONAN_DEP_NAME_RE.fullmatch(dep_name) or dep_name.endswith(".") or ".." in dep_name:
        return False
    if "{" in dep_ver or "}" in dep_ver or any(ord(c) < 32 or ord(c) == 127 for c in value):
        return False
    edge: dict = {
        "name": dep_name,
        "version": dep_ver,
        "declaration": value,
        "role": role,
    }
    if (
        conditional
        or "@" in dep_ver
        or (("[" in dep_ver or "]" in dep_ver) and not is_conan_range(dep_ver))
    ):
        edge["condition"] = (
            "conditional Python declaration" if conditional else "Conan scope or unsupported range"
        )
    dependencies.append(edge)
    return True


def parse_conanfile_static(text: str, pkg_name: str, version: str, conandata: dict) -> dict:
    """Extract static Conan recipe facts without executing Python or evaluating solvers."""
    facts: dict = {
        "dependencies": [],
        "unresolved": [],
        "methods": [],
        "parseIssues": [],
        "dynamicMetadata": False,
        "conanClassFound": False,
    }
    try:
        lines = _python_lines(text)
    except ValueError as exc:
        facts["dynamicMetadata"] = True
        facts["parseIssues"].append(str(exc))
        facts["unresolved"].append(f"unparsed recipe syntax: {exc}")
        return facts

    state = _RequirementState()
    class_indent = -1
    body_indent = -1
    method_indent = -1
    statement_indent = -1
    method = ""
    conan_class = False
    conan_class_count = 0

    for indent, line in lines:
        if indent <= class_indent:
            class_indent = -1
            conan_class = False

        if _match(line, 0, "class"):
            is_conan = any(
                not t.literal and t.text in ("ConanFile", "ConanFileBase") for t in line
            )
            if is_conan:
                conan_class_count += 1
                conan_class = True
                class_indent = indent
                body_indent = -1
                method_indent = -1
                method = ""
            else:
                conan_class = False
            continue

        if not conan_class:
            continue

        if body_indent < 0:
            body_indent = indent
        if indent <= method_indent:
            method = ""
            method_indent = -1

        if _match(line, 0, "def") and len(line) > 1 and not line[1].literal:
            method = line[1].text
            if method not in facts["methods"]:
                facts["methods"].append(method)
            if method in DYNAMIC_METHODS:
                facts["dynamicMetadata"] = True
            method_indent = indent
            statement_indent = -1
            state = _RequirementState()
            if _match(line, len(line) - 1, ":"):
                continue
        elif method_indent >= 0 and statement_indent < 0:
            statement_indent = indent

        if method in ("requirements", "build_requirements") and indent > method_indent:
            state.update(line, indent, conandata, version)

        if len(line) >= 3 and indent == body_indent and not line[0].literal and _match(line, 1, "="):
            key = line[0].text
            if key in ("options", "default_options"):
                parsed_opts = _parse_options_dicts(line, key == "options")
                if parsed_opts.pop("dynamic", False):
                    facts["dynamicMetadata"] = True
                facts.update(parsed_opts)

            if key == "name" and line[2].literal and len(line) == 3 and line[2].text != pkg_name:
                fail("metadata", f"conanfile name {line[2].text!r} does not match directory {pkg_name!r}")
            if key == "version" and line[2].literal and len(line) == 3 and line[2].text != version:
                fail("metadata", f"conanfile version {line[2].text!r} does not match config version {version!r}")

            if key in (
                "homepage",
                "license",
                "description",
                "package_type",
                "settings",
                "topics",
                "url",
                "required_conan_version",
            ):
                vals, exact = _parse_literal_strings(line[2:])
                if vals:
                    if key == "description":
                        facts["description"] = clean_text(" ".join(vals))
                    elif key == "settings":
                        facts["settings"] = vals
                    elif key == "topics":
                        facts["topics"] = vals
                    elif key == "package_type":
                        facts["packageType"] = vals[0] if len(vals) == 1 else vals
                    elif key == "url":
                        facts["recipeUrl"] = vals[0] if len(vals) == 1 else vals
                    elif key == "required_conan_version":
                        facts["requiredConanVersion"] = vals[0] if len(vals) == 1 else vals
                    else:
                        facts[key] = vals[0] if len(vals) == 1 else vals
                if not exact:
                    facts["dynamicMetadata"] = True

            role = DEPENDENCY_ROLES.get(key)
            if role:
                vals, exact = _parse_literal_strings(line[2:])
                if exact and vals:
                    for item in vals:
                        if not _literal_ref(facts["dependencies"], item, role, False):
                            facts["dynamicMetadata"] = True
                            facts["unresolved"].append(f"{key}:{item}")
                elif not exact:
                    facts["dynamicMetadata"] = True
                    facts["unresolved"].append(key)

        for idx in range(max(0, len(line) - 3)):
            if not (_match(line, idx, "self") and _match(line, idx + 1, ".")):
                continue
            attr_name = line[idx + 2].text if not line[idx + 2].literal else ""
            role = DEPENDENCY_ROLES.get(attr_name)
            if not role:
                continue
            if not _match(line, idx + 3, "("):
                if method in ("requirements", "build_requirements"):
                    facts["dynamicMetadata"] = True
                    facts["unresolved"].append(f"indirect self.{attr_name} in {method}")
                continue

            conditional = idx != 0 or (role == "target" and method != "requirements")
            conditional, when = state.conditions(conditional, statement_indent, indent)
            resolved = (
                idx + 5 < len(line)
                and line[idx + 4].literal
                and (_match(line, idx + 5, ")") or _match(line, idx + 5, ","))
            )
            origins: dict[str, str] = {}
            reference = ""
            if resolved:
                reference = line[idx + 4].text
            elif (
                idx + 6 < len(line)
                and _match(line, idx + 4, "f")
                and line[idx + 5].literal
                and (_match(line, idx + 6, ")") or _match(line, idx + 6, ","))
            ):
                resolved, reference, origins = state.expand(line[idx + 5].text)

            for arg in range(idx + 5, len(line) - 2):
                if _match(line, arg + 1, "="):
                    if _match(line, arg, "build") and _match(line, arg + 2, "True"):
                        role = "build"
                    elif _match(line, arg, "test") and _match(line, arg + 2, "True"):
                        role = "dev"
                    elif (
                        _match(line, arg, "override")
                        or _match(line, arg, "force")
                        or _match(line, arg, "options")
                    ):
                        conditional = True

            if resolved:
                resolved = _literal_ref(facts["dependencies"], reference, role, conditional)
            if resolved:
                edge = facts["dependencies"][-1]
                if origins:
                    edge["versionSources"] = origins
                if when:
                    edge["when"] = when
                if "condition" in edge or "when" in edge:
                    facts["dynamicMetadata"] = True
            else:
                facts["dynamicMetadata"] = True
                facts["unresolved"].append(f"computed self.{attr_name} in {method or '<class>'}")

    if conan_class_count == 1:
        facts["conanClassFound"] = True
    else:
        facts["dynamicMetadata"] = True
        msg = (
            "no statically recognizable ConanFile class"
            if conan_class_count == 0
            else "multiple ConanFile declarations in conanfile.py"
        )
        facts["parseIssues"].append(msg)
        facts["unresolved"].append(msg)

    return facts


def _extract_version_conandata(conandata: dict, version: str, folder_path: str, entries: dict) -> dict:
    """Slice version-scoped raw source/patch/other metadata from parsed conandata.yml."""
    version_data = {}
    for top_key, top_val in conandata.items():
        if isinstance(top_val, dict) and version in top_val:
            version_data[top_key] = deepcopy(top_val[version])

    raw_sources = None
    sources_map = conandata.get("sources")
    if isinstance(sources_map, dict) and version in sources_map:
        raw_sources = deepcopy(sources_map[version])

    raw_patches = None
    patches_map = conandata.get("patches")
    if isinstance(patches_map, dict) and version in patches_map:
        raw_patches = deepcopy(patches_map[version])
        if isinstance(raw_patches, list):
            annotated = []
            for item in raw_patches:
                entry = deepcopy(item)
                if isinstance(entry, dict) and isinstance(entry.get("patch_file"), str):
                    rel = f"{folder_path}/{entry['patch_file']}"
                    entry["patchFileExistsInTree"] = rel in entries and entries[rel][1] == "blob"
                annotated.append(entry)
            raw_patches = annotated

    return {
        "sources": raw_sources,
        "patches": raw_patches,
        "versionData": version_data,
    }


def normalize(
    *,
    pkg_name: str,
    version: str,
    folder: str,
    folder_path: str,
    folder_tree: str,
    registry: str,
    url: str,
    commit: str,
    config_meta: dict,
    config_doc: dict,
    config_text: str,
    conanfile_meta: dict,
    conanfile_text: str,
    conandata_meta: dict | None,
    conandata_text: str | None,
    conandata_doc: dict,
    facts: dict,
    releases: list[dict],
    entries: dict,
) -> dict:
    """Build a metadata-only cx-package/1 record preserving raw Conan recipe/source/revision state."""
    provenance = {
        "transport": "git",
        "format": "conan",
        "git": url,
        "commit": commit,
        "path": conanfile_meta["path"],
    }
    version_slices = _extract_version_conandata(conandata_doc, version, folder_path, entries)
    conan_meta = {
        "reference": f"{pkg_name}/{version}",
        "folder": folder,
        "folderPath": folder_path,
        "folderTree": folder_tree,
        "recipeExecuted": False,
        "solverEvaluated": False,
        "recipeRevisionAvailable": False,
        "binaryRevisionsAvailable": False,
        "configPath": config_meta["path"],
        "configSha256": config_meta["sha256"],
        "configText": config_text,
        "config": deepcopy(config_doc),
        "conanfilePath": conanfile_meta["path"],
        "conanfileSha256": conanfile_meta["sha256"],
        "conanfileText": conanfile_text,
        "conandataPresent": conandata_meta is not None,
        "conandataPath": conandata_meta["path"] if conandata_meta else None,
        "conandataSha256": conandata_meta["sha256"] if conandata_meta else None,
        "conandataText": conandata_text,
        "sources": version_slices["sources"],
        "patches": version_slices["patches"],
        "versionData": version_slices["versionData"],
        "dynamicMetadata": facts["dynamicMetadata"],
        "recipe": {
            key: deepcopy(facts[key])
            for key in (
                "conanClassFound",
                "methods",
                "parseIssues",
                "recipeUrl",
                "requiredConanVersion",
                "topics",
                "defaultOptions",
            )
            if key in facts
        },
        "metadata": {
            "config": config_meta,
            "conanfile": conanfile_meta,
            "conandata": conandata_meta,
        },
    }
    if facts["unresolved"]:
        conan_meta["unresolvedRequirements"] = deepcopy(facts["unresolved"])

    row: dict = {
        "format": "cx-package/1",
        "registry": registry,
        "provider": "conan",
        "name": pkg_name,
        "version": version,
        "locator": f"{registry}:{pkg_name}@{version}",
        "provenance": provenance,
        "dependencies": deepcopy(facts["dependencies"]),
        "source": None,
        "yanked": False,
        "dependenciesResolved": False,
        "revision": None,
        "releases": deepcopy(releases),
        "recipeWarning": (
            "Collector reads metadata only; conanfile.py was not executed and "
            "Conan solver/settings/options were not evaluated."
        ),
        "conan": conan_meta,
    }

    if facts["dynamicMetadata"] or facts["unresolved"]:
        row["metadataWarning"] = (
            "Recipe contains conditional, computed, or dynamic Python metadata "
            "retained raw without execution or evaluation."
        )

    if isinstance(facts.get("description"), str) and facts["description"]:
        row["description"] = facts["description"]
    if isinstance(facts.get("homepage"), str) and facts["homepage"]:
        hp = clean_text(facts["homepage"]).strip()
        if hp:
            row["homepage"] = hp
    if "license" in facts:
        lic = facts["license"]
        if isinstance(lic, str):
            row["license"] = clean_text(lic)
        elif isinstance(lic, list):
            row["license"] = [clean_text(x) for x in lic if isinstance(x, str)]

    for key in ("packageType", "settings", "optionNames", "optionDefaults", "booleanOptions"):
        if key in facts:
            row[key] = deepcopy(facts[key])

    return row


def _validate_folder_rel(folder: str, label: str) -> str:
    if not isinstance(folder, str) or not folder:
        fail("metadata", f"{label}: missing recipe folder")
    catalog.validate_relative_posix_path(folder, label)
    for part in folder.split("/"):
        check_conan_part(part, label)
    return folder


def _publish_collection(output: Path, payload: dict[str, bytes]) -> bool:
    output = Path(output).absolute()
    catalog.ensure_not_link(output, "collection output")
    output.parent.mkdir(parents=True, exist_ok=True)
    catalog.ensure_not_link(output.parent, "collection output parent")

    def verify_existing() -> bool:
        catalog.ensure_not_link(output, "collection output")
        if not output.is_dir() or {p.name for p in output.iterdir()} != set(payload):
            fail("immutable", "existing output is not this collection")
        if any(
            catalog.read_regular_file_bounded(output / k, len(v), k) != v
            for k, v in payload.items()
        ):
            fail("immutable", "existing output is a different collection")
        return False

    if output.exists() or catalog.is_link_or_reparse(output):
        return verify_existing()

    staging = Path(tempfile.mkdtemp(prefix="." + output.name + ".staging-", dir=output.parent))
    try:
        for key, raw in payload.items():
            catalog._write_file_durable(staging / key, raw)
        try:
            catalog._rename_snapshot_exclusive(staging, output)
        except OSError as exc:
            if output.exists() or catalog.is_link_or_reparse(output):
                return verify_existing()
            fail("publication", str(exc))
        catalog._fsync_dir_best_effort(output.parent)
    finally:
        if staging.exists():
            catalog.ensure_not_link(staging, "private staging directory")
            if staging.resolve().parent != output.parent.resolve():
                fail("path", "staging cleanup escaped its intended parent")
            shutil.rmtree(staging)
    return True


def collect(
    repo,
    revision,
    output,
    *,
    git="git",
    url,
    registry="conan",
    bounds=None,
    require_complete_current=False,
):
    if bounds and set(bounds) - set(DEFAULTS):
        fail("arguments", "unknown collector bound")
    bounds = dict(DEFAULTS, **(bounds or {}))
    if any(not nonnegative(x) or x == 0 for x in bounds.values()):
        fail("arguments", "bounds must be positive integers")
    if any(value > DEFAULTS[key] for key, value in bounds.items()):
        fail("arguments", "collector caps may be lowered, not raised")

    check_registry(registry, "registry")
    source_id = "conan-current" if registry == "conan" else f"conan-{registry}-current"
    if (
        not isinstance(url, str)
        or len(url) > 2048
        or any(ord(c) <= 32 or ord(c) == 127 or c == "\\" for c in url)
    ):
        fail("arguments", "invalid logical repository URL")
    try:
        parsed = urlsplit(url)
        parsed.port
    except ValueError:
        fail("arguments", "invalid logical repository URL")
    if (
        parsed.scheme != "https"
        or not parsed.hostname
        or parsed.username
        or parsed.password
        or parsed.query
        or parsed.fragment
    ):
        fail("arguments", "--url must declare a credential-free HTTPS repository identity")

    _require_pyyaml()
    schemas = catalog.SchemaRegistry()
    reader = GitSnapshot(repo, revision, git, bounds, paths=("recipes",))

    failures: list[dict] = []
    records: list[dict] = []
    package_summaries: list[dict] = []
    inputs_by_path: dict[str, dict] = {}
    packages_with_records: set[str] = set()
    packages_with_failures: set[str] = set()

    config_files_count = 0
    config_versions_total = 0
    recipe_folders_seen: set[str] = set()
    unreferenced_folders_total = 0
    conanfile_blobs_seen: set[str] = set()
    conandata_blobs_seen: set[str] = set()
    folders_without_conandata: set[str] = set()
    dynamic_records_count = 0
    static_records_count = 0

    def issue(scope: str, path: str, exc: Error, pkg_name: str | None = None) -> None:
        failures.append(
            {
                "scope": scope,
                "path": path,
                "code": exc.code,
                "message": exc.message[:1500],
            }
        )
        if pkg_name is not None:
            packages_with_failures.add(pkg_name)

    try:
        top_entries = [
            (p, value)
            for p, value in reader.entries.items()
            if p.startswith("recipes/") and p.count("/") == 1
        ]
        for p, value in sorted(top_entries, key=lambda x: x[0]):
            if value[1] != "tree":
                issue(
                    "current",
                    p,
                    Error("metadata", f"expected recipe directory under recipes/, found Git {value[1]}"),
                )

        packages = sorted(
            p.split("/")[1]
            for p, value in top_entries
            if value[1] == "tree"
        )
        if not packages or len(packages) > bounds["maxPackages"]:
            fail("bounds", "empty recipes directory or package directory count exceeded")

        for pkg in packages:
            pkg_dir = f"recipes/{pkg}"
            pkg_failures_before = len(failures)
            try:
                check_conan_part(pkg, pkg_dir)
                catalog.validate_relative_posix_path(pkg_dir, pkg_dir)
            except Error as exc:
                issue("current", pkg_dir, exc, pkg)
                continue

            config_path = f"{pkg_dir}/config.yml"
            if config_path not in reader.entries:
                issue("current", pkg_dir, Error("missing", "missing config.yml"), pkg)
                continue

            try:
                raw_cfg, cfg_meta = reader.blob(config_path)
                inputs_by_path[config_path] = cfg_meta
                config_files_count += 1
                try:
                    cfg_text = raw_cfg.decode("utf-8", errors="strict")
                except UnicodeDecodeError as exc:
                    fail("metadata", f"{config_path}: invalid UTF-8 ({exc})")
                cfg_doc = parse_yaml_bytes(raw_cfg, config_path, allow_empty=False)
                versions_map = cfg_doc.get("versions")
                if not isinstance(versions_map, dict) or not versions_map:
                    fail("metadata", f"{config_path}: missing non-empty versions mapping")
            except Error as exc:
                if exc.code in ("bounds", "git", "integrity", "dependency"):
                    raise
                issue("current", config_path, exc, pkg)
                continue

            config_versions_total += len(versions_map)
            if config_versions_total > bounds["maxVersions"]:
                fail("bounds", "declared config.yml version count exceeded")

            # Discover immediate child directories under recipes/<pkg>/ for coverage transparency.
            pkg_subtrees = sorted(
                p[len(pkg_dir) + 1 :]
                for p, val in reader.entries.items()
                if p.startswith(pkg_dir + "/") and p.count("/") == 2 and val[1] == "tree"
            )

            valid_version_specs: list[tuple[str, str, str]] = []
            referenced_folders: set[str] = set()
            releases: list[dict] = []

            for ver_key, ver_spec in versions_map.items():
                ver_label = f"{config_path}#{ver_key}"
                try:
                    check_conan_part(ver_key, ver_label)
                    if not isinstance(ver_spec, dict):
                        fail("metadata", f"{ver_label}: version entry must be a mapping")
                    folder = _validate_folder_rel(ver_spec.get("folder"), ver_label)
                    folder_path = f"{pkg_dir}/{folder}"
                    if folder_path not in reader.entries or reader.entries[folder_path][1] != "tree":
                        fail("missing", f"{folder_path}: recipe folder does not exist in snapshot")
                    conanfile_path = f"{folder_path}/conanfile.py"
                    if conanfile_path not in reader.entries:
                        fail("missing", f"{conanfile_path}: missing conanfile.py")
                    referenced_folders.add(folder.split("/", 1)[0])
                    valid_version_specs.append((ver_key, folder, folder_path))
                    releases.append({"version": ver_key, "yanked": False, "folder": folder_path})
                except Error as exc:
                    if exc.code in ("bounds", "git", "integrity", "dependency"):
                        raise
                    issue("current", ver_label, exc, pkg)

            unreferenced = sorted(set(pkg_subtrees) - referenced_folders)
            unreferenced_folders_total += len(unreferenced)

            # Read and cache unique recipe folders for this package once.
            folder_cache: dict[str, dict] = {}
            folder_errors: dict[str, Error] = {}
            for _, folder, folder_path in valid_version_specs:
                if folder_path in folder_cache or folder_path in folder_errors:
                    continue
                recipe_folders_seen.add(folder_path)
                conanfile_path = f"{folder_path}/conanfile.py"
                conandata_path = f"{folder_path}/conandata.yml"
                try:
                    raw_py, py_meta = reader.blob(conanfile_path)
                    inputs_by_path[conanfile_path] = py_meta
                    conanfile_blobs_seen.add(conanfile_path)
                    try:
                        py_text = raw_py.decode("utf-8", errors="strict")
                    except UnicodeDecodeError as exc:
                        fail("metadata", f"{conanfile_path}: invalid UTF-8 ({exc})")
                    if "\x00" in py_text:
                        fail("metadata", f"{conanfile_path}: unexpected NUL byte")

                    if conandata_path in reader.entries:
                        raw_data, data_meta = reader.blob(conandata_path)
                        inputs_by_path[conandata_path] = data_meta
                        conandata_blobs_seen.add(conandata_path)
                        try:
                            data_text = raw_data.decode("utf-8", errors="strict")
                        except UnicodeDecodeError as exc:
                            fail("metadata", f"{conandata_path}: invalid UTF-8 ({exc})")
                        data_doc = parse_yaml_bytes(raw_data, conandata_path, allow_empty=True)
                    else:
                        data_meta = None
                        data_text = None
                        data_doc = {}
                        folders_without_conandata.add(folder_path)

                    folder_cache[folder_path] = {
                        "folderTree": reader.entries[folder_path][2],
                        "conanfileMeta": py_meta,
                        "conanfileText": py_text,
                        "conandataMeta": data_meta,
                        "conandataText": data_text,
                        "conandataDoc": data_doc,
                    }
                except Error as exc:
                    if exc.code in ("bounds", "git", "integrity", "dependency"):
                        raise
                    folder_errors[folder_path] = exc

            version_records_meta: list[dict] = []
            for ver_key, folder, folder_path in sorted(valid_version_specs, key=lambda x: x[0]):
                rec_label = f"{folder_path}@{ver_key}"
                if folder_path in folder_errors:
                    issue("current", rec_label, folder_errors[folder_path], pkg)
                    continue
                bundle = folder_cache[folder_path]
                try:
                    facts = parse_conanfile_static(
                        bundle["conanfileText"], pkg, ver_key, bundle["conandataDoc"]
                    )
                    row = normalize(
                        pkg_name=pkg,
                        version=ver_key,
                        folder=folder,
                        folder_path=folder_path,
                        folder_tree=bundle["folderTree"],
                        registry=registry,
                        url=url,
                        commit=reader.commit,
                        config_meta=cfg_meta,
                        config_doc=cfg_doc,
                        config_text=cfg_text,
                        conanfile_meta=bundle["conanfileMeta"],
                        conanfile_text=bundle["conanfileText"],
                        conandata_meta=bundle["conandataMeta"],
                        conandata_text=bundle["conandataText"],
                        conandata_doc=bundle["conandataDoc"],
                        facts=facts,
                        releases=releases,
                        entries=reader.entries,
                    )
                    catalog.validate_package_record(
                        row,
                        schemas,
                        rec_label,
                        expected_provider="conan",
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
                    schemas.validate(schemas.shard_record, downstream, rec_label + " downstream record")
                    if len(catalog.canonical_json_bytes(downstream)) + 1 > bounds["maxRecordBytes"]:
                        fail("bounds", f"{rec_label}: normalized record byte budget exceeded")
                    records.append(row)
                    packages_with_records.add(pkg)
                    if row["conan"]["dynamicMetadata"]:
                        dynamic_records_count += 1
                    else:
                        static_records_count += 1
                    enricher = _get_enricher(reader, bounds)
                    version_records_meta.append(
                        enricher.build_version_meta(
                            pkg,
                            ver_key,
                            folder_path,
                            config_path,
                            row,
                            downstream,
                        )
                    )
                except Error as exc:
                    if exc.code in ("bounds", "git", "integrity", "dependency"):
                        raise
                    issue("current", rec_label, exc, pkg)

            enricher = _get_enricher(reader, bounds)
            pkg_extra = enricher.build_package_extra(pkg, config_path, unreferenced)
            package_summaries.append(
                {
                    "name": pkg,
                    "catalogScope": pkg_extra["catalogScope"],
                    "configPath": config_path,
                    "configMetadata": cfg_meta,
                    "config": cfg_doc,
                    "revisions": pkg_extra["revisions"],
                    "versions": version_records_meta,
                    "unreferencedFolders": unreferenced,
                    "unreferencedFolderDetails": pkg_extra["unreferencedFolderDetails"],
                    "materialBoundaries": pkg_extra["materialBoundaries"],
                    "packageFailures": failures[pkg_failures_before:],
                }
            )

        records.sort(key=lambda r: (r["name"], r["version"]))

        raw_history_commits = bounds.get("historyCommits", 0)
        if (
            isinstance(raw_history_commits, bool)
            or not isinstance(raw_history_commits, int)
            or raw_history_commits < 0
        ):
            fail("arguments", "historyCommits must be a non-negative integer")
        if raw_history_commits > MAX_HISTORY_COMMITS:
            fail("bounds", f"historyCommits exceeds limit ({MAX_HISTORY_COMMITS})")

        enricher = _get_enricher(reader, bounds)
        history_result = collect_git_history(
            reader,
            enricher,
            package_summaries,
            raw_history_commits,
            bounds,
        )
        boundary_stats = enricher.aggregate_stats(package_summaries)

        complete = (
            len(packages_with_records) == len(packages)
            and len(records) == config_versions_total
            and not any(x["scope"] == "current" for x in failures)
        )
        if require_complete_current and not complete:
            fail(
                "coverage",
                f"current recipes directory incomplete: {len(packages_with_records)}/{len(packages)} "
                f"packages, {len(records)}/{config_versions_total} versions; see metadata failures",
            )
        if not records:
            fail("coverage", "no valid current Conan recipe metadata collected")

        errors = [
            f"{x['scope']}:{x['path']}: {x['message']}"[:2048]
            for x in failures[:1000]
        ]
        if len(failures) > 1000:
            errors.append(f"{len(failures) - 1000} additional failures are recorded in collection.json")

        historical_present = history_result["historicalVersionsCount"] > 0
        history_walked = history_result["enabled"] and history_result["commitsWalked"] > 0

        gaps = [
            "Public Conan Center Index Git snapshot provides Git commit/tree/blob OIDs only and does not expose Conan v2 server recipe revisions (RREV), binary package revisions (PREV), or prebuilt platform package IDs; no Conan server calls were made.",
            (
                f"Bounded Git history walked {history_result['commitsWalked']} prior commit(s) and recorded {history_result['historicalVersionsCount']} separated historical version entry/entries in history.jsonl and packages.jsonl; current records.jsonl and currentCatalog remain strictly current-directory scoped."
                if history_result["enabled"]
                else "Historical Git commits and prior repository states were not loaded; only versions declared in current recipes/<package>/config.yml are enumerated."
            ),
            "Records are metadata-only (source=null) with declared conandata.yml source/patch boundaries and static AST condition extraction; no Python recipes were executed, no upstream sources were fetched or hash-verified, and no target/settings/options or dependency solver evaluation was run.",
        ]
        if dynamic_records_count > 0:
            gaps.append(
                f"{dynamic_records_count} recipe version record(s) contain conditional, computed, or dynamic Python metadata extracted statically via AST and retained partial without Python execution."
            )
        if boundary_stats["versionsWithMissingSnapshotPatches"] > 0:
            gaps.append(
                f"{boundary_stats['versionsWithMissingSnapshotPatches']} recipe version(s) declare conandata.yml patch_file path(s) missing from the Git snapshot."
            )

        coverage = {
            "status": "partial",
            "scope": "current",
            "currentCatalog": complete,
            "historicalVersions": historical_present,
            "targets": [],
            "truncated": False,
            "expectedRecords": max(len(records), config_versions_total),
            "expectedPackages": len(packages),
            "actualScope": (
                "current Conan Center Index recipes directory (config.yml version map, static AST conanfile.py conditions, conandata.yml material boundaries, and Git OIDs) plus separated bounded Git history (history.jsonl)"
                if history_result["enabled"]
                else "current Conan Center Index recipes directory (config.yml version map, static AST conanfile.py conditions, conandata.yml material boundaries, and Git OIDs; historical commits not walked)"
            ),
            "gaps": gaps,
            "errors": errors,
        }

        limitations = {
            "currentDirectoryEnumerated": complete,
            "historicalCommitsWalked": history_walked,
            "historicalScanRequested": history_result["enabled"],
            "historySeparatedFromCurrent": True,
            "gitSnapshotRevisionsRecorded": True,
            "serverRecipeRevisionsAvailable": False,
            "serverBinaryRevisionsAvailable": False,
            "staticAstConditionsExtracted": True,
            "declaredSourceBoundariesRecorded": True,
            "upstreamSourcesFetched": False,
            "upstreamSourcesVerified": False,
            "prebuiltBinariesAvailable": False,
            "targetsEvaluated": False,
            "recipePythonExecuted": False,
            "solverEvaluated": False,
            "consumerReadyProven": False,
            "dynamicRecipesMarkedPartial": True,
        }

        records_jsonl = b"".join(catalog.canonical_json_bytes(x) + b"\n" for x in records)
        packages_jsonl = b"".join(catalog.canonical_json_bytes(x) + b"\n" for x in package_summaries)

        ingest: dict = {
            "format": "cx-upstream-ingest/1",
            "schema": 1,
            "compression": "gzip",
            "sources": [
                {
                    "id": source_id,
                    "provider": "conan",
                    "registry": registry,
                    "snapshot": {
                        "transport": "git",
                        "commit": reader.commit,
                        "url": url,
                        "adapterVersion": "cx-conan-collector/1",
                    },
                    "coverage": coverage,
                    "files": ["records.jsonl"],
                }
            ],
        }
        if len(records_jsonl) > catalog.DEFAULT_BOUNDS["maxInputFileBytes"]:
            if len(records_jsonl) > 536870912:
                fail("bounds", "records.jsonl exceeds cx-upstream-ingest/1 maxInputFileBytes ceiling (512 MiB)")
            ingest["bounds"] = {"maxInputFileBytes": 536870912}

        schemas.validate(schemas.ingest, ingest, "collector ingest")

        payload = {
            "records.jsonl": records_jsonl,
            "packages.jsonl": packages_jsonl,
            "ingest.json": catalog.pretty_json_bytes(ingest),
        }
        if history_result["enabled"]:
            payload["history.jsonl"] = b"".join(
                catalog.canonical_json_bytes(x) + b"\n" for x in history_result["entries"]
            )

        counts = {
            "packageDirectories": len(packages),
            "packagesWithRecords": len(packages_with_records),
            "packagesWithFailures": len(packages_with_failures),
            "configFiles": config_files_count,
            "configVersions": config_versions_total,
            "records": len(records),
            "recipeFolders": len(recipe_folders_seen),
            "unreferencedFolders": unreferenced_folders_total,
            "unreferencedTestPackages": boundary_stats["unreferencedTestPackages"],
            "unreferencedRecipeFolders": boundary_stats["unreferencedRecipeFolders"],
            "conanfileBlobs": len(conanfile_blobs_seen),
            "conandataBlobs": len(conandata_blobs_seen),
            "foldersWithoutConandata": len(folders_without_conandata),
            "dynamicRecipes": dynamic_records_count,
            "staticOnlyRecipes": static_records_count,
            "astParsedVersions": boundary_stats["astParsedVersions"],
            "versionsWithConditionAxes": boundary_stats["versionsWithConditionAxes"],
            "versionsWithConditionalDependencies": boundary_stats["versionsWithConditionalDependencies"],
            "versionsWithDeclaredSources": boundary_stats["versionsWithDeclaredSources"],
            "versionsWithDeclaredPatches": boundary_stats["versionsWithDeclaredPatches"],
            "versionsWithMissingSnapshotPatches": boundary_stats["versionsWithMissingSnapshotPatches"],
            "historyCommitsWalked": history_result["commitsWalked"],
            "historicalVersionEntries": history_result["historicalVersionsCount"],
            "historicalRemovedInCurrent": history_result["removedInCurrentCount"],
            "historicalPriorConfigRevisions": history_result["priorConfigRevisionCount"],
            "failures": len(failures),
            "readBlobBytes": reader.total,
            "enrichmentBlobBytes": boundary_stats["enrichmentBlobBytes"],
        }

        catalog_boundaries = {
            "currentVsHistory": {
                "currentCatalogFile": "records.jsonl",
                "currentCatalogScope": "current",
                "historySeparated": True,
                "historyIncluded": history_result["enabled"],
                "historyFile": "history.jsonl" if history_result["enabled"] else None,
                "historyMixedIntoCurrentRecords": False,
            },
            "revisionBoundary": {
                "gitCommit": reader.commit,
                "gitRootTree": reader.tree,
                "gitTreeAndBlobOidsRecorded": True,
                "serverRecipeRevisionAvailable": False,
                "serverBinaryRevisionAvailable": False,
            },
            "conditionBoundary": {
                "staticAstExtracted": True,
                "recipePythonExecuted": False,
                "targetSettingsEvaluated": False,
                "solverEvaluated": False,
            },
            "materialBoundary": {
                "recipeFilesInSnapshot": True,
                "upstreamSourcesFetched": False,
                "upstreamSourcesVerified": False,
                "testPackageExcludedFromRuntime": True,
                "prebuiltBinariesAvailable": False,
            },
        }

        report: dict = {
            "format": "cx-conan-collection/1",
            "schema": 1,
            "revision": reader.commit,
            "rootTree": reader.tree,
            "url": url,
            "registry": registry,
            "bounds": bounds,
            "coverage": coverage,
            "limitations": limitations,
            "catalogBoundaries": catalog_boundaries,
            "producer": {
                "ingestFormat": ingest["format"],
                "recordFormat": catalog.RECORD_FORMAT,
                "sourceId": source_id,
                "adapterVersion": ingest["sources"][0]["snapshot"]["adapterVersion"],
                "recordsFile": "records.jsonl",
                "packagesFile": "packages.jsonl",
                "historyFile": "history.jsonl" if history_result["enabled"] else None,
            },
            "history": {
                "enabled": history_result["enabled"],
                "requestedCommits": history_result["requestedCommits"],
                "commitsWalked": history_result["commitsWalked"],
                "truncated": history_result["truncated"],
                "historicalVersionsCount": history_result["historicalVersionsCount"],
                "removedInCurrentCount": history_result["removedInCurrentCount"],
                "priorConfigRevisionCount": history_result["priorConfigRevisionCount"],
                "commits": history_result["commits"],
            },
            "counts": counts,
            "failures": failures,
            "inputs": [inputs_by_path[k] for k in sorted(inputs_by_path)],
            "files": {
                key: {"sha256": hashlib.sha256(value).hexdigest(), "bytes": len(value)}
                for key, value in payload.items()
            },
        }
        report["collectionId"] = hashlib.sha256(catalog.canonical_json_bytes(report)).hexdigest()
        payload["collection.json"] = catalog.pretty_json_bytes(report)

        if sum(len(value) for value in payload.values()) > bounds["maxOutputBytes"]:
            fail("bounds", "collection output byte budget exceeded")
    finally:
        enricher_ref = getattr(reader, "_cx_enricher", None)
        if enricher_ref is not None:
            enricher_ref.close()
        reader.close()

    changed = _publish_collection(output, payload)
    return {
        "format": "cx-conan-collect-result/1",
        "ok": True,
        "changed": changed,
        "collectionId": report["collectionId"],
        "out": str(Path(output).absolute()),
        "counts": report["counts"],
        "coverage": coverage,
        "limitations": limitations,
        "collectionSha256": hashlib.sha256(payload["collection.json"]).hexdigest(),
    }


def main(argv=None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--repo", required=True, type=Path)
    parser.add_argument("--revision", required=True, help="full immutable 40-hex commit ID")
    parser.add_argument("--url", required=True, help="explicit logical HTTPS repository identity")
    parser.add_argument("--out", required=True, type=Path)
    parser.add_argument("--registry", default="conan")
    parser.add_argument("--git", default="git")
    parser.add_argument("--require-complete-current", action="store_true")
    parser.add_argument(
        "--history-commits",
        type=int,
        default=0,
        help="optional bounded count of prior first-parent Git commits to walk for separated history metadata (default 0: current directory only)",
    )
    for key, value in DEFAULTS.items():
        parser.add_argument(
            "--" + re.sub(r"([A-Z])", lambda m: "-" + m[0].lower(), key),
            type=int,
            default=value,
            dest=key,
        )
    args = parser.parse_args(argv)
    try:
        if args.history_commits < 0 or args.history_commits > MAX_HISTORY_COMMITS:
            fail("bounds", f"--history-commits must be between 0 and {MAX_HISTORY_COMMITS}")
        run_bounds = {key: getattr(args, key) for key in DEFAULTS}
        if args.history_commits > 0:
            run_bounds["historyCommits"] = args.history_commits
        result = collect(
            args.repo,
            args.revision,
            args.out,
            git=args.git,
            url=args.url,
            registry=args.registry,
            require_complete_current=args.require_complete_current,
            bounds=run_bounds,
        )
        print(json.dumps(result, ensure_ascii=True, indent=2))
        return 0
    except (Error, OSError, UnicodeError) as exc:
        print(
            json.dumps(
                {
                    "format": "cx-conan-collect-error/1",
                    "ok": False,
                    "error": {
                        "code": getattr(exc, "code", "io"),
                        "message": str(exc),
                    },
                },
                ensure_ascii=True,
            )
        )
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
