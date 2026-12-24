#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Collect metadata-only records from a pinned local xmake-repo Git commit."""
from __future__ import annotations

import argparse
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
import vcpkg_catalog as vcpkg

Error = catalog.CatalogError
OID = re.compile(r"[0-9a-f]{40}\Z")
PKG = re.compile(r"[A-Za-z0-9][A-Za-z0-9_.+-]*\Z")
from collections import namedtuple

DEFAULTS = {"maxTreeBytes": 32*1024*1024, "maxBlobBytes": 4*1024*1024,
            "maxTotalBlobBytes": 128*1024*1024, "maxOutputBytes": 128*1024*1024,
            "maxRecordBytes": 1024*1024, "maxEntries": 200000, "maxPackages": 20000}

_Token = namedtuple("_Token", "kind value line start end")
_IDENT_RE = re.compile(r"[A-Za-z_][A-Za-z0-9_]*")
_NUMBER_RE = re.compile(r"0[xX][0-9A-Fa-f]+(?:\.[0-9A-Fa-f]*)?(?:[pP][+-]?\d+)?|\d+(?:\.\d*)?(?:[eE][+-]?\d+)?|\.\d+(?:[eE][+-]?\d+)?")
_LUA_KEYWORDS = frozenset({
    "and", "break", "do", "else", "elseif", "end", "false", "for", "function",
    "goto", "if", "in", "local", "nil", "not", "or", "repeat", "return",
    "then", "true", "until", "while",
})
_TWO_CHAR_OPS = frozenset({"..", "==", "~=", "<=", ">=", "::", "//", "<<", ">>"})
_SIMPLE_ESCAPES = {
    "a": "\a", "b": "\b", "f": "\f", "n": "\n", "r": "\r",
    "t": "\t", "v": "\v", "\\": "\\", "\"": "\"", "'": "'",
}
_HOOK_FUNCS = frozenset({
    "on_load", "on_install", "on_fetch", "on_download", "on_test", "on_check",
    "on_config", "on_package", "on_component", "before_load", "after_load",
    "before_install", "after_install", "before_fetch", "after_fetch",
    "before_download", "after_download", "before_test", "after_test",
    "before_check", "after_check", "before_config", "after_config",
    "before_package", "after_package",
})
_PLAT_PREDICATES = frozenset({
    "is_plat", "is_arch", "is_host", "is_subhost", "is_subarch",
    "is_mode", "is_kind", "is_config", "has_config",
})
_PKG_BOOL_PREDICATES = frozenset({
    "is_library", "is_binary", "is_headeronly", "is_cross", "is_debug",
})
_DYNAMIC_OS_CALLS = frozenset({"host", "arch", "subhost", "subarch"})
_DYNAMIC_PKG_QUERIES = frozenset({"plat", "arch", "subhost", "subarch", "version"})
_DYNAMIC_LOADERS = frozenset({"includes", "import", "load", "loadstring", "dofile"})
_MAX_SNIPPET = 256
_MAX_BLOCK_DEPTH = 256


def _clip_text(text, limit=_MAX_SNIPPET):
    compact = " ".join(text.split())
    return compact if len(compact) <= limit else compact[:limit - 3] + "..."


def _has_template(text):
    return "${" in text or "$(" in text


def _tokens_snippet(tokens, source, limit=_MAX_SNIPPET):
    if not tokens:
        return ""
    return _clip_text(source[tokens[0].start:tokens[-1].end], limit)


def _match_long_open(source, pos):
    n = len(source)
    if pos >= n or source[pos] != "[":
        return None
    j = pos + 1
    while j < n and source[j] == "=":
        j += 1
    if j < n and source[j] == "[":
        return j - pos - 1, j + 1
    return None


def _scan_quoted_string(source, start):
    quote = source[start]
    i = start + 1
    n = len(source)
    out = []
    lines = 0
    while i < n:
        c = source[i]
        if c == quote:
            return "".join(out), i + 1, lines, None
        if c in ("\n", "\r"):
            return "".join(out), i, lines, "unterminated quoted string"
        if c == "\\":
            i += 1
            if i >= n:
                return "".join(out), i, lines, "unterminated escape"
            esc = source[i]
            if esc == "\r":
                lines += 1
                i += 2 if i + 1 < n and source[i + 1] == "\n" else 1
                out.append("\n")
                continue
            if esc == "\n":
                lines += 1
                i += 1
                out.append("\n")
                continue
            if esc == "z":
                i += 1
                while i < n and source[i] in " \t\f\v\r\n":
                    if source[i] == "\n":
                        lines += 1
                    elif source[i] == "\r":
                        lines += 1
                        if i + 1 < n and source[i + 1] == "\n":
                            i += 1
                    i += 1
                continue
            if esc in _SIMPLE_ESCAPES:
                out.append(_SIMPLE_ESCAPES[esc])
                i += 1
                continue
            if esc == "x" and i + 2 < n and all(ch in "0123456789abcdefABCDEF" for ch in source[i + 1:i + 3]):
                out.append(chr(int(source[i + 1:i + 3], 16)))
                i += 3
                continue
            if esc == "u" and i + 1 < n and source[i + 1] == "{":
                end_brace = source.find("}", i + 2)
                if end_brace != -1 and end_brace <= i + 10:
                    hex_part = source[i + 2:end_brace]
                    if hex_part and all(ch in "0123456789abcdefABCDEF" for ch in hex_part):
                        cp = int(hex_part, 16)
                        if cp <= 0x10FFFF:
                            out.append(chr(cp))
                            i = end_brace + 1
                            continue
            if esc.isdigit():
                end_d = i + 1
                while end_d < n and end_d < i + 3 and source[end_d].isdigit():
                    end_d += 1
                val = int(source[i:end_d])
                if val <= 255:
                    out.append(chr(val))
                else:
                    out.append("?")
                i = end_d
                continue
            out.append(esc)
            i += 1
            continue
        out.append(c)
        i += 1
    return "".join(out), n, lines, "unterminated quoted string"


def _tokenize_lua(source):
    """Linear-time non-executing Lua lexer stripping comments and preserving string literals."""
    tokens = []
    warnings = []
    n = len(source)
    i = 0
    line = 1
    while i < n:
        ch = source[i]
        if ch in " \t\f\v":
            i += 1
            continue
        if ch == "\r":
            i += 2 if i + 1 < n and source[i + 1] == "\n" else 1
            line += 1
            continue
        if ch == "\n":
            i += 1
            line += 1
            continue
        if ch == "-" and i + 1 < n and source[i + 1] == "-":
            opened = _match_long_open(source, i + 2) if i + 2 < n else None
            if opened is not None:
                eq_count, body_start = opened
                close_seq = "]" + "=" * eq_count + "]"
                end_idx = source.find(close_seq, body_start)
                if end_idx == -1:
                    warnings.append(f"line {line}: unterminated long comment")
                    break
                line += source[i:end_idx + len(close_seq)].count("\n")
                i = end_idx + len(close_seq)
                continue
            nl = source.find("\n", i + 2)
            cr = source.find("\r", i + 2)
            candidates = [p for p in (nl, cr) if p != -1]
            i = min(candidates) if candidates else n
            continue
        if ch == "[":
            opened = _match_long_open(source, i)
            if opened is not None:
                eq_count, body_start = opened
                close_seq = "]" + "=" * eq_count + "]"
                end_idx = source.find(close_seq, body_start)
                if end_idx == -1:
                    warnings.append(f"line {line}: unterminated long string")
                    break
                raw_val = source[body_start:end_idx]
                if raw_val.startswith("\r\n"):
                    raw_val = raw_val[2:]
                elif raw_val.startswith("\n"):
                    raw_val = raw_val[1:]
                end_pos = end_idx + len(close_seq)
                tokens.append(_Token("STRING", raw_val, line, i, end_pos))
                line += source[i:end_pos].count("\n")
                i = end_pos
                continue
        if ch in ('"', "'"):
            val, next_i, line_delta, err = _scan_quoted_string(source, i)
            if err:
                warnings.append(f"line {line}: {err}")
            tokens.append(_Token("STRING", val, line, i, next_i))
            line += line_delta
            i = next_i
            continue
        m = _IDENT_RE.match(source, i)
        if m:
            word = m.group(0)
            kind = "KW" if word in _LUA_KEYWORDS else "IDENT"
            tokens.append(_Token(kind, word, line, i, m.end()))
            i = m.end()
            continue
        if ch.isdigit() or (ch == "." and i + 1 < n and source[i + 1].isdigit()):
            m = _NUMBER_RE.match(source, i)
            if m:
                tokens.append(_Token("NUMBER", m.group(0), line, i, m.end()))
                i = m.end()
                continue
        if source.startswith("...", i):
            tokens.append(_Token("OP", "...", line, i, i + 3))
            i += 3
            continue
        two = source[i:i + 2]
        if two in _TWO_CHAR_OPS:
            tokens.append(_Token("OP", two, line, i, i + 2))
            i += 2
            continue
        tokens.append(_Token("PUNCT", ch, line, i, i + 1))
        i += 1
    return tokens, warnings


def _build_pair_map(tokens):
    """Precompute matching delimiter indices for (), {}, and [] in O(N)."""
    pairs = {}
    stack = []
    match_close = {"(": ")", "{": "}", "[": "]"}
    unbalanced = False
    for idx, tok in enumerate(tokens):
        if tok.kind != "PUNCT":
            continue
        if tok.value in match_close:
            stack.append((idx, match_close[tok.value]))
        elif tok.value in (")", "}", "]"):
            if stack and stack[-1][1] == tok.value:
                open_idx, _ = stack.pop()
                pairs[open_idx] = idx
                pairs[idx] = open_idx
            else:
                unbalanced = True
    if stack:
        unbalanced = True
    return pairs, unbalanced


def _split_call_args(tokens, open_idx, close_idx, stop_on_function=False):
    """Split call argument token slices and locate the first function-literal token if any."""
    args = []
    current = []
    nest = 0
    block_depth = 0
    awaiting_do = False
    func_tok_idx = None
    for k in range(open_idx + 1, close_idx):
        tok = tokens[k]
        if nest == 0 and block_depth == 0 and tok.kind == "KW" and tok.value == "function":
            if func_tok_idx is None:
                func_tok_idx = k
            if stop_on_function:
                if current:
                    args.append(current)
                return args, func_tok_idx
        if tok.kind == "PUNCT":
            if tok.value in ("(", "{", "["):
                nest += 1
            elif tok.value in (")", "}", "]") and nest > 0:
                nest -= 1
            elif tok.value == "," and nest == 0 and block_depth == 0:
                args.append(current)
                current = []
                continue
        elif tok.kind == "KW":
            if tok.value in ("for", "while"):
                block_depth += 1
                awaiting_do = True
            elif tok.value == "do":
                if awaiting_do:
                    awaiting_do = False
                else:
                    block_depth += 1
            elif tok.value in ("if", "function", "repeat"):
                block_depth += 1
            elif tok.value in ("end", "until") and block_depth > 0:
                block_depth -= 1
        current.append(tok)
    if current:
        args.append(current)
    return args, func_tok_idx


def _extract_static_value(vtokens, source, depth=0):
    if not vtokens:
        return None, True
    if len(vtokens) == 1:
        t = vtokens[0]
        if t.kind == "STRING":
            if _has_template(t.value):
                return None, True
            return t.value, False
        if t.kind == "NUMBER":
            try:
                return (int(t.value, 0) if t.value.lower().startswith("0x") else (int(t.value) if "." not in t.value and "e" not in t.value.lower() else float(t.value))), False
            except ValueError:
                return t.value, False
        if t.kind == "KW":
            if t.value == "true":
                return True, False
            if t.value == "false":
                return False, False
            if t.value == "nil":
                return None, False
    if depth < 3 and vtokens[0].kind == "PUNCT" and vtokens[0].value == "{" and vtokens[-1].kind == "PUNCT" and vtokens[-1].value == "}":
        return _extract_static_table(vtokens, source, depth + 1)
    return None, True


def _extract_static_table(ttokens, source, depth=0):
    """Extract static literal keys/items from a Lua table constructor without executing Lua."""
    entries = []
    current = []
    nest = 0
    block_depth = 0
    awaiting_do = False
    for tok in ttokens[1:-1]:
        if tok.kind == "PUNCT":
            if tok.value in ("(", "{", "["):
                nest += 1
            elif tok.value in (")", "}", "]") and nest > 0:
                nest -= 1
            elif tok.value in (",", ";") and nest == 0 and block_depth == 0:
                if current:
                    entries.append(current)
                    current = []
                continue
        elif tok.kind == "KW":
            if tok.value in ("for", "while"):
                block_depth += 1
                awaiting_do = True
            elif tok.value == "do":
                if awaiting_do:
                    awaiting_do = False
                else:
                    block_depth += 1
            elif tok.value in ("if", "function", "repeat"):
                block_depth += 1
            elif tok.value in ("end", "until") and block_depth > 0:
                block_depth -= 1
        current.append(tok)
    if current:
        entries.append(current)
    named = {}
    positional = []
    has_dynamic = False
    for item in entries:
        if len(item) >= 3 and item[0].kind == "IDENT" and item[1].kind == "PUNCT" and item[1].value == "=":
            val, dyn = _extract_static_value(item[2:], source, depth)
            has_dynamic = has_dynamic or dyn
            named[item[0].value] = _tokens_snippet(item[2:], source) if dyn else val
        elif (len(item) >= 5 and item[0].kind == "PUNCT" and item[0].value == "["
              and item[1].kind == "STRING" and item[2].kind == "PUNCT" and item[2].value == "]"
              and item[3].kind == "PUNCT" and item[3].value == "="):
            val, dyn = _extract_static_value(item[4:], source, depth)
            has_dynamic = has_dynamic or dyn
            named[item[1].value] = _tokens_snippet(item[4:], source) if dyn else val
        else:
            val, dyn = _extract_static_value(item, source, depth)
            has_dynamic = has_dynamic or dyn
            positional.append(_tokens_snippet(item, source) if dyn else val)
    if named and positional:
        return {"fields": named, "items": positional}, has_dynamic
    if named:
        return named, has_dynamic
    return positional, has_dynamic


def _parse_hook_selector(raw):
    negated = False
    host = False
    body = raw.strip()
    while body.startswith(("!", "@")):
        if body[0] == "!":
            negated = True
        else:
            host = True
        body = body[1:]
    plat = None
    arch = None
    if "|" in body:
        p_part, a_part = body.split("|", 1)
        plat = p_part if p_part and p_part != "*" else None
        arch = a_part if a_part and a_part != "*" else None
    elif body and body != "*":
        plat = body
    return {"raw": raw, "negated": negated, "host": host, "plat": plat, "arch": arch}


def _extract_predicate_from_call(pred_name, args, source, negated, line, via_package=False):
    literal_args = []
    dynamic_args = []
    for arg in args:
        if len(arg) == 1 and arg[0].kind == "STRING" and not _has_template(arg[0].value):
            literal_args.append(arg[0].value)
        else:
            dynamic_args.append(_tokens_snippet(arg, source))
    is_dynamic = bool(dynamic_args) or (not literal_args and pred_name in _PLAT_PREDICATES)
    return {
        "predicate": f"package:{pred_name}" if via_package else pred_name,
        "args": literal_args,
        "dynamicArgs": dynamic_args,
        "negated": negated,
        "dynamic": is_dynamic,
        "line": line,
    }


def _scan_condition_predicates(cond_tokens, source, pairs, token_base_offset=0):
    """Extract static platform/arch/config predicates and dynamic flags from an if/elseif condition."""
    predicates = []
    dynamic_platform = False
    k = 0
    m = len(cond_tokens)
    while k < m:
        tok = cond_tokens[k]
        negated = k > 0 and cond_tokens[k - 1].kind == "KW" and cond_tokens[k - 1].value == "not"
        if tok.kind == "IDENT" and (k == 0 or cond_tokens[k - 1].value not in (".", ":")):
            if (k + 2 < m and cond_tokens[k + 1].kind == "PUNCT" and cond_tokens[k + 1].value == ":"
                    and cond_tokens[k + 2].kind == "IDENT"):
                method = cond_tokens[k + 2].value
                if k + 3 < m and cond_tokens[k + 3].kind == "PUNCT" and cond_tokens[k + 3].value == "(":
                    open_global = token_base_offset + k + 3
                    if open_global in pairs:
                        close_local = pairs[open_global] - token_base_offset
                        if method in _PLAT_PREDICATES or method in _PKG_BOOL_PREDICATES or method == "config":
                            args, _ = _split_call_args(cond_tokens, k + 3, close_local)
                            pred = _extract_predicate_from_call(method, args, source, negated, tok.line, via_package=True)
                            predicates.append(pred)
                            if pred["dynamic"] and method in ("is_plat", "is_arch", "is_host", "is_subhost", "is_subarch"):
                                dynamic_platform = True
                        elif method in _DYNAMIC_PKG_QUERIES:
                            dynamic_platform = True
                k += 3
                continue
            if (k + 2 < m and cond_tokens[k + 1].kind == "PUNCT" and cond_tokens[k + 1].value == "."
                    and cond_tokens[k + 2].kind == "IDENT"):
                if tok.value == "os" and cond_tokens[k + 2].value in _DYNAMIC_OS_CALLS:
                    dynamic_platform = True
                k += 3
                continue
            if tok.value in _PLAT_PREDICATES:
                if k + 1 < m and cond_tokens[k + 1].kind == "PUNCT" and cond_tokens[k + 1].value == "(":
                    open_global = token_base_offset + k + 1
                    if open_global in pairs:
                        close_local = pairs[open_global] - token_base_offset
                        args, _ = _split_call_args(cond_tokens, k + 1, close_local)
                        pred = _extract_predicate_from_call(tok.value, args, source, negated, tok.line)
                        predicates.append(pred)
                        if pred["dynamic"] and tok.value in ("is_plat", "is_arch", "is_host", "is_subhost", "is_subarch"):
                            dynamic_platform = True
                elif k + 1 < m and cond_tokens[k + 1].kind == "STRING":
                    arg_tok = cond_tokens[k + 1]
                    pred = _extract_predicate_from_call(tok.value, [[arg_tok]], source, negated, tok.line)
                    predicates.append(pred)
                    if pred["dynamic"] and tok.value in ("is_plat", "is_arch", "is_host", "is_subhost", "is_subarch"):
                        dynamic_platform = True
        k += 1
    return predicates, dynamic_platform


def _find_then_index(tokens, start_idx):
    nest = 0
    for idx in range(start_idx, len(tokens)):
        tok = tokens[idx]
        if tok.kind == "PUNCT":
            if tok.value in ("(", "{", "["):
                nest += 1
            elif tok.value in (")", "}", "]") and nest > 0:
                nest -= 1
        elif tok.kind == "KW" and tok.value == "then" and nest == 0:
            return idx
    return None


def _snapshot_conditions(block_stack):
    conds = []
    for frame in block_stack:
        kind = frame["kind"]
        if kind == "if":
            branch = frame["branches"][-1]
            entry = {"kind": branch["kind"], "line": branch["line"], "expression": branch["expression"]}
            if branch.get("predicates"):
                entry["predicates"] = [{"predicate": p["predicate"], "args": p["args"], "negated": p["negated"], "dynamic": p["dynamic"]}
                                       for p in branch["predicates"]]
            if branch.get("negates"):
                entry["negates"] = branch["negates"]
            conds.append(entry)
        elif kind == "func":
            hook_ctx = frame.get("hookCtx")
            if hook_ctx:
                conds.append({
                    "kind": "callback",
                    "hook": hook_ctx["hook"],
                    "selectors": hook_ctx["selectors"],
                    "dynamicSelectors": hook_ctx["dynamicSelectors"],
                    "line": hook_ctx["line"],
                })
            else:
                conds.append({"kind": "function", "line": frame["line"]})
        elif kind == "loop":
            conds.append({"kind": "loop", "line": frame["line"], "expression": frame.get("expression", "")})
    return conds


def _add_unique(seq, item):
    if item not in seq:
        seq.append(item)


def _analyze_xmake_recipe(recipe):
    """Statically observe versions, conditional dependencies, and platform variants without executing Lua."""
    tokens, lex_warnings = _tokenize_lua(recipe)
    pairs, delim_unbalanced = _build_pair_map(tokens)
    block_unbalanced = delim_unbalanced

    literal_versions = []
    unconditional_versions = []
    version_observations = []
    version_files = []
    dependency_observations = []
    callbacks = []
    predicates = []
    config_options = []
    package_kinds = []
    platforms = []
    architectures = []
    hosts = []
    subarchs = []
    negated_selectors = []

    has_dynamic_versions = False
    has_dynamic_deps = False
    has_dynamic_pkg_adds = False
    has_dynamic_platform = False
    has_external_loaders = False
    has_url_version_transform = False
    has_lua_control_flow = False

    def record_predicate(pred):
        nonlocal has_dynamic_platform
        predicates.append(pred)
        pname = pred["predicate"].split(":", 1)[-1]
        if pred["dynamic"] and pname in ("is_plat", "is_arch", "is_host", "is_subhost", "is_subarch"):
            has_dynamic_platform = True
        for val in pred["args"]:
            if pred["negated"]:
                _add_unique(negated_selectors, f"!{val}")
                continue
            if pname == "is_plat":
                _add_unique(platforms, val)
            elif pname == "is_arch":
                _add_unique(architectures, val)
            elif pname in ("is_host", "is_subhost"):
                _add_unique(hosts, val)
            elif pname == "is_subarch":
                _add_unique(subarchs, val)

    def record_version_call(call_kind, args, call_line, raw_call, cond_ctx):
        nonlocal has_dynamic_versions
        is_conditional = any(c["kind"] in ("if", "elseif", "else") or (c["kind"] == "callback" and bool(c.get("selectors"))) for c in cond_ctx)
        in_dynamic_ctx = any(c["kind"] in ("loop", "function") or (c["kind"] == "callback" and not c.get("selectors")) for c in cond_ctx)
        if not args:
            has_dynamic_versions = True
            version_observations.append({
                "kind": call_kind, "literal": False, "dynamic": True, "conditional": is_conditional,
                "dynamicContext": in_dynamic_ctx, "conditions": cond_ctx, "line": call_line, "rawCall": raw_call,
            })
            return
        ver_arg = args[0]
        if len(ver_arg) == 1 and ver_arg[0].kind == "STRING":
            val = ver_arg[0].value
            if _has_template(val):
                has_dynamic_versions = True
                version_observations.append({
                    "kind": call_kind, "literal": False, "dynamic": True, "templateInterpolation": True,
                    "expression": _clip_text(val), "conditional": is_conditional, "dynamicContext": in_dynamic_ctx,
                    "conditions": cond_ctx, "line": call_line, "rawCall": raw_call,
                })
                return
            checksum = None
            if len(args) >= 2 and len(args[1]) == 1 and args[1][0].kind == "STRING" and not _has_template(args[1][0].value):
                checksum = args[1][0].value
            obs = {
                "kind": call_kind, "version": val, "literal": True, "dynamic": False,
                "conditional": is_conditional, "dynamicContext": in_dynamic_ctx,
                "conditions": cond_ctx, "line": call_line, "rawCall": raw_call,
            }
            if checksum is not None:
                obs["checksum"] = checksum
            version_observations.append(obs)
            if call_kind in ("add_versions", "package:add(versions)"):
                _add_unique(literal_versions, val)
                if not is_conditional and not in_dynamic_ctx:
                    _add_unique(unconditional_versions, val)
                else:
                    has_dynamic_versions = True
            else:
                has_dynamic_versions = True
        else:
            has_dynamic_versions = True
            version_observations.append({
                "kind": call_kind, "literal": False, "dynamic": True,
                "expression": _tokens_snippet(ver_arg, recipe),
                "conditional": is_conditional, "dynamicContext": in_dynamic_ctx,
                "conditions": cond_ctx, "line": call_line, "rawCall": raw_call,
            })

    def record_dep_call(call_kind, args, call_line, raw_call, cond_ctx):
        nonlocal has_dynamic_deps
        is_conditional = any(c["kind"] in ("if", "elseif", "else") or (c["kind"] == "callback" and bool(c.get("selectors"))) for c in cond_ctx)
        in_loop = any(c["kind"] == "loop" for c in cond_ctx)
        targets = []
        dynamic_exprs = []
        options = None
        has_dyn_opts = False
        for a_idx, arg in enumerate(args):
            if len(arg) == 1 and arg[0].kind == "STRING":
                val = arg[0].value
                if _has_template(val):
                    dynamic_exprs.append(_clip_text(val))
                else:
                    _add_unique(targets, val)
            elif (len(arg) >= 2 and arg[0].kind == "PUNCT" and arg[0].value == "{"
                  and arg[-1].kind == "PUNCT" and arg[-1].value == "}" and a_idx == len(args) - 1):
                tbl, dyn = _extract_static_table(arg, recipe)
                options = tbl
                has_dyn_opts = dyn
            else:
                dynamic_exprs.append(_tokens_snippet(arg, recipe))
        dyn_targets = bool(dynamic_exprs) or in_loop or (not targets and options is None)
        if dyn_targets:
            has_dynamic_deps = True
        obs = {
            "kind": call_kind,
            "targets": targets,
            "dynamicTargets": dyn_targets,
            "dynamicExpressions": dynamic_exprs,
            "conditional": is_conditional,
            "inLoop": in_loop,
            "conditions": cond_ctx,
            "consumable": False,
            "line": call_line,
            "rawCall": raw_call,
        }
        if options is not None:
            obs["options"] = options
            obs["hasDynamicOptions"] = has_dyn_opts
        dependency_observations.append(obs)

    block_stack = []
    pending_hook_funcs = {}
    n = len(tokens)
    idx = 0
    while idx < n:
        tok = tokens[idx]
        if tok.kind == "KW":
            if tok.value == "if":
                has_lua_control_flow = True
                then_idx = _find_then_index(tokens, idx + 1)
                if then_idx is None:
                    block_unbalanced = True
                    idx += 1
                    continue
                cond_toks = tokens[idx + 1:then_idx]
                preds, dyn_plat = _scan_condition_predicates(cond_toks, recipe, pairs, idx + 1)
                if dyn_plat:
                    has_dynamic_platform = True
                for p in preds:
                    record_predicate(p)
                if len(block_stack) >= _MAX_BLOCK_DEPTH:
                    block_unbalanced = True
                else:
                    block_stack.append({
                        "kind": "if", "line": tok.line,
                        "branches": [{"kind": "if", "line": tok.line, "expression": _tokens_snippet(cond_toks, recipe), "predicates": preds}],
                    })
                idx = then_idx + 1
                continue
            if tok.value == "elseif":
                has_lua_control_flow = True
                then_idx = _find_then_index(tokens, idx + 1)
                if then_idx is None:
                    block_unbalanced = True
                    idx += 1
                    continue
                cond_toks = tokens[idx + 1:then_idx]
                preds, dyn_plat = _scan_condition_predicates(cond_toks, recipe, pairs, idx + 1)
                if dyn_plat:
                    has_dynamic_platform = True
                for p in preds:
                    record_predicate(p)
                if block_stack and block_stack[-1]["kind"] == "if":
                    block_stack[-1]["branches"].append({
                        "kind": "elseif", "line": tok.line, "expression": _tokens_snippet(cond_toks, recipe), "predicates": preds,
                    })
                else:
                    block_unbalanced = True
                idx = then_idx + 1
                continue
            if tok.value == "else":
                has_lua_control_flow = True
                if block_stack and block_stack[-1]["kind"] == "if":
                    prev_exprs = [b["expression"] for b in block_stack[-1]["branches"] if b.get("expression")]
                    neg_expr = _clip_text("not (" + " or ".join(prev_exprs) + ")") if prev_exprs else "else"
                    block_stack[-1]["branches"].append({
                        "kind": "else", "line": tok.line, "expression": neg_expr, "negates": prev_exprs[:4],
                    })
                else:
                    block_unbalanced = True
                idx += 1
                continue
            if tok.value in ("for", "while"):
                has_lua_control_flow = True
                if len(block_stack) >= _MAX_BLOCK_DEPTH:
                    block_unbalanced = True
                else:
                    block_stack.append({"kind": "loop", "line": tok.line, "awaitingDo": True, "expression": tok.value})
                idx += 1
                continue
            if tok.value == "do":
                if block_stack and block_stack[-1]["kind"] == "loop" and block_stack[-1].get("awaitingDo"):
                    block_stack[-1]["awaitingDo"] = False
                elif len(block_stack) >= _MAX_BLOCK_DEPTH:
                    block_unbalanced = True
                else:
                    block_stack.append({"kind": "do", "line": tok.line})
                idx += 1
                continue
            if tok.value == "repeat":
                has_lua_control_flow = True
                if len(block_stack) >= _MAX_BLOCK_DEPTH:
                    block_unbalanced = True
                else:
                    block_stack.append({"kind": "repeat", "line": tok.line})
                idx += 1
                continue
            if tok.value == "until":
                while block_stack and block_stack[-1]["kind"] != "repeat":
                    block_unbalanced = True
                    block_stack.pop()
                if block_stack and block_stack[-1]["kind"] == "repeat":
                    block_stack.pop()
                else:
                    block_unbalanced = True
                idx += 1
                continue
            if tok.value == "function":
                hook_ctx = pending_hook_funcs.pop(idx, None)
                if len(block_stack) >= _MAX_BLOCK_DEPTH:
                    block_unbalanced = True
                else:
                    block_stack.append({"kind": "func", "line": tok.line, "hookCtx": hook_ctx})
                idx += 1
                continue
            if tok.value == "end":
                if block_stack and block_stack[-1]["kind"] != "repeat":
                    block_stack.pop()
                else:
                    block_unbalanced = True
                idx += 1
                continue

        if tok.kind == "IDENT" and (idx == 0 or tokens[idx - 1].value not in (".", ":")):
            if (idx + 2 < n and tokens[idx + 1].kind == "PUNCT" and tokens[idx + 1].value == "."
                    and tokens[idx + 2].kind == "IDENT"):
                if tok.value == "os" and tokens[idx + 2].value in _DYNAMIC_OS_CALLS:
                    has_dynamic_platform = True
                idx += 3
                continue

            if (idx + 2 < n and tokens[idx + 1].kind == "PUNCT" and tokens[idx + 1].value == ":"
                    and tokens[idx + 2].kind == "IDENT"):
                method = tokens[idx + 2].value
                args = None
                next_after_call = None
                call_end_tok = None
                if idx + 3 < n and tokens[idx + 3].kind == "PUNCT" and tokens[idx + 3].value == "(" and (idx + 3) in pairs:
                    close_idx = pairs[idx + 3]
                    args, _ = _split_call_args(tokens, idx + 3, close_idx)
                    call_end_tok = tokens[close_idx]
                    next_after_call = close_idx + 1
                elif idx + 3 < n and tokens[idx + 3].kind == "STRING":
                    args = [[tokens[idx + 3]]]
                    call_end_tok = tokens[idx + 3]
                    next_after_call = idx + 4
                if args is not None:
                    raw_call = _clip_text(recipe[tok.start:call_end_tok.end])
                    cond_ctx = _snapshot_conditions(block_stack)
                    if method == "add":
                        if args and len(args[0]) == 1 and args[0][0].kind == "STRING" and not _has_template(args[0][0].value):
                            target_kind = args[0][0].value
                            if target_kind == "deps":
                                record_dep_call("package:add(deps)", args[1:], tok.line, raw_call, cond_ctx)
                            elif target_kind == "versions":
                                record_version_call("package:add(versions)", args[1:], tok.line, raw_call, cond_ctx)
                            elif target_kind == "configs" and len(args) >= 2:
                                cfg_arg = args[1]
                                cfg_name = cfg_arg[0].value if len(cfg_arg) == 1 and cfg_arg[0].kind == "STRING" and not _has_template(cfg_arg[0].value) else None
                                cfg_opts, cfg_dyn = _extract_static_table(args[2], recipe) if len(args) >= 3 and args[2][0].value == "{" and args[2][-1].value == "}" else (None, len(args) >= 3)
                                config_options.append({"name": cfg_name, "dynamic": cfg_name is None or cfg_dyn, "options": cfg_opts, "conditions": cond_ctx, "line": tok.line})
                        else:
                            has_dynamic_pkg_adds = True
                        idx = next_after_call
                        continue
                    if method in _PLAT_PREDICATES or method in _PKG_BOOL_PREDICATES or method == "config":
                        record_predicate(_extract_predicate_from_call(method, args, recipe, False, tok.line, via_package=True))
                    elif method in _DYNAMIC_PKG_QUERIES:
                        has_dynamic_platform = True
                    idx = next_after_call
                    continue

            fname = tok.value
            args = None
            func_tok_idx = None
            call_end_tok = None
            open_paren_idx = None
            if idx + 1 < n and tokens[idx + 1].kind == "PUNCT" and tokens[idx + 1].value == "(" and (idx + 1) in pairs:
                open_paren_idx = idx + 1
                close_idx = pairs[open_paren_idx]
                args, func_tok_idx = _split_call_args(tokens, open_paren_idx, close_idx, stop_on_function=(fname in _HOOK_FUNCS))
                call_end_tok = tokens[close_idx]
            elif idx + 1 < n and tokens[idx + 1].kind == "STRING":
                args = [[tokens[idx + 1]]]
                call_end_tok = tokens[idx + 1]

            if args is not None:
                cond_ctx = _snapshot_conditions(block_stack)
                raw_call = _clip_text(recipe[tok.start:call_end_tok.end])
                if fname == "add_versions":
                    record_version_call("add_versions", args, tok.line, raw_call, cond_ctx)
                elif fname == "set_version":
                    record_version_call("set_version", args, tok.line, raw_call, cond_ctx)
                elif fname == "add_versionfiles":
                    has_dynamic_versions = True
                    paths_obs = []
                    dyn_vf = False
                    for a in args:
                        if len(a) == 1 and a[0].kind == "STRING" and not _has_template(a[0].value):
                            paths_obs.append(a[0].value)
                        elif a and a[0].value == "{":
                            continue
                        else:
                            dyn_vf = True
                    version_files.append({
                        "paths": paths_obs, "dynamic": dyn_vf or not paths_obs,
                        "conditions": cond_ctx, "line": tok.line, "rawCall": raw_call,
                    })
                elif fname == "add_deps":
                    record_dep_call("add_deps", args, tok.line, raw_call, cond_ctx)
                elif fname == "add_configs" and args:
                    cfg_arg = args[0]
                    cfg_name = cfg_arg[0].value if len(cfg_arg) == 1 and cfg_arg[0].kind == "STRING" and not _has_template(cfg_arg[0].value) else None
                    cfg_opts, cfg_dyn = _extract_static_table(args[1], recipe) if len(args) >= 2 and args[1] and args[1][0].value == "{" and args[1][-1].value == "}" else (None, len(args) >= 2)
                    config_options.append({"name": cfg_name, "dynamic": cfg_name is None or cfg_dyn, "options": cfg_opts, "conditions": cond_ctx, "line": tok.line})
                elif fname == "set_kind" and args:
                    k_arg = args[0]
                    k_val = k_arg[0].value if len(k_arg) == 1 and k_arg[0].kind == "STRING" and not _has_template(k_arg[0].value) else None
                    package_kinds.append({
                        "kind": k_val, "dynamic": k_val is None,
                        "conditional": any(c["kind"] in ("if", "elseif", "else", "callback") for c in cond_ctx),
                        "conditions": cond_ctx, "line": tok.line,
                    })
                elif fname == "add_urls" and len(args) >= 2 and args[-1] and args[-1][0].value == "{":
                    tbl, dyn = _extract_static_table(args[-1], recipe)
                    if isinstance(tbl, dict) and "version" in tbl:
                        has_url_version_transform = True
                elif fname in _PLAT_PREDICATES:
                    record_predicate(_extract_predicate_from_call(fname, args, recipe, False, tok.line))
                elif fname in _HOOK_FUNCS:
                    raw_selectors = []
                    neg_sel = []
                    host_sel = []
                    dyn_sel = False
                    sel_args = args[:-1] if func_tok_idx is not None else args
                    for a in sel_args:
                        if len(a) == 1 and a[0].kind == "STRING" and not _has_template(a[0].value):
                            parsed = _parse_hook_selector(a[0].value)
                            raw_selectors.append(parsed["raw"])
                            if parsed["negated"]:
                                _add_unique(neg_sel, parsed["raw"])
                                _add_unique(negated_selectors, parsed["raw"])
                            elif parsed["host"]:
                                _add_unique(host_sel, parsed["raw"])
                                if parsed["plat"]:
                                    _add_unique(hosts, parsed["plat"])
                                if parsed["arch"]:
                                    _add_unique(subarchs, parsed["arch"])
                            else:
                                if parsed["plat"]:
                                    _add_unique(platforms, parsed["plat"])
                                if parsed["arch"]:
                                    _add_unique(architectures, parsed["arch"])
                        elif not (len(a) == 1 and a[0].kind == "KW" and a[0].value == "function"):
                            dyn_sel = True
                            has_dynamic_platform = True
                    cb_info = {
                        "hook": fname,
                        "selectors": raw_selectors,
                        "negatedSelectors": neg_sel,
                        "hostSelectors": host_sel,
                        "dynamicSelectors": dyn_sel,
                        "hasFunctionBody": func_tok_idx is not None,
                        "line": tok.line,
                    }
                    callbacks.append(cb_info)
                    if func_tok_idx is not None:
                        pending_hook_funcs[func_tok_idx] = cb_info
                elif fname in _DYNAMIC_LOADERS:
                    has_external_loaders = True
        idx += 1

    if block_stack:
        block_unbalanced = True

    template_in_recipe = "${" in recipe
    version_partial = (
        not literal_versions
        or has_dynamic_versions
        or bool(version_files)
        or template_in_recipe
        or has_external_loaders
    )
    return {
        "literalVersions": literal_versions,
        "unconditionalLiteralVersions": unconditional_versions,
        "versionExtraction": "partial" if version_partial else "literal-observations",
        "versionObservations": version_observations,
        "versionFiles": version_files,
        "dependencyObservations": dependency_observations,
        "platformObservations": {
            "platforms": sorted(platforms),
            "architectures": sorted(architectures),
            "hosts": sorted(hosts),
            "subarchs": sorted(subarchs),
            "negatedSelectors": sorted(negated_selectors),
            "callbacks": callbacks,
            "predicates": predicates,
            "configOptions": config_options,
            "packageKinds": package_kinds,
            "dynamicPlatformLogic": has_dynamic_platform or has_external_loaders,
            "summary": {
                "hasPlatformConditionals": bool(platforms or negated_selectors or any(c["selectors"] for c in callbacks)),
                "hasArchConditionals": bool(architectures or subarchs),
                "hasHostConditionals": bool(hosts),
                "hasCallbacks": bool(callbacks),
                "hasConfigOptions": bool(config_options),
            },
        },
        "dynamicSignals": {
            "templateInterpolation": template_in_recipe,
            "dynamicVersions": has_dynamic_versions,
            "dynamicDependencies": has_dynamic_deps,
            "dynamicPackageAdds": has_dynamic_pkg_adds,
            "dynamicPlatformLogic": has_dynamic_platform,
            "externalLuaLoading": has_external_loaders,
            "urlVersionTransform": has_url_version_transform,
            "luaControlFlow": has_lua_control_flow,
            "unbalancedBlocks": block_unbalanced,
            "lexicalWarnings": lex_warnings[:16],
        },
    }


class GitSnapshot:
    """Bounded read-only commit/tree/blob access; no checkout or recipe execution."""
    def __init__(self, repo, revision, git, bounds):
        if not Path(repo).is_dir():
            raise Error("arguments", "--repo must be an existing local directory")
        if not OID.fullmatch(revision):
            raise Error("arguments", "--revision must be a full 40-character commit ID")
        self.command = [str(git), "--no-pager", "--no-replace-objects", "-C", str(repo)]
        self.env = {k:v for k,v in os.environ.items() if not k.startswith("GIT_")}
        self.env.update(GIT_NO_LAZY_FETCH="1", GIT_NO_REPLACE_OBJECTS="1", GIT_TERMINAL_PROMPT="0",
                        GIT_OPTIONAL_LOCKS="0", GIT_ALLOW_PROTOCOL="")
        self.bounds, self.total = bounds, 0
        self.commit = self.run(["rev-parse", "--verify", revision+"^{commit}"], 128).decode().strip()
        if self.commit != revision: raise Error("snapshot", "revision is not the requested commit")
        self.tree = self.run(["rev-parse", revision+"^{tree}"], 128).decode().strip()
        listing = self.run(["ls-tree", "-r", "-t", "-z", "--full-tree", revision, "--", "packages"], bounds["maxTreeBytes"])
        self.entries = {}
        for row in listing.split(b"\0"):
            if not row: continue
            try:
                meta, rawpath = row.split(b"\t", 1); mode, kind, oid = meta.decode("ascii").split(); path = rawpath.decode("utf-8", "strict")
            except (ValueError, UnicodeError): raise Error("snapshot", "invalid Git tree entry")
            if path.startswith("/") or any(x in ("", ".", "..") for x in path.split("/")) or not OID.fullmatch(oid) or path in self.entries:
                raise Error("snapshot", "invalid or duplicate Git tree entry")
            self.entries[path]=(mode, kind, oid)
            if len(self.entries)>bounds["maxEntries"]: raise Error("bounds", "Git entry count exceeded")
        self.err=tempfile.TemporaryFile()
        self.batch=subprocess.Popen(self.command+["cat-file", "--batch"], env=self.env, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=self.err)

    def run(self, args, limit):
        with tempfile.TemporaryFile() as err:
            p=subprocess.Popen(self.command+args, env=self.env, stdout=subprocess.PIPE, stderr=err)
            try:
                data=p.stdout.read(limit+1)
                if len(data)>limit: raise Error("bounds", "Git output exceeded configured byte limit")
                if p.wait():
                    err.seek(0); raise Error("git", err.read(2048).decode("utf-8", "replace").strip())
                return data
            finally:
                p.stdout.close()
                if p.poll() is None: p.kill(); p.wait()

    def blob(self, path):
        mode,kind,oid=self.entries[path]
        if mode not in ("100644","100755") or kind!="blob": raise Error("metadata", f"{path}: expected regular Git blob")
        self.batch.stdin.write((oid+"\n").encode()); self.batch.stdin.flush()
        try: actual,kind,size=self.batch.stdout.readline(160).decode("ascii").strip().split(); size=int(size)
        except (ValueError, UnicodeError): raise Error("git", f"{path}: malformed Git blob response")
        if actual!=oid or kind!="blob" or size<0: raise Error("git", f"{path}: wrong Git object response")
        if size>self.bounds["maxBlobBytes"] or self.total+size>self.bounds["maxTotalBlobBytes"]: raise Error("bounds", f"{path}: blob budget exceeded")
        raw=self.batch.stdout.read(size)
        if len(raw)!=size or self.batch.stdout.read(1)!=b"\n": raise Error("git", f"{path}: truncated blob")
        self.total+=size
        if hashlib.sha1(b"blob "+str(size).encode()+b"\0"+raw).hexdigest()!=oid: raise Error("integrity", f"{path}: Git blob identity mismatch")
        return raw,{"path":path,"gitBlob":oid,"sha256":hashlib.sha256(raw).hexdigest(),"bytes":size}

    def close(self):
        self.batch.stdin.close(); self.batch.stdout.close()
        if self.batch.poll() is None: self.batch.terminate()
        self.batch.wait(); self.err.close()


def collect(repo, revision, output, *, git="git", url="https://github.com/xmake-io/xmake-repo", registry="xmake", bounds=None, require_complete_current=False):
    bounds=dict(DEFAULTS, **(bounds or {}))
    if set(bounds)-set(DEFAULTS) or any(not vcpkg.nonnegative(x) or x==0 or x>DEFAULTS[k] for k,x in bounds.items()): raise Error("arguments", "bounds must be positive integers no greater than defaults")
    try: parsed=urlsplit(url); parsed.port
    except ValueError: raise Error("arguments", "invalid repository URL")
    if parsed.scheme!="https" or not parsed.hostname or parsed.username or parsed.password or parsed.query or parsed.fragment: raise Error("arguments", "--url must be credential-free HTTPS")
    source_id="xmake-current" if registry=="xmake" else "xmake-"+registry+"-current"
    reader=GitSnapshot(repo,revision,git,bounds); records=[]; inputs=[]; failures=[]
    try:
        package_dir_map = {}
        unexpected_entries = []
        for entry_path, (mode, kind, oid) in sorted(reader.entries.items()):
            parts = entry_path.split("/")
            if len(parts) < 3 or parts[0] != "packages":
                if entry_path != "packages" and not (len(parts) == 2 and kind == "tree"):
                    unexpected_entries.append({"path": entry_path, "mode": mode, "kind": kind, "oid": oid})
                continue
            pkg_dir = f"{parts[0]}/{parts[1]}/{parts[2]}"
            if len(parts) == 3:
                if kind == "tree":
                    package_dir_map.setdefault(pkg_dir, [])
                else:
                    unexpected_entries.append({"path": entry_path, "mode": mode, "kind": kind, "oid": oid})
            else:
                package_dir_map.setdefault(pkg_dir, []).append((entry_path, mode, kind, oid))

        if not package_dir_map or len(package_dir_map) > bounds["maxPackages"]:
            raise Error("bounds", "empty package set or package count exceeded")

        schemas = catalog.SchemaRegistry()
        auxiliary_entry_count = 0
        symlink_count = sum(1 for m, _, _ in reader.entries.values() if m == "120000")
        submodule_count = sum(1 for _, k, _ in reader.entries.values() if k == "commit")

        for pkg_dir in sorted(package_dir_map):
            name = pkg_dir.split("/")[2]
            path = f"{pkg_dir}/xmake.lua"
            try:
                if not PKG.fullmatch(name):
                    raise Error("metadata", "invalid package directory name")
                if path not in reader.entries:
                    raise Error("metadata", "package directory missing xmake.lua")
                raw, meta = reader.blob(path)
                inputs.append(meta)
                recipe = raw.decode("utf-8", "strict")
                analysis = _analyze_xmake_recipe(recipe)
                dir_entries = []
                aux_files = []
                lua_files = []
                patch_files = []
                dir_blobs = 0
                dir_trees = 0
                dir_symlinks = 0
                dir_submodules = 0
                for ep, m, k, o in package_dir_map[pkg_dir]:
                    rel = ep[len(pkg_dir) + 1:]
                    dir_entries.append({"path": rel, "mode": m, "kind": k, "oid": o})
                    if k == "blob":
                        dir_blobs += 1
                        if m == "120000":
                            dir_symlinks += 1
                    elif k == "tree":
                        dir_trees += 1
                    elif k == "commit":
                        dir_submodules += 1
                    if rel != "xmake.lua":
                        auxiliary_entry_count += 1
                        if k == "blob":
                            aux_files.append(rel)
                            if rel.endswith(".lua"):
                                lua_files.append(rel)
                            if rel.startswith("patches/") or rel.endswith((".patch", ".diff")):
                                patch_files.append(rel)
                rel_file_set = set(aux_files) | {"xmake.lua"}
                for vf in analysis["versionFiles"]:
                    vf["presentInDirectory"] = [p for p in vf["paths"] if p in rel_file_set]
                dir_summary = {
                    "totalEntries": len(dir_entries),
                    "blobs": dir_blobs,
                    "trees": dir_trees,
                    "symlinks": dir_symlinks,
                    "submodules": dir_submodules,
                    "auxiliaryFiles": aux_files,
                    "luaFiles": lua_files,
                    "patchFiles": patch_files,
                }
                unconditional = analysis["unconditionalLiteralVersions"]
                version = unconditional[0] if unconditional else "unknown"
                row = {
                    "format": catalog.RECORD_FORMAT,
                    "registry": registry,
                    "provider": "xmake",
                    "name": name,
                    "version": version,
                    "locator": f"{registry}:{name}@{version}",
                    "provenance": {"transport": "git", "format": "xmake", "git": url, "commit": reader.commit, "path": path},
                    "dependencies": [],
                    "source": None,
                    "yanked": False,
                    "dependenciesResolved": False,
                    "revision": {},
                    "releases": [],
                    "recipeWarning": "Raw xmake.lua retained as metadata only; Lua and dependency/condition expressions were not evaluated.",
                    "xmake": {
                        "rawRecipe": recipe,
                        "metadata": meta,
                        "literalVersions": analysis["literalVersions"],
                        "versionExtraction": analysis["versionExtraction"],
                        "versionObservations": analysis["versionObservations"],
                        "versionFiles": analysis["versionFiles"],
                        "historyCollected": False,
                        "dependencyExpressions": "uninterpreted raw recipe",
                        "dependencyObservations": analysis["dependencyObservations"],
                        "platformObservations": analysis["platformObservations"],
                        "directoryEntries": dir_entries,
                        "directorySummary": dir_summary,
                        "dynamicSignals": analysis["dynamicSignals"],
                        "targetsEvaluated": False,
                        "observationsEvaluated": False,
                    },
                }
                catalog.validate_package_record(row, schemas, path, expected_provider="xmake", expected_registry=registry)
                downstream = {
                    "format": catalog.RECORD_FORMAT,
                    "id": catalog.compute_identity_id(catalog.extract_identity(row)),
                    "sourceIds": [source_id],
                    "identity": catalog.extract_identity(row),
                    "capability": "metadata-only",
                    "recordSha256": hashlib.sha256(catalog.canonical_json_bytes(row)).hexdigest(),
                    "package": row,
                }
                if len(catalog.canonical_json_bytes(downstream)) + 1 > bounds["maxRecordBytes"]:
                    raise Error("bounds", "normalized record byte budget exceeded")
                records.append(row)
            except (Error, UnicodeError) as exc:
                if isinstance(exc, Error) and exc.code in ("bounds", "git", "integrity"):
                    raise
                failures.append({"scope": "current", "path": path, "code": getattr(exc, "code", "metadata"), "message": str(exc)[:1500]})

        complete = len(records) == len(package_dir_map) and not failures
        if require_complete_current and not complete:
            raise Error("coverage", f"current package directory incomplete: {len(records)}/{len(package_dir_map)}")
        if not records:
            raise Error("coverage", "no package metadata collected")
        coverage = {
            "status": "partial",
            "scope": "current",
            "currentCatalog": complete,
            "historicalVersions": False,
            "targets": [],
            "truncated": False,
            "expectedRecords": len(package_dir_map),
            "expectedPackages": len(package_dir_map),
            "actualScope": "current package directories under packages/<prefix>/<name>/ containing xmake.lua",
            "gaps": [
                "Version extraction is partial where Lua is conditional/dynamic or uses add_versionfiles; literal observations are not a complete release list.",
                "History was not collected.",
                "Dependency, condition, and platform variant observations are static syntax only and remain uninterpreted; Lua was not executed and targets were not evaluated.",
                "All records are metadata-only; dynamic content does not produce consumable dependency or version semantics.",
            ],
            "errors": [f["path"] + ": " + f["message"] for f in failures],
        }
        ingest = {
            "format": "cx-upstream-ingest/1",
            "schema": 1,
            "compression": "gzip",
            "sources": [{
                "id": source_id,
                "provider": "xmake",
                "registry": registry,
                "snapshot": {"transport": "git", "commit": reader.commit, "url": url, "adapterVersion": "cx-xmake-collector/1"},
                "coverage": coverage,
                "files": ["records.jsonl"],
            }],
        }
        schemas.validate(schemas.ingest, ingest, "collector ingest")
        payload = {
            "records.jsonl": b"".join(catalog.canonical_json_bytes(x) + b"\n" for x in records),
            "history.jsonl": b"",
            "ingest.json": catalog.pretty_json_bytes(ingest),
        }
        report = {
            "format": "cx-xmake-collection/1",
            "schema": 1,
            "revision": reader.commit,
            "rootTree": reader.tree,
            "url": url,
            "registry": registry,
            "bounds": bounds,
            "coverage": coverage,
            "counts": {
                "packageDirectories": len(package_dir_map),
                "recipeEntries": len(package_dir_map),
                "records": len(records),
                "literalVersionObservations": sum(len(x["xmake"]["literalVersions"]) for x in records),
                "partialVersionRecords": sum(x["xmake"]["versionExtraction"] == "partial" for x in records),
                "conditionalVersionRecords": sum(any(v["conditional"] for v in x["xmake"]["versionObservations"]) for x in records),
                "dynamicVersionRecords": sum(x["xmake"]["dynamicSignals"]["dynamicVersions"] or bool(x["xmake"]["versionFiles"]) for x in records),
                "dependencyObservationRecords": sum(bool(x["xmake"]["dependencyObservations"]) for x in records),
                "conditionalDependencyRecords": sum(any(d["conditional"] for d in x["xmake"]["dependencyObservations"]) for x in records),
                "dynamicDependencyRecords": sum(x["xmake"]["dynamicSignals"]["dynamicDependencies"] or x["xmake"]["dynamicSignals"]["dynamicPackageAdds"] for x in records),
                "platformVariantRecords": sum(
                    bool(x["xmake"]["platformObservations"]["platforms"])
                    or bool(x["xmake"]["platformObservations"]["architectures"])
                    or bool(x["xmake"]["platformObservations"]["hosts"])
                    or bool(x["xmake"]["platformObservations"]["negatedSelectors"])
                    or bool(x["xmake"]["platformObservations"]["callbacks"])
                    for x in records
                ),
                "dynamicPlatformRecords": sum(x["xmake"]["platformObservations"]["dynamicPlatformLogic"] for x in records),
                "auxiliaryDirectoryEntries": auxiliary_entry_count,
                "unexpectedTreeEntries": len(unexpected_entries),
                "historyRecords": 0,
                "failures": len(failures),
                "readBlobBytes": reader.total,
            },
            "directoryEnumeration": {
                "packageDirectories": len(package_dir_map),
                "totalTreeEntries": len(reader.entries),
                "symlinks": symlink_count,
                "submodules": submodule_count,
                "unexpectedEntries": unexpected_entries,
            },
            "failures": failures,
            "inputs": sorted(inputs, key=lambda x: x["path"]),
        }
        report["collectionId"] = hashlib.sha256(catalog.canonical_json_bytes(report)).hexdigest()
        payload["collection.json"] = catalog.pretty_json_bytes(report)
        if sum(map(len, payload.values())) > bounds["maxOutputBytes"]:
            raise Error("bounds", "collection output byte budget exceeded")
    finally:
        reader.close()
    output=Path(output).absolute(); output.parent.mkdir(parents=True,exist_ok=True); catalog.ensure_not_link(output,"collection output")
    if output.exists():
        if not output.is_dir() or {p.name for p in output.iterdir()}!=set(payload) or any(catalog.read_regular_file_bounded(output/k,len(v),k)!=v for k,v in payload.items()): raise Error("immutable","existing output differs")
        changed=False
    else:
        stage=Path(tempfile.mkdtemp(prefix="."+output.name+".staging-",dir=output.parent))
        try:
            for key,data in payload.items(): catalog._write_file_durable(stage/key,data)
            catalog._rename_snapshot_exclusive(stage,output); catalog._fsync_dir_best_effort(output.parent)
        finally:
            if stage.exists(): shutil.rmtree(stage)
        changed=True
    return {"format":"cx-xmake-collect-result/1","ok":True,"changed":changed,"collectionId":report["collectionId"],"out":str(output),"counts":report["counts"],"coverage":coverage}


def main(argv=None):
    p=argparse.ArgumentParser(description=__doc__); p.add_argument("--repo",required=True,type=Path); p.add_argument("--revision",required=True,help="full immutable 40-hex commit ID"); p.add_argument("--url",default="https://github.com/xmake-io/xmake-repo"); p.add_argument("--out",required=True,type=Path); p.add_argument("--registry",default="xmake"); p.add_argument("--git",default="git"); p.add_argument("--require-complete-current",action="store_true")
    for key,value in DEFAULTS.items(): p.add_argument("--"+re.sub(r"([A-Z])",lambda m:"-"+m[0].lower(),key),type=int,default=value,dest=key)
    a=p.parse_args(argv)
    try:
        result=collect(a.repo,a.revision,a.out,git=a.git,url=a.url,registry=a.registry,require_complete_current=a.require_complete_current,bounds={k:getattr(a,k) for k in DEFAULTS}); print(json.dumps(result,ensure_ascii=True,indent=2)); return 0
    except (Error,OSError,UnicodeError) as exc:
        print(json.dumps({"format":"cx-xmake-collect-error/1","ok":False,"error":{"code":getattr(exc,"code","io"),"message":str(exc)}},ensure_ascii=True)); return 1

if __name__=="__main__": raise SystemExit(main())
