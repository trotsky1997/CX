#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Maintainer verification suite for CX Core 18.5 byte views, checked borrowed UTF-8 text,
and multi-version cxcore package ownership (immutable 0.1.0 + active 0.2.0).

Exercises:
1. Multi-version authoritative header sync and immutability checks (tools/sync_cxcore.py):
   - Verifies immutable published cxcore@0.1.0 (cx-index/sources/cxcore, 7 files, 677e8b41...)
     and the active cxcore@0.2.0 (cx-index/sources/cxcore-0-2-0, 8 files).
   - Verifies tampering with published 0.1.0 source files, stray headers, or historical 0.1.0
     index records fails in BOTH check and --write modes BEFORE ANY write (zero byte changes).
   - Verifies active 0.2.0 metadata mismatches and destination parent-chain failures (regular file
     and in-process S_IFLNK / FILE_ATTRIBUTE_REPARSE_POINT) abort BEFORE ANY write.
   - Verifies --write repairs only an unpublished active version, or rejects drift in a sealed
     active version with zero writes, without touching
     historical 0.1.0 or unrelated cx-index packages/bindings.
2. Standalone header verification (ordinary -I, never -isystem, zero unsafe grants):
   - Supports --skip-runtime-matrix when canonical C++ headers and core_text_test.cpp match
     their preserved SHA-256 pins (avoiding redundant 8x 36.8M-check repeats while still compiling
     and executing standalone <cx/core/text.hpp> against cxcore-0-2-0/src).
   - Without --skip-runtime-matrix, runs the full 36,847,853-check runtime + constexpr suite
     across ordinary & Strict C++23, C++26, and six-flag C++29 plus optional GCC/Clang.
3. Compile-negative ownership, mutation, construction, slice-constraint, and error-sanitization
   suites (compile-only -fsyntax-only; never executed) plus CXC Strict borrow-safety negatives.
4. Include-free / import-std-free `import cx.core;` consumer across all six CXC profiles
   using active cx-index/sources/cxcore-0-2-0/src.
5. Mixed-TU module + header linking and same-TU include/import ordering diagnostics across
   C++23, C++26, and six-flag C++29 Strict.
6. Historical 0.1.0 compatibility + real `cx index add` upgrade test:
   - Locks a 0.1.0 user project against a 0.1.0-only index snapshot (677e8b41...).
   - Runs real `cx --json index add --owner cx --project cxcore-0-2-0` on that snapshot,
     recording the known `format=cx-index-edit/1` automation-schema gap transparently.
   - Copies manifest/src/exact 0.1.0 cx.lock into a fresh cold directory with fresh caches and
     proves offline locked check/build/run still resolves 0.1.0 (677e8b41...) with unchanged lock.
   - Verifies a 0.1.0 consumer cannot see TextView.
7. Real locked/offline 0.2.0 TextView user projects (C++23, C++26, six-flag C++29 Strict +
   offline bundle fresh-cache replay after index snapshot deletion) with CX_CXC, CX_INDEX,
   and strict automation schema validation.
8. Separate transparent reporting of CXC Portable mode (-fcx-portable / cx check --portable).
"""
from __future__ import annotations

import argparse
import hashlib
import importlib.util
import json
import os
from pathlib import Path
import re
import shutil
import stat as stat_mod
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]

WARNING_FLAGS = [
    "-Wall",
    "-Wextra",
    "-Wpedantic",
    "-Wshadow",
    "-Wconversion",
    "-Wsign-conversion",
    "-Werror",
]

CPP23_FLAGS = ["-std=c++23"]
CPP26_FLAGS = ["-std=c++26"]
CPP23_MOD_FLAGS = ["-std=c++23", "-fmodules"]
CPP26_MOD_FLAGS = ["-std=c++26", "-fmodules"]
CPP29_SIX_FLAGS = [
    "-std=c++29",
    "-fmodules",
    "-freflection",
    "-fcontracts",
    "-fcontract-evaluation-semantic=enforce",
    "-fpattern-matching",
]

PUBLISHED_010_SHA256 = "677e8b4140c143e7ce2d180bcf6e91ea0a896d7d8a2dce9f55c41b9d8d65d63f"
ACTIVE_VERSION = "0.2.0"
ACTIVE_PROJECT = "cxcore-0-2-0"

# Preserved C++ source hashes verified by the full 8x 36,847,853-check build/tv runtime matrix.
VALIDATED_CXX_PINS = {
    "support/cx/safety.hpp": "f5f1b680c5f800dfc9a42b038a2c48e5a07911a6f5c5dd95f8dff08328c597e6",
    "support/cx/core.hpp": "01cdf739d1ac9c81ab675db1c61dc9ba02b7c5007fc5e3a65cb025b9d8b868fc",
    "support/cx/core/result.hpp": "13cf902bffa6275debd105b87f019e5517dc563e58533184225435611b4d14d2",
    "support/cx/core/bounded.hpp": "369943dd92fe002afe8b886f6f9844c6fb604ca7fd7ed8ff2717a47423c9abfb",
    "support/cx/core/text.hpp": "d2a2e1555bc58fa420e04a7f2b5fd9a0773a2d50fcaa6588140c6261b24f8a90",
    "tests/core_text_test.cpp": "98caa2ea3f31215b086fc5e428d98f433a4be5dd59cd701da5751fcf3ae90711",
}

EXPECTED_PRESERVED_DIGESTS = {
    "aurora-image": "5cacbe439ecbb52f3b8598df2b3d27ca5815d8fabbbbd1fd7ae4ca377fb61585",
    "aurora-model": "4970b57b3eff465f366387f22b0aa6aae82019f4acf50422ff9d95d7d00c2416",
    "cx-model": "8bf8fea0ed442b92c166406bcff388cefa1fe1b863c2d4327ec6f8fc5022779a",
    "fmt": "60c675d1c21c60749be967d0fa35b52cd64144f5ec67ef2dabed571bea86903d",
}

HEADER_COMPILE_NEGATIVES: list[tuple[str, str]] = [
    (
        "tv_no_unchecked_sv_ctor",
        "#include <string_view>\n#include <cx/core/text.hpp>\n"
        "void f() { cx::TextView tv(std::string_view{\"hi\"}); (void)tv; }\n",
    ),
    (
        "tv_no_unchecked_cstr_ctor",
        "#include <cx/core/text.hpp>\n"
        "void f() { cx::TextView tv(\"hi\"); (void)tv; }\n",
    ),
    (
        "tv_no_aggregate_init",
        "#include <cx/core/text.hpp>\n"
        "void f() { cx::TextView tv{\"hi\"}; (void)tv; }\n",
    ),
    (
        "tv_no_string_ctor",
        "#include <string>\n#include <cx/core/text.hpp>\n"
        "void f() { cx::TextView tv(std::string(\"hi\")); (void)tv; }\n",
    ),
    (
        "tv_no_implicit_to_sv",
        "#include <string_view>\n#include <cx/core/text.hpp>\n"
        "std::string_view f() { cx::TextView tv{}; std::string_view sv = tv; return sv; }\n",
    ),
    (
        "tv_check_temp_string",
        "#include <string>\n#include <cx/core/text.hpp>\n"
        "auto f() { return cx::TextView::check(std::string(\"hi\")); }\n",
    ),
    (
        "tv_check_moved_string",
        "#include <string>\n#include <utility>\n#include <cx/core/text.hpp>\n"
        "auto f() { std::string s = \"hi\"; return cx::TextView::check(std::move(s)); }\n",
    ),
    (
        "tv_check_const_rvalue_string",
        "#include <string>\n#include <cx/core/text.hpp>\n"
        "const std::string make_cs() { return \"hi\"; }\n"
        "auto f() { return cx::TextView::check(make_cs()); }\n",
    ),
    (
        "tv_check_moved_const_string",
        "#include <string>\n#include <utility>\n#include <cx/core/text.hpp>\n"
        "auto f() { const std::string s = \"hi\"; return cx::TextView::check(std::move(s)); }\n",
    ),
    (
        "tv_check_string_literal_s",
        "#include <string>\n#include <cx/core/text.hpp>\n"
        "auto f() { using namespace std::string_literals; return cx::TextView::check(\"hi\"s); }\n",
    ),
    (
        "tv_check_custom_owning_rvalue",
        "#include <string>\n#include <string_view>\n#include <cx/core/text.hpp>\n"
        "struct Own { std::string s; operator std::string_view() const { return s; } };\n"
        "auto f() { return cx::TextView::check(Own{\"hi\"}); }\n",
    ),
    (
        "tv_check_nullptr",
        "#include <cx/core/text.hpp>\n"
        "auto f() { return cx::TextView::check(nullptr); }\n",
    ),
    (
        "tv_check_explicit_tparam_bypass",
        "#include <string>\n#include <string_view>\n#include <cx/core/text.hpp>\n"
        "auto f() { return cx::TextView::check<std::string_view>(std::string(\"hi\")); }\n",
    ),
    (
        "tv_check_char_array_rvalue",
        "#include <cx/core/text.hpp>\n"
        "using A = char[3];\n"
        "auto f() { return cx::TextView::check(A{'h', 'i', '\\0'}); }\n",
    ),
    (
        "tv_check_char8_literal",
        "#include <cx/core/text.hpp>\n"
        "auto f() { return cx::TextView::check(u8\"hi\"); }\n",
    ),
    (
        "tv_utf8_no_mutation",
        "#include <cx/core/text.hpp>\n"
        "void f() { auto r = cx::TextView::check(\"hi\"); if (r) r->utf8()[0] = 'x'; }\n",
    ),
    (
        "tv_no_private_field_access",
        "#include <cx/core/text.hpp>\n"
        "void f() { cx::TextView tv{}; tv.utf8_ = \"bad\"; }\n",
    ),
    (
        "tv_slice_bool_offset",
        "#include <cx/core/text.hpp>\n"
        "auto f() { cx::TextView tv{}; return tv.slice_bytes(true, 0); }\n",
    ),
    (
        "tv_slice_char_count",
        "#include <cx/core/text.hpp>\n"
        "auto f() { cx::TextView tv{}; return tv.slice_bytes(0, 'a'); }\n",
    ),
    (
        "tv_slice_double_offset",
        "#include <cx/core/text.hpp>\n"
        "auto f() { cx::TextView tv{}; return tv.slice_bytes(1.5, 0); }\n",
    ),
    (
        "tv_slice_explicit_tparam_narrow",
        "#include <cstdint>\n#include <cx/core/text.hpp>\n"
        "auto f() { cx::TextView tv{}; return tv.slice_bytes<std::uint8_t>(256, 0); }\n",
    ),
    (
        "bytes_const_no_mutation",
        "#include <cstddef>\n#include <cx/core/text.hpp>\n"
        "void f(cx::Bytes b) { b[0] = std::byte{1}; }\n",
    ),
    (
        "bytes_no_to_mutable",
        "#include <cx/core/text.hpp>\n"
        "cx::MutableBytes f(cx::Bytes b) { return b; }\n",
    ),
    (
        "texterror_no_default_ctor",
        "#include <cx/core/text.hpp>\n"
        "void f() { cx::TextError e; (void)e; }\n",
    ),
    (
        "texterror_no_cstr_ctor",
        "#include <cx/core/text.hpp>\n"
        "cx::TextError f() { return cx::TextError(\"secret\"); }\n",
    ),
    (
        "texterror_no_sv_ctor",
        "#include <string_view>\n#include <cx/core/text.hpp>\n"
        "cx::TextError f() { return cx::TextError(std::string_view(\"secret\")); }\n",
    ),
    (
        "texterror_no_string_ctor",
        "#include <string>\n#include <cx/core/text.hpp>\n"
        "cx::TextError f() { return cx::TextError(std::string(\"secret\")); }\n",
    ),
]

MODULE_COMPILE_NEGATIVES: list[tuple[str, str]] = [
    (
        "mod_tv_no_unchecked_ctor",
        "import cx.core;\nvoid f() { cx::TextView tv(\"hi\"); (void)tv; }\n",
    ),
    (
        "mod_tv_check_temp_string",
        "#include <string>\nimport cx.core;\n"
        "auto f() { return cx::TextView::check(std::string(\"hi\")); }\n",
    ),
    (
        "mod_tv_check_const_rvalue_string",
        "#include <string>\nimport cx.core;\n"
        "const std::string make_cs() { return \"hi\"; }\n"
        "auto f() { return cx::TextView::check(make_cs()); }\n",
    ),
    (
        "mod_tv_check_nullptr",
        "import cx.core;\nauto f() { return cx::TextView::check(nullptr); }\n",
    ),
    (
        "mod_tv_utf8_no_mutation",
        "import cx.core;\nvoid f() { auto r = cx::TextView::check(\"hi\"); if (r) r->utf8()[0] = 'x'; }\n",
    ),
    (
        "mod_bytes_const_no_mutation",
        "#include <cstddef>\nimport cx.core;\n"
        "void f(cx::Bytes b) { b[0] = std::byte{1}; }\n",
    ),
    (
        "mod_texterror_no_string_ctor",
        "#include <string>\nimport cx.core;\n"
        "cx::TextError f() { return cx::TextError(std::string(\"secret\")); }\n",
    ),
]


def sha256_file(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


class CallRecorder:
    def __init__(self, log_path: Path) -> None:
        self.log_path = log_path
        self.count = 0
        self.log_path.parent.mkdir(parents=True, exist_ok=True)
        self.log_path.write_text("", encoding="utf-8", newline="\n")

    def run(
        self,
        label: str,
        cmd: list[str],
        *,
        cwd: Path,
        env: dict[str, str],
        timeout: int = 240,
    ) -> subprocess.CompletedProcess[str]:
        proc = subprocess.run(cmd, cwd=cwd, env=env, capture_output=True, text=True, timeout=timeout)
        self.count += 1
        rec = {
            "id": self.count,
            "label": label,
            "argv": cmd,
            "cwd": str(cwd),
            "returncode": proc.returncode,
            "stdoutHead": proc.stdout[:400],
            "stderrHead": proc.stderr[:400],
        }
        with self.log_path.open("a", encoding="utf-8", newline="\n") as fh:
            fh.write(json.dumps(rec, ensure_ascii=False) + "\n")
        return proc


def restricted_env(
    work: Path,
    *,
    extra_bins: list[Path] | None = None,
    cxc: Path | None = None,
    cx_index: Path | None = None,
    cache_tag: str = "d",
) -> dict[str, str]:
    tmp_dir = work / f"t-{cache_tag}"
    sdk_dir = work / f"s-{cache_tag}"
    tgt_dir = work / f"g-{cache_tag}"
    for d in (tmp_dir, sdk_dir, tgt_dir):
        d.mkdir(parents=True, exist_ok=True)
    env: dict[str, str] = {}
    for key in ("SYSTEMROOT", "SystemRoot", "WINDIR", "HOME", "USERPROFILE"):
        if key in os.environ:
            env[key] = os.environ[key]
    parts: list[str] = []
    if extra_bins:
        parts.extend(str(p) for p in extra_bins)
    if os.name == "nt":
        sysroot = os.environ.get("SystemRoot", r"C:\Windows")
        parts.append(str(Path(sysroot) / "System32"))
    else:
        parts.extend(["/usr/bin", "/bin"])
    env["PATH"] = os.pathsep.join(parts)
    env["TEMP"] = str(tmp_dir)
    env["TMP"] = str(tmp_dir)
    env["NO_COLOR"] = "1"
    env["PYTHONDONTWRITEBYTECODE"] = "1"
    env["CX_SDK_STORE"] = str(sdk_dir)
    env["CX_TARGET_STORE"] = str(tgt_dir)
    if cxc is not None:
        env["CX_CXC"] = str(cxc)
    if cx_index is not None:
        env["CX_INDEX"] = str(cx_index)
    return env


def tool_info(rec: CallRecorder, exe: Path, env: dict[str, str], label: str) -> dict[str, str]:
    res = rec.run(f"version:{label}", [str(exe), "--version"], cwd=ROOT, env=env, timeout=30)
    if res.returncode != 0:
        raise RuntimeError(f"failed to query version for {exe}: {res.stderr}")
    first = res.stdout.splitlines()[0].strip() if res.stdout.strip() else ""
    return {"path": str(exe), "sha256": sha256_file(exe), "version": first}


def collect_source_pins(index_dir: Path) -> dict[str, str]:
    rel_paths = [
        "support/cx/safety.hpp",
        "support/cx/core.hpp",
        "support/cx/core/result.hpp",
        "support/cx/core/bounded.hpp",
        "support/cx/core/text.hpp",
        "cx-index/sources/cxcore/cx.toml",
        "cx-index/sources/cxcore/LICENSE",
        "cx-index/sources/cxcore/src/cx.core.cppm",
        "cx-index/sources/cxcore/src/cx/safety.hpp",
        "cx-index/sources/cxcore/src/cx/core.hpp",
        "cx-index/sources/cxcore/src/cx/core/result.hpp",
        "cx-index/sources/cxcore/src/cx/core/bounded.hpp",
        f"cx-index/sources/{ACTIVE_PROJECT}/cx.toml",
        f"cx-index/sources/{ACTIVE_PROJECT}/LICENSE",
        f"cx-index/sources/{ACTIVE_PROJECT}/src/cx.core.cppm",
        f"cx-index/sources/{ACTIVE_PROJECT}/src/cx/safety.hpp",
        f"cx-index/sources/{ACTIVE_PROJECT}/src/cx/core.hpp",
        f"cx-index/sources/{ACTIVE_PROJECT}/src/cx/core/result.hpp",
        f"cx-index/sources/{ACTIVE_PROJECT}/src/cx/core/bounded.hpp",
        f"cx-index/sources/{ACTIVE_PROJECT}/src/cx/core/text.hpp",
        "tools/sync_cxcore.py",
        "tests/core_text_test.cpp",
        "tests/core_text.py",
    ]
    pins: dict[str, str] = {}
    for rel in rel_paths:
        p = ROOT / rel
        if p.is_file():
            pins[rel] = sha256_file(p)
    pins["cx-index/index.json"] = sha256_file(index_dir / "index.json")
    return pins


def snapshot_tree_bytes(root: Path) -> dict[str, bytes]:
    snap: dict[str, bytes] = {}
    for rel in (
        "cx-index/index.json",
        "cx-index/sources/cxcore",
        f"cx-index/sources/{ACTIVE_PROJECT}",
    ):
        p = root / rel
        if p.is_file() and not p.is_symlink():
            snap[rel] = p.read_bytes()
        elif p.is_dir() and not p.is_symlink():
            for f in sorted(p.rglob("*")):
                if f.is_file() and not f.is_symlink():
                    snap[f.relative_to(root).as_posix()] = f.read_bytes()
    return snap


def check_sync_multi_version(rec: CallRecorder, work: Path, index_dir: Path) -> dict[str, object]:
    py = sys.executable
    env = restricted_env(work, cache_tag="sync")
    sync_script = ROOT / "tools/sync_cxcore.py"

    # 1. Real repository read-only check must pass and verify both 0.1.0 and 0.2.0.
    r = rec.run("sync:check", [py, "-I", str(sync_script), "--json"], cwd=ROOT, env=env, timeout=60)
    if r.returncode != 0:
        raise RuntimeError(f"sync_cxcore.py failed:\n{r.stdout}\n{r.stderr}")
    report = json.loads(r.stdout)
    assert report["format"] == "cxcore-sync/2", report
    assert report["status"] == "ok", report
    assert report["version"] == ACTIVE_VERSION, report
    assert report["sourceProject"] == ACTIVE_PROJECT, report
    assert len(report["inventory"]) == 8, report["inventory"]
    assert "src/cx/core/text.hpp" in report["inventory"], report
    assert "src/cx/core/text.hpp" in report["syncedHeaders"], report
    pub01 = report["published"]["0.1.0"]
    assert pub01["sourceSha256"] == PUBLISHED_010_SHA256, pub01
    assert pub01["sourceProject"] == "cxcore", pub01
    assert len(pub01["inventory"]) == 7, pub01
    assert "src/cx/core/text.hpp" not in pub01["inventory"], pub01
    active_sha = report["sourceSha256"]
    active_published = report.get("activePublished", False)

    index_doc = json.loads((index_dir / "index.json").read_bytes().decode("utf-8"))
    for pkg_name, expected_sha in EXPECTED_PRESERVED_DIGESTS.items():
        actual_sha = index_doc["packages"][pkg_name]["versions"][-1]["source"]["sha256"]
        if actual_sha != expected_sha:
            raise RuntimeError(f"unrelated package {pkg_name} digest changed: {actual_sha} != {expected_sha}")
    by_ver = {v["version"]: v for v in index_doc["packages"]["cxcore"]["versions"]}
    assert by_ver["0.1.0"]["source"]["sha256"] == PUBLISHED_010_SHA256
    assert by_ver["0.1.0"]["source"]["project"] == "cxcore"
    assert by_ver[ACTIVE_VERSION]["source"]["sha256"] == active_sha
    assert by_ver[ACTIVE_VERSION]["source"]["project"] == ACTIVE_PROJECT

    def make_copy(tag: str) -> Path:
        c = work / f"sy-{tag}"
        if c.exists():
            shutil.rmtree(c)
        shutil.copytree(ROOT / "support/cx", c / "support/cx")
        shutil.copytree(ROOT / "cx-index/sources/cxcore", c / "cx-index/sources/cxcore")
        shutil.copytree(ROOT / f"cx-index/sources/{ACTIVE_PROJECT}", c / f"cx-index/sources/{ACTIVE_PROJECT}")
        (c / "cx-index/sources/cx-model").mkdir(parents=True, exist_ok=True)
        shutil.copyfile(
            ROOT / "cx-index/sources/cx-model/LICENSE",
            c / "cx-index/sources/cx-model/LICENSE",
        )
        shutil.copyfile(index_dir / "index.json", c / "cx-index/index.json")
        return c

    def expect_abort_zero_writes(tag: str, mutate_fn) -> dict[str, object]:
        c = make_copy(tag)
        mutate_fn(c)
        # Pre-drift active 0.2.0 LICENSE so any premature Phase-2 write would mutate it.
        act_lic = c / f"cx-index/sources/{ACTIVE_PROJECT}/LICENSE"
        if act_lic.is_file():
            act_lic.write_text("PRE-DRIFT-ACTIVE\n", encoding="utf-8", newline="\n")
        before = snapshot_tree_bytes(c)
        p_chk = rec.run(
            f"sync:check-reject:{tag}",
            [py, "-I", str(sync_script), "--root", str(c)],
            cwd=c,
            env=env,
            timeout=60,
        )
        if p_chk.returncode == 0:
            raise RuntimeError(f"case '{tag}' unexpectedly passed read-only check")
        p_wr = rec.run(
            f"sync:write-reject:{tag}",
            [py, "-I", str(sync_script), "--root", str(c), "--write"],
            cwd=c,
            env=env,
            timeout=60,
        )
        if p_wr.returncode == 0:
            raise RuntimeError(f"case '{tag}' unexpectedly passed --write")
        after = snapshot_tree_bytes(c)
        if after != before:
            raise RuntimeError(f"case '{tag}' mutated files despite failed preflight!")
        return {
            "case": tag,
            "checkRejected": True,
            "writeRejected": True,
            "zeroWritesVerified": True,
            "stderr": p_wr.stderr.strip(),
        }

    def mutate_index(c: Path, fn) -> None:
        p = c / "cx-index/index.json"
        doc = json.loads(p.read_bytes().decode("utf-8"))
        fn(doc)
        p.write_text(json.dumps(doc, indent=2, sort_keys=True) + "\n", encoding="utf-8", newline="\n")

    # 2. Published 0.1.0 immutability rejections (source tamper, stray header, historical index tamper).
    pub_rejections = [
        expect_abort_zero_writes(
            "pub01_bounded_tamper",
            lambda c: (c / "cx-index/sources/cxcore/src/cx/core/bounded.hpp").write_text(
                (c / "cx-index/sources/cxcore/src/cx/core/bounded.hpp").read_text(encoding="utf-8")
                + "\n// tampered\n",
                encoding="utf-8",
                newline="\n",
            ),
        ),
        expect_abort_zero_writes(
            "pub01_stray_text_header",
            lambda c: shutil.copyfile(
                ROOT / "support/cx/core/text.hpp",
                c / "cx-index/sources/cxcore/src/cx/core/text.hpp",
            ),
        ),
        expect_abort_zero_writes(
            "pub01_index_sha_tamper",
            lambda c: mutate_index(
                c,
                lambda d: next(v for v in d["packages"]["cxcore"]["versions"] if v["version"] == "0.1.0")[
                    "source"
                ].__setitem__("sha256", "0" * 64),
            ),
        ),
        expect_abort_zero_writes(
            "pub01_index_project_tamper",
            lambda c: mutate_index(
                c,
                lambda d: next(v for v in d["packages"]["cxcore"]["versions"] if v["version"] == "0.1.0")[
                    "source"
                ].__setitem__("project", "cxcore-alt"),
            ),
        ),
    ]

    # 3. Active 0.2.0 metadata mismatch & destination parent-chain preflight rejections.
    active_preflight_rejections = [
        expect_abort_zero_writes(
            "act02_toml_version_mismatch",
            lambda c: (c / f"cx-index/sources/{ACTIVE_PROJECT}/cx.toml").write_text(
                (c / f"cx-index/sources/{ACTIVE_PROJECT}/cx.toml")
                .read_text(encoding="utf-8")
                .replace('version = "0.2.0"', 'version = "0.3.0"'),
                encoding="utf-8",
                newline="\n",
            ),
        ),
        expect_abort_zero_writes(
            "act02_index_project_mismatch",
            lambda c: mutate_index(
                c,
                lambda d: next(
                    v for v in d["packages"]["cxcore"]["versions"] if v["version"] == ACTIVE_VERSION
                )["source"].__setitem__("project", "cxcore-wrong"),
            ),
        ),
        expect_abort_zero_writes(
            "act02_parent_regular_file",
            lambda c: (
                shutil.rmtree(c / f"cx-index/sources/{ACTIVE_PROJECT}/src/cx/core"),
                (c / f"cx-index/sources/{ACTIVE_PROJECT}/src/cx/core").write_text(
                    "not-a-dir\n", encoding="utf-8", newline="\n"
                ),
            ),
        ),
    ]

    # Deterministic in-process preflight checks for S_IFLNK and FILE_ATTRIBUTE_REPARSE_POINT on active 0.2.0.
    spec = importlib.util.spec_from_file_location("sync_cxcore_mod_v2", sync_script)
    assert spec is not None and spec.loader is not None
    sync_mod = importlib.util.module_from_spec(spec)
    sys.modules[spec.name] = sync_mod
    spec.loader.exec_module(sync_mod)

    for sim_case, mode_bits, file_attrs in [
        ("act02_parent_s_iflnk_inprocess", stat_mod.S_IFLNK | 0o777, 0),
        ("act02_parent_reparse_attr_inprocess", stat_mod.S_IFDIR | 0o755, 0x400),
    ]:
        sim_root = make_copy(sim_case)
        (sim_root / f"cx-index/sources/{ACTIVE_PROJECT}/LICENSE").write_text(
            "PRE-DRIFT-ACTIVE\n", encoding="utf-8", newline="\n"
        )
        before_sim = snapshot_tree_bytes(sim_root)
        target_parent = (sim_root / f"cx-index/sources/{ACTIVE_PROJECT}/src/cx/core").resolve()
        real_lstat = sync_mod.lstat_or_none

        class _FakeStat:
            def __init__(self, st_mode: int, st_file_attributes: int) -> None:
                self.st_mode = st_mode
                self.st_file_attributes = st_file_attributes

        def _injected_lstat(path: Path, _t=target_parent, _m=mode_bits, _a=file_attrs):
            if path.absolute() == _t:
                return _FakeStat(_m, _a)
            return real_lstat(path)

        sync_mod.lstat_or_none = _injected_lstat
        try:
            try:
                sync_mod.check_or_sync(sim_root.absolute(), write=True)
            except ValueError as exc:
                err_msg = str(exc)
            else:
                raise RuntimeError(f"{sim_case} unexpectedly succeeded!")
        finally:
            sync_mod.lstat_or_none = real_lstat

        if snapshot_tree_bytes(sim_root) != before_sim:
            raise RuntimeError(f"{sim_case} mutated files despite failed preflight!")
        active_preflight_rejections.append(
            {
                "case": sim_case,
                "mode": "inprocess_stat_injection",
                "writeRejected": True,
                "zeroWritesVerified": True,
                "error": err_msg,
            }
        )

    # 4. Repair an unpublished active version; reject drift with zero writes once sealed.
    c_rep = make_copy("act02-repair")
    pub01_before = {
        k: v for k, v in snapshot_tree_bytes(c_rep).items() if k.startswith("cx-index/sources/cxcore/")
    }
    (c_rep / f"cx-index/sources/{ACTIVE_PROJECT}/src/cx/core/text.hpp").unlink()
    mutate_index(
        c_rep,
        lambda d: next(
            v for v in d["packages"]["cxcore"]["versions"] if v["version"] == ACTIVE_VERSION
        )["source"].__setitem__("sha256", "0" * 64),
    )
    p_chk_drift = rec.run(
        "sync:act02-missing-text-check",
        [py, "-I", str(sync_script), "--root", str(c_rep)],
        cwd=c_rep,
        env=env,
        timeout=60,
    )
    if p_chk_drift.returncode == 0:
        raise RuntimeError("missing active 0.2.0 text.hpp unexpectedly passed check")
    repair_before = snapshot_tree_bytes(c_rep)
    p_fix = rec.run(
        "sync:act02-write-repair",
        [py, "-I", str(sync_script), "--root", str(c_rep), "--write", "--json"],
        cwd=c_rep,
        env=env,
        timeout=60,
    )
    if active_published:
        if p_fix.returncode == 0:
            raise RuntimeError("published current --write unexpectedly repaired immutable material")
        assert snapshot_tree_bytes(c_rep) == repair_before, "rejected write changed bytes"
    else:
        if p_fix.returncode != 0:
            raise RuntimeError(f"active 0.2.0 --write repair failed:\n{p_fix.stderr}")
        repaired = json.loads(p_fix.stdout)
        assert repaired["sourceSha256"] == active_sha
        assert repaired["published"]["0.1.0"]["sourceSha256"] == PUBLISHED_010_SHA256
        assert (c_rep / "cx-index/index.json").read_bytes() == (index_dir / "index.json").read_bytes()
    pub01_after = {
        k: v for k, v in snapshot_tree_bytes(c_rep).items() if k.startswith("cx-index/sources/cxcore/")
    }
    assert pub01_after == pub01_before, "published 0.1.0 bytes changed during active 0.2.0 --write!"

    print(
        f"PASS multi-version sync: active 0.2.0={active_sha[:12]}... (8 files), "
        f"immutable 0.1.0={PUBLISHED_010_SHA256[:12]}... (7 files), "
        f"{len(pub_rejections)} historical + {len(active_preflight_rejections)} active preflight rejections",
        flush=True,
    )
    return {
        "activeVersion": ACTIVE_VERSION,
        "activeProject": ACTIVE_PROJECT,
        "activeSourceSha256": active_sha,
        "activeInventory": report["inventory"],
        "published010SourceSha256": PUBLISHED_010_SHA256,
        "published010Inventory": pub01["inventory"],
        "preservedDigests": EXPECTED_PRESERVED_DIGESTS,
        "publishedTamperRejections": pub_rejections,
        "activePreflightRejections": active_preflight_rejections,
        "activePublished": active_published,
        "activeWriteRepairPreserves010AndIndex": not active_published,
        "publishedWriteRejectedWithoutChanges": active_published,
    }


def check_header_matrix(
    rec: CallRecorder,
    compiler: Path,
    compiler_label: str,
    env: dict[str, str],
    work: Path,
    include_dir: Path,
    include_label: str,
    profiles: list[tuple[str, list[str]]],
    *,
    skip_runtime_matrix: bool = False,
) -> list[dict[str, object]]:
    exe_suffix = ".exe" if os.name == "nt" else ""
    results: list[dict[str, object]] = []
    out_root = work / f"hdr-{compiler_label}-{include_label}"
    out_root.mkdir(parents=True, exist_ok=True)

    if skip_runtime_matrix:
        for rel, expected_sha in VALIDATED_CXX_PINS.items():
            actual = sha256_file(ROOT / rel)
            if actual != expected_sha:
                raise RuntimeError(
                    f"--skip-runtime-matrix refused: {rel} changed ({actual} != {expected_sha})"
                )

    standalone_src = out_root / "standalone_text.cpp"
    standalone_src.write_text(
        "// SPDX-License-Identifier: Apache-2.0\n"
        "#include <array>\n#include <cstddef>\n#include <string_view>\n"
        "#include <cx/core/text.hpp>\n"
        "int main() {\n"
        "    std::array<std::byte, 3> raw{std::byte{0x00}, std::byte{0x41}, std::byte{0x00}};\n"
        "    cx::Bytes b(raw);\n"
        "    if (b.size() != 3 || b[0] != std::byte{0x00}) return 1;\n"
        "    auto tv = cx::TextView::check(std::string_view(\"a\\0\\xE4\\xB8\\xAD\", 5));\n"
        "    if (!tv || tv->byte_size() != 5 || tv->code_points() != 3) return 2;\n"
        "    auto s = tv->slice_bytes(2, 3);\n"
        "    if (!s || s->code_points() != 1) return 3;\n"
        "    auto bad = tv->slice_bytes(3, 2);\n"
        "    if (bad || bad.error().code() != \"cx.text.invalid_boundary\" || "
        "bad.error().byte_offset() != 3) return 4;\n"
        "    return 0;\n"
        "}\n",
        encoding="utf-8",
        newline="\n",
    )

    for pname, flags in profiles:
        pdir = out_root / pname
        pdir.mkdir(parents=True, exist_ok=True)

        checks: int | str
        if skip_runtime_matrix:
            checks = "skipped_identical_validated_pins_build_tv"
        else:
            exe = pdir / f"core_text_test{exe_suffix}"
            b = rec.run(
                f"hdr:{compiler_label}:{include_label}:{pname}:build",
                [
                    str(compiler),
                    *flags,
                    *WARNING_FLAGS,
                    "-O2",
                    "-I",
                    str(include_dir),
                    str(ROOT / "tests/core_text_test.cpp"),
                    "-o",
                    str(exe),
                ],
                cwd=pdir,
                env=env,
            )
            if b.returncode != 0:
                raise RuntimeError(
                    f"[{compiler_label}/{include_label}/{pname}] core_text_test build failed:\n{b.stderr}"
                )
            r = rec.run(f"hdr:{compiler_label}:{include_label}:{pname}:run", [str(exe)], cwd=pdir, env=env)
            if r.returncode != 0:
                raise RuntimeError(
                    f"[{compiler_label}/{include_label}/{pname}] core_text_test run failed:\n{r.stderr}"
                )
            m = re.search(r"PASS core_text_test checks=(\d+)", r.stdout)
            if not m:
                raise RuntimeError(f"unexpected stdout: {r.stdout!r}")
            checks = int(m.group(1))

        sexe = pdir / f"standalone_text{exe_suffix}"
        sb = rec.run(
            f"hdr:{compiler_label}:{include_label}:{pname}:standalone-build",
            [
                str(compiler),
                *flags,
                *WARNING_FLAGS,
                "-O2",
                "-I",
                str(include_dir),
                str(standalone_src),
                "-o",
                str(sexe),
            ],
            cwd=pdir,
            env=env,
        )
        if sb.returncode != 0:
            raise RuntimeError(
                f"[{compiler_label}/{include_label}/{pname}] standalone text.hpp failed:\n{sb.stderr}"
            )
        sr = rec.run(
            f"hdr:{compiler_label}:{include_label}:{pname}:standalone-run", [str(sexe)], cwd=pdir, env=env
        )
        if sr.returncode != 0:
            raise RuntimeError(
                f"[{compiler_label}/{include_label}/{pname}] standalone text.hpp run failed:\n{sr.stderr}"
            )

        print(
            f"PASS header [{compiler_label}/{include_label}/{pname}]: {checks} + standalone <cx/core/text.hpp>",
            flush=True,
        )
        results.append(
            {
                "compiler": compiler_label,
                "includeSource": include_label,
                "profile": pname,
                "flags": flags,
                "runtimeChecks": checks,
                "standaloneTextHeaderOk": True,
            }
        )
    return results


def check_compile_negatives(
    rec: CallRecorder,
    cxc: Path,
    work: Path,
    include_dir: Path,
) -> dict[str, object]:
    env = restricted_env(work, cache_tag="neg")
    neg_dir = work / "neg"
    if neg_dir.exists():
        shutil.rmtree(neg_dir)
    neg_dir.mkdir(parents=True)

    profile_results: dict[str, object] = {}
    for pname, flags in [
        ("cpp23", CPP23_FLAGS),
        ("cpp26", CPP26_FLAGS),
        ("cpp29_six_flag", CPP29_SIX_FLAGS),
    ]:
        passed_cases = []
        for cname, src in HEADER_COMPILE_NEGATIVES:
            f = neg_dir / f"{cname}.cpp"
            if not f.exists():
                f.write_text(src, encoding="utf-8", newline="\n")
            p = rec.run(
                f"neg-hdr:{pname}:{cname}",
                [str(cxc), *flags, "-fsyntax-only", "-I", str(include_dir), str(f)],
                cwd=neg_dir,
                env=env,
                timeout=60,
            )
            if p.returncode == 0:
                raise RuntimeError(f"compile-negative [{pname}/{cname}] unexpectedly compiled!")
            passed_cases.append(
                {
                    "case": cname,
                    "rejected": True,
                    "stderrFirstLine": (p.stderr.splitlines()[0] if p.stderr.splitlines() else ""),
                }
            )
        profile_results[pname] = {"count": len(passed_cases), "cases": passed_cases}
        print(
            f"PASS header compile-negatives [{pname}]: {len(passed_cases)}/{len(HEADER_COMPILE_NEGATIVES)} rejected",
            flush=True,
        )

    strict_cases = [
        (
            "strict_tv_escape_local_string",
            "CX2004",
            "#include <string>\n#include <cx/core/text.hpp>\n"
            "cx::Result<cx::TextView, cx::TextError> f() {\n"
            "    std::string local = \"hello\";\n"
            "    return cx::TextView::check(local);\n"
            "}\n",
        ),
        (
            "strict_tv_escape_local_slice",
            "CX2004",
            "#include <string>\n#include <cx/core/text.hpp>\n"
            "cx::Result<cx::TextView, cx::TextError> f() {\n"
            "    std::string local = \"hello\";\n"
            "    auto tv = cx::TextView::check(local);\n"
            "    if (!tv) return std::unexpected(tv.error());\n"
            "    return tv->slice_bytes(0, 3);\n"
            "}\n",
        ),
        (
            "strict_tv_invalidated_by_push_back",
            "CX2003",
            "#include <string>\n#include <cx/core/text.hpp>\n"
            "std::size_t f() {\n"
            "    std::string s = \"hello\";\n"
            "    auto tv = cx::TextView::check(s);\n"
            "    s.push_back('!');\n"
            "    return tv ? tv->byte_size() : 0;\n"
            "}\n",
        ),
        (
            "strict_tv_invalidated_by_element_write",
            "CX2008",
            "#include <string>\n#include <cx/core/text.hpp>\n"
            "std::size_t f() {\n"
            "    std::string s = \"hello\";\n"
            "    auto tv = cx::TextView::check(s);\n"
            "    s[0] = static_cast<char>(0xFF);\n"
            "    return tv ? tv->byte_size() : 0;\n"
            "}\n",
        ),
        (
            "strict_bytes_escape_local_array",
            "CX2004",
            "#include <array>\n#include <cstddef>\n#include <cx/core/text.hpp>\n"
            "cx::Bytes f() {\n"
            "    std::array<std::byte, 4> local{};\n"
            "    return cx::Bytes(local);\n"
            "}\n",
        ),
    ]
    strict_results = []
    for cname, expected_code, src in strict_cases:
        f = neg_dir / f"{cname}.cpp"
        f.write_text(src, encoding="utf-8", newline="\n")
        p = rec.run(
            f"neg-strict:{cname}",
            [str(cxc), "-std=c++23", "-fcx-safety=strict", "-fsyntax-only", "-I", str(include_dir), str(f)],
            cwd=neg_dir,
            env=env,
            timeout=60,
        )
        codes = sorted(set(re.findall(r"\[CX\d+\]", p.stderr)))
        if p.returncode == 0 or f"[{expected_code}]" not in codes:
            raise RuntimeError(
                f"strict negative [{cname}] expected [{expected_code}], rc={p.returncode}, codes={codes}\n{p.stderr}"
            )
        strict_results.append({"case": cname, "expected": expected_code, "observedCodes": codes})
        print(f"PASS strict borrow negative [{cname}]: {codes}", flush=True)

    return {"headerProfiles": profile_results, "strictBorrowNegatives": strict_results}


def check_include_free_module_consumer(
    rec: CallRecorder,
    cxc: Path,
    work: Path,
    pkg_src: Path,
) -> dict[str, object]:
    env = restricted_env(work, cache_tag="imponly")
    root_dir = work / "imponly"
    if root_dir.exists():
        shutil.rmtree(root_dir)
    root_dir.mkdir(parents=True)

    consumer = root_dir / "main.cpp"
    consumer.write_text(
        "// SPDX-License-Identifier: Apache-2.0\n"
        "import cx.core;\n\n"
        "static_assert(noexcept(cx::TextView::check(\"ok\")));\n\n"
        "constexpr bool check_ct() {\n"
        "    constexpr cx::TextView empty{};\n"
        "    if (!empty.empty() || empty.byte_size() != 0 || empty.code_points() != 0)\n"
        "        return false;\n"
        "    auto ok = cx::TextView::check(\"hi\\xE4\\xB8\\xAD\");\n"
        "    if (!ok || ok->byte_size() != 5 || ok->code_points() != 3)\n"
        "        return false;\n"
        "    auto sub = ok->slice_bytes(2, 3);\n"
        "    if (!sub || sub->byte_size() != 3 || sub->code_points() != 1)\n"
        "        return false;\n"
        "    auto tail = ok->slice_bytes(5, 0);\n"
        "    if (!tail || !tail->empty())\n"
        "        return false;\n"
        "    auto split = ok->slice_bytes(3, 2);\n"
        "    if (split || split.error().kind() != cx::TextErrorCode::invalid_boundary ||\n"
        "        split.error().byte_offset() != 3)\n"
        "        return false;\n"
        "    auto bad = cx::TextView::check(\"a\\xC0\\x80\");\n"
        "    if (bad || bad.error().kind() != cx::TextErrorCode::invalid_utf8 ||\n"
        "        bad.error().byte_offset() != 1)\n"
        "        return false;\n"
        "    auto a = cx::TextView::check(\"Z\");\n"
        "    auto b = cx::TextView::check(\"\\xC2\\x80\");\n"
        "    if (!a || !b || !(*a < *b) || !(*b > *a) || (*a == *b))\n"
        "        return false;\n"
        "    cx::Bytes eb{};\n"
        "    cx::MutableBytes emb{};\n"
        "    return eb.empty() && emb.empty();\n"
        "}\n"
        "static_assert(check_ct());\n\n"
        "int main() {\n"
        "    auto tv = cx::TextView::check(\"Caf\\xC3\\xA9\\xF0\\x9F\\x98\\x80\");\n"
        "    if (!tv || tv->byte_size() != 9 || tv->code_points() != 5)\n"
        "        return 1;\n"
        "    auto emoji = tv->slice_bytes(5, 4);\n"
        "    if (!emoji || emoji->code_points() != 1)\n"
        "        return 2;\n"
        "    auto oob = tv->slice_bytes(9, 1);\n"
        "    if (oob || oob.error().kind() != cx::TextErrorCode::out_of_range ||\n"
        "        oob.error().byte_offset() != 9)\n"
        "        return 3;\n"
        "    return 0;\n"
        "}\n",
        encoding="utf-8",
        newline="\n",
    )

    exe_suffix = ".exe" if os.name == "nt" else ""
    results: dict[str, object] = {}
    profiles = [
        ("cpp23_ordinary", CPP23_MOD_FLAGS),
        ("cpp23_strict", [*CPP23_MOD_FLAGS, "-fcx-safety=strict"]),
        ("cpp26_ordinary", CPP26_MOD_FLAGS),
        ("cpp26_strict", [*CPP26_MOD_FLAGS, "-fcx-safety=strict"]),
        ("cpp29_six_flag_ordinary", CPP29_SIX_FLAGS),
        ("cpp29_six_flag_strict", [*CPP29_SIX_FLAGS, "-fcx-safety=strict"]),
    ]

    for label, flags in profiles:
        pdir = root_dir / label
        pdir.mkdir(parents=True)
        r_mod = rec.run(
            f"imponly:{label}:mod",
            [
                str(cxc),
                *flags,
                *WARNING_FLAGS,
                "-I",
                str(pkg_src),
                "-c",
                str(pkg_src / "cx.core.cppm"),
                "-o",
                str(pdir / "cx.core.o"),
            ],
            cwd=pdir,
            env=env,
        )
        if r_mod.returncode != 0:
            raise RuntimeError(f"[imponly {label}] cx.core.cppm failed:\n{r_mod.stderr}")

        r_app = rec.run(
            f"imponly:{label}:app",
            [str(cxc), *flags, *WARNING_FLAGS, "-c", str(consumer), "-o", str(pdir / "main.o")],
            cwd=pdir,
            env=env,
        )
        if r_app.returncode != 0:
            raise RuntimeError(f"[imponly {label}] include-free consumer failed:\n{r_app.stderr}")

        exe = pdir / f"imponly{exe_suffix}"
        r_link = rec.run(
            f"imponly:{label}:link",
            [str(cxc), *flags, str(pdir / "cx.core.o"), str(pdir / "main.o"), "-o", str(exe)],
            cwd=pdir,
            env=env,
        )
        if r_link.returncode != 0:
            raise RuntimeError(f"[imponly {label}] link failed:\n{r_link.stderr}")

        r_run = rec.run(f"imponly:{label}:run", [str(exe)], cwd=pdir, env=env)
        if r_run.returncode != 0:
            raise RuntimeError(f"[imponly {label}] run failed ({r_run.returncode}): {r_run.stderr}")

        results[label] = {"flags": flags, "includeFree": True, "exitCode": 0}
        print(f"PASS include-free module consumer [{label}]", flush=True)

    return results


def check_mixed_tu_and_ordering(
    rec: CallRecorder,
    cxc: Path,
    work: Path,
    pkg_src: Path,
    support_dir: Path,
) -> dict[str, object]:
    env = restricted_env(work, cache_tag="mix")
    mix_dir = work / "mix"
    if mix_dir.exists():
        shutil.rmtree(mix_dir)
    mix_dir.mkdir(parents=True)

    mod_unit = mix_dir / "mod_text.cpp"
    mod_unit.write_text(
        "// SPDX-License-Identifier: Apache-2.0\n"
        "#include <array>\n#include <cstddef>\n#include <expected>\n#include <string_view>\n"
        "import cx.core;\n\n"
        "cx::Result<cx::TextView, cx::TextError> hdr_check_text(std::string_view sv);\n"
        "cx::Result<cx::TextView, cx::TextError> hdr_slice_text(cx::TextView tv, std::size_t off, std::size_t cnt);\n"
        "std::size_t hdr_count_nul_bytes(cx::Bytes b);\n\n"
        "cx::Result<cx::TextView, cx::TextError> mod_check_and_tail(std::string_view sv) {\n"
        "    auto tv = cx::TextView::check(sv);\n"
        "    if (!tv) return std::unexpected(tv.error());\n"
        "    return tv->slice_bytes(tv->byte_size(), 0);\n"
        "}\n\n"
        "int run_mod_side() {\n"
        "    const std::string_view sample(\"a\\0\\xC3\\xA9\\xE4\\xB8\\xAD\\xF0\\x9F\\x98\\x80\", 11);\n"
        "    auto tv = hdr_check_text(sample);\n"
        "    if (!tv || tv->byte_size() != 11 || tv->code_points() != 5) return 101;\n"
        "    auto sub = hdr_slice_text(*tv, 2, 5);\n"
        "    if (!sub || sub->byte_size() != 5 || sub->code_points() != 2) return 102;\n"
        "    auto split = hdr_slice_text(*tv, 3, 4);\n"
        "    if (split || split.error() != cx::TextError::invalid_boundary(3, cx::TextOperation::text_slice_bytes))\n"
        "        return 103;\n"
        "    auto bad = hdr_check_text(\"ok\\xED\\xA0\\x80\");\n"
        "    if (bad || bad.error() != cx::TextError::invalid_utf8(2, cx::TextOperation::text_check) ||\n"
        "        bad.error().code() != \"cx.text.invalid_utf8\")\n"
        "        return 104;\n"
        "    std::array<std::byte, 4> buf{std::byte{0x00}, std::byte{0x41}, std::byte{0x00}, std::byte{0xFF}};\n"
        "    if (hdr_count_nul_bytes(cx::Bytes(buf)) != 2) return 105;\n"
        "    return 0;\n"
        "}\n",
        encoding="utf-8",
        newline="\n",
    )

    hdr_unit = mix_dir / "hdr_text.cpp"
    hdr_unit.write_text(
        "// SPDX-License-Identifier: Apache-2.0\n"
        "#include <cstddef>\n#include <string_view>\n"
        "#include <cx/core.hpp>\n#include <cx/core/text.hpp>\n\n"
        "cx::Result<cx::TextView, cx::TextError> mod_check_and_tail(std::string_view sv);\n\n"
        "cx::Result<cx::TextView, cx::TextError> hdr_check_text(std::string_view sv) {\n"
        "    return cx::TextView::check(sv);\n"
        "}\n\n"
        "cx::Result<cx::TextView, cx::TextError> hdr_slice_text(cx::TextView tv, std::size_t off, std::size_t cnt) {\n"
        "    return tv.slice_bytes(off, cnt);\n"
        "}\n\n"
        "std::size_t hdr_count_nul_bytes(cx::Bytes b) {\n"
        "    std::size_t n = 0;\n"
        "    for (std::byte v : b) {\n"
        "        if (v == std::byte{0x00}) ++n;\n"
        "    }\n"
        "    return n;\n"
        "}\n\n"
        "int run_hdr_side() {\n"
        "    auto tail = mod_check_and_tail(\"\\xE6\\x9D\\xB1\\xE4\\xBA\\xAC\");\n"
        "    if (!tail || !tail->empty() || tail->code_points() != 0) return 201;\n"
        "    auto bad = mod_check_and_tail(\"x\\xF4\\x90\\x80\\x80\");\n"
        "    if (bad || bad.error() != cx::TextError::invalid_utf8(1, cx::TextOperation::text_check))\n"
        "        return 202;\n"
        "    return 0;\n"
        "}\n",
        encoding="utf-8",
        newline="\n",
    )

    main_unit = mix_dir / "main.cpp"
    main_unit.write_text(
        "// SPDX-License-Identifier: Apache-2.0\n"
        "#include <iostream>\n"
        "import cx.core;\n\n"
        "int run_mod_side();\n"
        "int run_hdr_side();\n\n"
        "int main() {\n"
        "    if (int rc = run_mod_side(); rc != 0) return rc;\n"
        "    if (int rc = run_hdr_side(); rc != 0) return rc;\n"
        "    std::cout << \"PASS mixed-tu-text-interop\\n\";\n"
        "    return 0;\n"
        "}\n",
        encoding="utf-8",
        newline="\n",
    )

    ordering_cases = [
        (
            "include_text_before_import",
            True,
            "#include <cx/core/text.hpp>\nimport cx.core;\n"
            "int f() { auto tv = cx::TextView::check(\"ok\"); return tv ? static_cast<int>(tv->code_points()) : -1; }\n",
        ),
        (
            "include_core_before_import",
            True,
            "#include <cx/core.hpp>\nimport cx.core;\n"
            "int f() { auto tv = cx::TextView::check(\"ok\"); return tv ? static_cast<int>(tv->code_points()) : -1; }\n",
        ),
        (
            "import_before_include_text",
            None,
            "import cx.core;\n#include <cx/core/text.hpp>\n"
            "int f() { auto tv = cx::TextView::check(\"ok\"); return tv ? static_cast<int>(tv->code_points()) : -1; }\n",
        ),
    ]

    exe_suffix = ".exe" if os.name == "nt" else ""
    out: dict[str, object] = {}

    for pname, flags in [
        ("cpp23_strict", [*CPP23_MOD_FLAGS, "-fcx-safety=strict", *WARNING_FLAGS]),
        ("cpp26_strict", [*CPP26_MOD_FLAGS, "-fcx-safety=strict", *WARNING_FLAGS]),
        ("cpp29_six_flag_strict", [*CPP29_SIX_FLAGS, "-fcx-safety=strict", *WARNING_FLAGS]),
    ]:
        pdir = mix_dir / pname
        pdir.mkdir(parents=True)

        r_mod = rec.run(
            f"mix:{pname}:cx.core",
            [str(cxc), *flags, "-I", str(pkg_src), "-c", str(pkg_src / "cx.core.cppm"), "-o", str(pdir / "cx.core.o")],
            cwd=pdir,
            env=env,
        )
        if r_mod.returncode != 0:
            raise RuntimeError(f"[mix {pname}] cx.core.cppm failed:\n{r_mod.stderr}")

        r_m = rec.run(
            f"mix:{pname}:mod_text",
            [str(cxc), *flags, "-c", str(mod_unit), "-o", str(pdir / "mod_text.o")],
            cwd=pdir,
            env=env,
        )
        if r_m.returncode != 0:
            raise RuntimeError(f"[mix {pname}] mod_text.cpp failed:\n{r_m.stderr}")

        r_h_pkg = rec.run(
            f"mix:{pname}:hdr_text_pkg",
            [str(cxc), *flags, "-I", str(pkg_src), "-c", str(hdr_unit), "-o", str(pdir / "hdr_text_pkg.o")],
            cwd=pdir,
            env=env,
        )
        if r_h_pkg.returncode != 0:
            raise RuntimeError(f"[mix {pname}] hdr_text.cpp (pkg) failed:\n{r_h_pkg.stderr}")

        r_h_sup = rec.run(
            f"mix:{pname}:hdr_text_support",
            [str(cxc), *flags, "-I", str(support_dir), "-c", str(hdr_unit), "-o", str(pdir / "hdr_text_sup.o")],
            cwd=pdir,
            env=env,
        )
        if r_h_sup.returncode != 0:
            raise RuntimeError(f"[mix {pname}] hdr_text.cpp (support) failed:\n{r_h_sup.stderr}")

        r_main = rec.run(
            f"mix:{pname}:main",
            [str(cxc), *flags, "-c", str(main_unit), "-o", str(pdir / "main.o")],
            cwd=pdir,
            env=env,
        )
        if r_main.returncode != 0:
            raise RuntimeError(f"[mix {pname}] main.cpp failed:\n{r_main.stderr}")

        for tag, hobj in [("pkg_headers", pdir / "hdr_text_pkg.o"), ("support_headers", pdir / "hdr_text_sup.o")]:
            exe = pdir / f"mix_{tag}{exe_suffix}"
            rl = rec.run(
                f"mix:{pname}:link:{tag}",
                [str(cxc), *flags, str(pdir / "cx.core.o"), str(pdir / "mod_text.o"), str(hobj), str(pdir / "main.o"), "-o", str(exe)],
                cwd=pdir,
                env=env,
            )
            if rl.returncode != 0:
                raise RuntimeError(f"[mix {pname} {tag}] link failed:\n{rl.stderr}")
            rr = rec.run(f"mix:{pname}:run:{tag}", [str(exe)], cwd=pdir, env=env)
            if rr.returncode != 0 or "PASS mixed-tu-text-interop" not in rr.stdout:
                raise RuntimeError(f"[mix {pname} {tag}] run failed: rc={rr.returncode} out={rr.stdout!r} err={rr.stderr!r}")

        mod_neg_pass = []
        for cname, src in MODULE_COMPILE_NEGATIVES:
            nf = pdir / f"{cname}.cpp"
            nf.write_text(src, encoding="utf-8", newline="\n")
            pn = rec.run(
                f"neg-mod:{pname}:{cname}",
                [str(cxc), *flags, "-fsyntax-only", str(nf)],
                cwd=pdir,
                env=env,
                timeout=60,
            )
            if pn.returncode == 0:
                raise RuntimeError(f"module compile-negative [{pname}/{cname}] unexpectedly compiled!")
            mod_neg_pass.append({"case": cname, "rejected": True})

        ord_report = []
        for oname, must_pass, src in ordering_cases:
            of = pdir / f"{oname}.cpp"
            of.write_text(src, encoding="utf-8", newline="\n")
            po = rec.run(
                f"order:{pname}:{oname}",
                [str(cxc), *flags, "-I", str(pkg_src), "-fsyntax-only", str(of)],
                cwd=pdir,
                env=env,
                timeout=60,
            )
            if must_pass is True and po.returncode != 0:
                raise RuntimeError(f"ordering [{pname}/{oname}] failed:\n{po.stderr}")
            ord_report.append(
                {
                    "case": oname,
                    "expectedPass": must_pass,
                    "compiled": po.returncode == 0,
                    "stderrExcerpt": (po.stderr.splitlines()[0] if po.stderr.splitlines() else ""),
                }
            )

        out[pname] = {
            "mixedLinkPkgHeadersOk": True,
            "mixedLinkSupportHeadersOk": True,
            "moduleCompileNegatives": mod_neg_pass,
            "sameTuOrdering": ord_report,
        }
        print(
            f"PASS mixed-TU + {len(mod_neg_pass)} module negatives + ordering [{pname}]",
            flush=True,
        )

    return out


def check_010_compat_and_live_index_add(
    rec: CallRecorder,
    cx: Path,
    cxc: Path,
    index_dir: Path,
    expected_020_sha: str,
    work: Path,
    validator,
) -> dict[str, object]:
    """Prove exact 0.1.0 lock & bytes remain valid after registering 0.2.0 via real `cx index add`."""
    schema_checked = 0

    def call_cx(
        label: str,
        cwd: Path,
        env: dict[str, str],
        *argv: str,
        expected_status: int = 0,
        allow_index_edit_schema_gap: bool = False,
    ) -> tuple[dict[str, object], bool]:
        nonlocal schema_checked
        p = rec.run(label, [str(cx), "--json", *argv], cwd=cwd, env=env, timeout=300)
        if p.returncode != expected_status:
            raise RuntimeError(
                f"cx {' '.join(argv)} returned {p.returncode}, expected {expected_status}\n"
                f"stdout:\n{p.stdout[-1500:]}\nstderr:\n{p.stderr[-1000:]}"
            )
        obj = json.loads(p.stdout)
        validated = False
        if validator is not None:
            if allow_index_edit_schema_gap and obj.get("format") == "cx-index-edit/1":
                # Known unrelated automation schema gap: do NOT weaken schema; verify failure honestly.
                errs = list(validator.iter_errors(obj))
                assert errs, "expected automation schema to still lack cx-index-edit/1 branch"
            else:
                validator.validate(obj)
                schema_checked += 1
                validated = True
        return obj, validated

    # 1. Build a temporary 0.1.0-only registry snapshot (matching frozen 4be98d1).
    reg = work / "r01"
    if reg.exists():
        shutil.rmtree(reg)
    (reg / "sources").mkdir(parents=True)
    shutil.copytree(index_dir / "sources/cxcore", reg / "sources/cxcore")
    for other in ("aurora", "cx-model", "fmt"):
        src_other = index_dir / "sources" / other
        if src_other.exists():
            shutil.copytree(src_other, reg / "sources" / other)

    idx_doc = json.loads((index_dir / "index.json").read_bytes().decode("utf-8"))
    idx_doc["packages"]["cxcore"]["versions"] = [
        v for v in idx_doc["packages"]["cxcore"]["versions"] if v["version"] == "0.1.0"
    ]
    assert len(idx_doc["packages"]["cxcore"]["versions"]) == 1
    (reg / "index.json").write_text(
        json.dumps(idx_doc, indent=2, sort_keys=True) + "\n",
        encoding="utf-8",
        newline="\n",
    )

    # 2. Create 0.1.0 user project against 0.1.0-only registry and record exact cx.lock bytes.
    u01 = work / "u01"
    if u01.exists():
        shutil.rmtree(u01)
    (u01 / "src").mkdir(parents=True)
    (u01 / "cx.toml").write_text(
        '[package]\nname = "compat-010"\nversion = "0.1.0"\ncpp = 23\n\n[safety]\nmode = "strict"\n',
        encoding="utf-8",
        newline="\n",
    )
    (u01 / "src/main.cpp").write_text(
        "// SPDX-License-Identifier: Apache-2.0\n"
        "import std;\nimport cx.core;\n"
        "int main() {\n"
        "    auto b = cx::Bounded<int, 0, 10>::make(7);\n"
        "    if (!b) return 1;\n"
        "    auto s = cx::try_add(b->value(), 5);\n"
        "    if (!s || *s != 12) return 2;\n"
        "    std::cout << \"compat-010 ok sum=\" << *s << '\\n';\n"
        "    return 0;\n"
        "}\n",
        encoding="utf-8",
        newline="\n",
    )
    env_01 = restricted_env(work, cxc=cxc, cx_index=reg, cache_tag="u01")
    call_cx("compat010:add", u01, env_01, "add", "cxcore@0.1.0", "--index-dir", str(reg), "--offline")
    lock_010_bytes = (u01 / "cx.lock").read_bytes()
    lock_010_sha = hashlib.sha256(lock_010_bytes).hexdigest()
    lock_010 = json.loads(lock_010_bytes.decode("utf-8"))
    (req_010,) = lock_010["requests"].values()
    dep_010 = req_010["packages"]["cx-index:cxcore"]
    assert dep_010["registry"]["release"]["version"] == "0.1.0", dep_010
    assert dep_010["registry"]["release"]["source"]["project"] == "cxcore", dep_010
    assert dep_010["registry"]["release"]["source"]["sha256"] == PUBLISHED_010_SHA256, dep_010

    call_cx("compat010:check-before", u01, env_01, "check", "--locked", "--offline")
    call_cx("compat010:build-before", u01, env_01, "build", "--locked", "--offline")
    r_before, _ = call_cx("compat010:run-before", u01, env_01, "run", "--locked", "--offline")
    assert "compat-010 ok sum=12" in str(r_before.get("stdout", "")), r_before

    # 3. Register real 0.2.0 package into the same registry via official `cx index add`.
    shutil.copytree(index_dir / f"sources/{ACTIVE_PROJECT}", reg / f"sources/{ACTIVE_PROJECT}")
    env_idx_add = restricted_env(work, cxc=cxc, cache_tag="idxadd")
    idx_add_resp, idx_add_schema_ok = call_cx(
        "compat010:live-index-add-020",
        reg / f"sources/{ACTIVE_PROJECT}",
        env_idx_add,
        "registry", "index",
        "add",
        "--index-dir",
        str(reg),
        "--owner",
        "cx",
        "--project",
        ACTIVE_PROJECT,
        allow_index_edit_schema_gap=True,
    )
    assert idx_add_resp.get("format") == "cx-index-edit/1", idx_add_resp
    assert idx_add_resp.get("added") == ["cxcore@0.2.0"], idx_add_resp
    assert idx_add_resp.get("changed") is True, idx_add_resp

    # Verify the upgraded dual-version registry passes `cx index check` and preserves 0.1.0 + adds 0.2.0.
    reg_check, _ = call_cx("compat010:index-check-after", reg, env_idx_add, "registry", "index", "check", "--index-dir", str(reg))
    assert reg_check.get("status") == "passed", reg_check
    upgraded_doc = json.loads((reg / "index.json").read_bytes().decode("utf-8"))
    upgraded_vers = {v["version"]: v for v in upgraded_doc["packages"]["cxcore"]["versions"]}
    assert upgraded_vers["0.1.0"]["source"]["sha256"] == PUBLISHED_010_SHA256
    assert upgraded_vers["0.1.0"]["source"]["project"] == "cxcore"
    assert upgraded_vers["0.2.0"]["source"]["sha256"] == expected_020_sha
    assert upgraded_vers["0.2.0"]["source"]["project"] == ACTIVE_PROJECT

    # 4. Cold replay of the EXACT old 0.1.0 lock (no .cx/, fresh private cache) against the dual-version registry!
    u01c = work / "u01c"
    if u01c.exists():
        shutil.rmtree(u01c)
    shutil.copytree(u01 / "src", u01c / "src")
    shutil.copyfile(u01 / "cx.toml", u01c / "cx.toml")
    shutil.copyfile(u01 / "cx.lock", u01c / "cx.lock")
    env_01c = restricted_env(work, cxc=cxc, cx_index=reg, cache_tag="u01c")
    call_cx("compat010:cold-check", u01c, env_01c, "check", "--locked", "--offline")
    call_cx("compat010:cold-build", u01c, env_01c, "build", "--locked", "--offline")
    r_cold, _ = call_cx("compat010:cold-run", u01c, env_01c, "run", "--locked", "--offline")
    assert "compat-010 ok sum=12" in str(r_cold.get("stdout", "")), r_cold
    assert (u01c / "cx.lock").read_bytes() == lock_010_bytes, "0.1.0 cx.lock bytes changed on cold replay!"

    # 5. Negative check: a 0.1.0 consumer must NOT see cx::TextView.
    u01neg = work / "u01n"
    if u01neg.exists():
        shutil.rmtree(u01neg)
    (u01neg / "src").mkdir(parents=True)
    shutil.copyfile(u01 / "cx.toml", u01neg / "cx.toml")
    shutil.copyfile(u01 / "cx.lock", u01neg / "cx.lock")
    (u01neg / "src/main.cpp").write_text(
        "import cx.core;\nint main() { auto tv = cx::TextView::check(\"hi\"); return tv ? 0 : 1; }\n",
        encoding="utf-8",
        newline="\n",
    )
    neg_resp, _ = call_cx(
        "compat010:reject-textview-on-010",
        u01neg,
        env_01c,
        "check",
        "--locked",
        "--offline",
        expected_status=1,
    )
    assert neg_resp.get("ok") is False, neg_resp
    print(
        f"PASS 0.1.0 compatibility & live index add: exact lock sha256={lock_010_sha[:12]}... "
        f"replayed cold against dual-version index; 0.1.0 rejects TextView",
        flush=True,
    )
    return {
        "lock010Sha256": lock_010_sha,
        "lock010Unchanged": True,
        "coldLockedRunStdout": str(r_cold.get("stdout", "")).strip(),
        "liveIndexAddResponse": idx_add_resp,
        "liveIndexAddSchemaGapRecorded": not idx_add_schema_ok,
        "upgradedIndexCheck": reg_check,
        "textViewRejectedOn010": True,
        "schemaValidatedCalls": schema_checked,
    }


def check_cx_offline_text_projects(
    rec: CallRecorder,
    cx: Path,
    cxc: Path,
    index_dir: Path,
    expected_cxcore_sha: str,
    work: Path,
    validator,
) -> dict[str, object]:
    schema_checked = 0

    def call_cx(
        label: str,
        cwd: Path,
        env: dict[str, str],
        *argv: str,
        expected_status: int = 0,
    ) -> dict[str, object]:
        nonlocal schema_checked
        p = rec.run(label, [str(cx), "--json", *argv], cwd=cwd, env=env, timeout=300)
        if p.returncode != expected_status:
            raise RuntimeError(
                f"cx {' '.join(argv)} returned {p.returncode}, expected {expected_status}\n"
                f"stdout:\n{p.stdout[-1500:]}\nstderr:\n{p.stderr[-1000:]}"
            )
        obj = json.loads(p.stdout)
        if validator is not None:
            validator.validate(obj)
            schema_checked += 1
        return obj

    env_main = restricted_env(work, cxc=cxc, cx_index=index_dir, cache_tag="cx")

    idx_check = call_cx("cx:index-check", ROOT, env_main, "registry", "index", "check", "--index-dir", str(index_dir))
    assert idx_check.get("status") == "passed" and idx_check.get("packages", 0) >= 5, idx_check
    assert idx_check.get("releases", 0) >= 6, idx_check

    app_main = (
        "// SPDX-License-Identifier: Apache-2.0\n"
        "import std;\n"
        "import cx.core;\n\n"
        "int main() {\n"
        "    const std::string sample(\"hi\\0Caf\\xC3\\xA9\\xE4\\xB8\\xAD\\xF0\\x9F\\x98\\x80\", 15);\n"
        "    auto tv = cx::TextView::check(sample);\n"
        "    if (!tv) return 1;\n"
        "    auto word = tv->slice_bytes(3, 5);\n"
        "    if (!word) return 2;\n"
        "    auto split = tv->slice_bytes(7, 2);\n"
        "    if (split || split.error().code() != \"cx.text.invalid_boundary\" ||\n"
        "        split.error().byte_offset() != 7)\n"
        "        return 3;\n"
        "    auto bad = cx::TextView::check(\"ok\\xED\\xA0\\x80\");\n"
        "    if (bad || bad.error().code() != \"cx.text.invalid_utf8\" ||\n"
        "        bad.error().byte_offset() != 2)\n"
        "        return 4;\n"
        "    std::array<std::byte, 3> raw{std::byte{0x00}, std::byte{0x7F}, std::byte{0x00}};\n"
        "    cx::Bytes bv(raw);\n"
        "    auto bsub = cx::slice(bv, 0, 2);\n"
        "    if (!bsub || bsub->size() != 2 || (*bsub)[0] != std::byte{0x00}) return 5;\n"
        "    std::cout << \"core-text ok bytes=\" << tv->byte_size()\n"
        "              << \" cps=\" << tv->code_points()\n"
        "              << \" word_cps=\" << word->code_points()\n"
        "              << \" err=\" << bad.error().code()\n"
        "              << \"@\" << bad.error().byte_offset() << '\\n';\n"
        "    return 0;\n"
        "}\n"
    )
    app_test = (
        "// SPDX-License-Identifier: Apache-2.0\n"
        "import cx.core;\n\n"
        "int main() {\n"
        "    auto tv = cx::TextView::check(\"\\xCE\\xB1\\xCE\\xB2\\xCE\\xB3\");\n"
        "    if (!tv || tv->byte_size() != 6 || tv->code_points() != 3) return 1;\n"
        "    auto tail = tv->slice_bytes(6, 0);\n"
        "    if (!tail || !tail->empty()) return 2;\n"
        "    auto bad_split = tv->slice_bytes(1, 0);\n"
        "    if (bad_split || bad_split.error().kind() != cx::TextErrorCode::invalid_boundary ||\n"
        "        bad_split.error().byte_offset() != 1)\n"
        "        return 3;\n"
        "    return 0;\n"
        "}\n"
    )
    expected_stdout = "core-text ok bytes=15 cps=9 word_cps=4 err=cx.text.invalid_utf8@2"

    def build_project(
        tag: str,
        toml_text: str,
        cache_tag: str,
        add_spec: str,
        *,
        test_release: bool = False,
        test_portable: bool = False,
    ) -> dict[str, object]:
        pdir = work / tag
        if pdir.exists():
            shutil.rmtree(pdir)
        (pdir / "src").mkdir(parents=True)
        (pdir / "tests").mkdir(parents=True)
        (pdir / "cx.toml").write_text(toml_text, encoding="utf-8", newline="\n")
        (pdir / "src/main.cpp").write_text(app_main, encoding="utf-8", newline="\n")
        (pdir / "tests/text_check.cpp").write_text(app_test, encoding="utf-8", newline="\n")
        penv = restricted_env(work, cxc=cxc, cx_index=index_dir, cache_tag=cache_tag)

        call_cx(f"cx:{tag}:add", pdir, penv, "add", add_spec, "--index-dir", str(index_dir), "--offline")
        call_cx(f"cx:{tag}:lock-dev", pdir, penv, "lock", "--dev", "--offline", "--index-dir", str(index_dir))
        lock_bytes = (pdir / "cx.lock").read_bytes()
        lock_doc = json.loads(lock_bytes.decode("utf-8"))
        for req in lock_doc["requests"].values():
            dep = req["packages"]["cx-index:cxcore"]
            assert dep["config"]["name"] == "cxcore", dep
            assert dep["registry"]["release"]["version"] == ACTIVE_VERSION, dep
            assert dep["registry"]["release"]["source"]["project"] == ACTIVE_PROJECT, dep
            assert dep["registry"]["release"]["source"]["path"] == ".", dep
            assert dep["registry"]["release"]["source"]["sha256"] == expected_cxcore_sha, dep

        call_cx(f"cx:{tag}:check", pdir, penv, "check", "--locked", "--offline")
        call_cx(f"cx:{tag}:build", pdir, penv, "build", "--locked", "--offline")
        r_run = call_cx(f"cx:{tag}:run", pdir, penv, "run", "--locked", "--offline")
        if expected_stdout not in str(r_run.get("stdout", "")):
            raise RuntimeError(f"[{tag}] unexpected stdout: {r_run.get('stdout')!r}")
        r_test = call_cx(f"cx:{tag}:test", pdir, penv, "test", "--locked", "--offline")
        assert r_test.get("failed") == 0 and r_test.get("passed") == 1, r_test
        r_safety = call_cx(f"cx:{tag}:safety", pdir, penv, "inspect", "safety", "report", "--locked", "--offline")
        assert (
            r_safety.get("ok")
            and r_safety.get("complete")
            and r_safety.get("unsafeBlocks") == 0
            and r_safety.get("unsafeFunctions") == 0
            and r_safety.get("diagnostics") == []
        ), r_safety
        if test_release:
            call_cx(f"cx:{tag}:release", pdir, penv, "build", "--release", "--locked", "--offline")
        assert (pdir / "cx.lock").read_bytes() == lock_bytes

        portable_info = None
        if test_portable:
            pp = rec.run(
                f"cx:{tag}:portable",
                [str(cx), "--json", "check", "--portable", "--locked", "--offline"],
                cwd=pdir,
                env=penv,
                timeout=300,
            )
            pj = json.loads(pp.stdout)
            if validator is not None:
                validator.validate(pj)
                nonlocal schema_checked
                schema_checked += 1
            pcodes = sorted({d.get("code") for d in pj.get("diagnostics", []) if d.get("code")})
            portable_info = {"exitCode": pp.returncode, "ok": pj.get("ok"), "diagnosticCodes": pcodes}
            print(f"INFO cx portable [{tag}]: rc={pp.returncode} codes={pcodes}", flush=True)

        print(f"PASS cx offline 0.2.0 project [{tag}] (add {add_spec})", flush=True)
        return {
            "addSpec": add_spec,
            "stdout": str(r_run.get("stdout", "")).strip(),
            "testsPassed": r_test.get("passed"),
            "safety": {
                "complete": r_safety.get("complete"),
                "unsafeBlocks": r_safety.get("unsafeBlocks"),
                "unsafeFunctions": r_safety.get("unsafeFunctions"),
                "functions": r_safety.get("functions"),
            },
            "portable": portable_info,
        }

    p23 = build_project(
        "p23",
        '[package]\nname = "core-text-cpp23"\nversion = "0.1.0"\ncpp = 23\n\n[safety]\nmode = "strict"\n',
        "p23",
        f"cxcore@{ACTIVE_VERSION}",
        test_release=True,
        test_portable=True,
    )
    p26 = build_project(
        "p26",
        '[package]\nname = "core-text-cpp26"\nversion = "0.1.0"\ncpp = 26\n\n[safety]\nmode = "strict"\n',
        "p26",
        f"cxcore@{ACTIVE_VERSION}",
    )
    p29 = build_project(
        "p29",
        '[package]\nname = "core-text-cpp29"\nversion = "0.1.0"\ncpp = 29\n\n'
        '[toolchain]\ncompiler = "cxc"\nchannel = "preview"\n\n'
        '[requires]\nreflection = true\ncontracts = true\n'
        'proposals = ["P2688R7", "P2841R7", "P2996R13", "P3097R3"]\n\n'
        '[safety]\nmode = "strict"\n',
        "p29",
        "cxcore",  # Unpinned resolves latest -> 0.2.0 (cxcore-0-2-0)
    )

    # True offline bundle replay (short paths for Windows MAX_PATH safety).
    snap = work / "sn"
    if snap.exists():
        shutil.rmtree(snap)
    shutil.copytree(index_dir, snap)

    ro = work / "ro"
    if ro.exists():
        shutil.rmtree(ro)
    (ro / "src").mkdir(parents=True)
    (ro / "tests").mkdir(parents=True)
    (ro / "cx.toml").write_text(
        '[package]\nname = "core-text-replay"\nversion = "0.1.0"\ncpp = 23\n\n[safety]\nmode = "strict"\n',
        encoding="utf-8",
        newline="\n",
    )
    (ro / "src/main.cpp").write_text(app_main, encoding="utf-8", newline="\n")
    (ro / "tests/text_check.cpp").write_text(app_test, encoding="utf-8", newline="\n")
    env_ro = restricted_env(work, cxc=cxc, cx_index=snap, cache_tag="ro")
    call_cx("cx:replay:add", ro, env_ro, "add", f"cxcore@{ACTIVE_VERSION}", "--index-dir", str(snap), "--offline")
    call_cx("cx:replay:lock", ro, env_ro, "lock", "--dev", "--offline", "--index-dir", str(snap))
    bundle = work / "b"
    if bundle.exists():
        shutil.rmtree(bundle)
    call_cx("cx:replay:fetch-out", ro, env_ro, "pkg", "fetch", "--all-locked", "--offline", "--out", str(bundle))
    shutil.rmtree(snap)

    rd = work / "rd"
    if rd.exists():
        shutil.rmtree(rd)
    shutil.copytree(ro / "src", rd / "src")
    shutil.copytree(ro / "tests", rd / "tests")
    shutil.copyfile(ro / "cx.toml", rd / "cx.toml")
    shutil.copyfile(ro / "cx.lock", rd / "cx.lock")
    lock_before = (rd / "cx.lock").read_bytes()
    env_rd = restricted_env(work, cxc=cxc, cache_tag="rd")
    call_cx("cx:replay:fetch-from", rd, env_rd, "pkg", "fetch", "--all-locked", "--offline", "--from", str(bundle))
    call_cx("cx:replay:check", rd, env_rd, "check", "--locked", "--offline")
    call_cx("cx:replay:build", rd, env_rd, "build", "--locked", "--offline")
    r_rep = call_cx("cx:replay:run", rd, env_rd, "run", "--locked", "--offline")
    assert expected_stdout in str(r_rep.get("stdout", "")), r_rep
    t_rep = call_cx("cx:replay:test", rd, env_rd, "test", "--locked", "--offline")
    assert t_rep.get("failed") == 0 and t_rep.get("passed") == 1, t_rep
    assert (rd / "cx.lock").read_bytes() == lock_before
    print("PASS cx offline 0.2.0 bundle replay (snapshot deleted, fresh private cache)", flush=True)

    return {
        "indexCheck": idx_check,
        "cpp23": p23,
        "cpp26": p26,
        "cpp29SixFlag": p29,
        "offlineBundleReplay": {
            "snapshotDeleted": True,
            "stdout": str(r_rep.get("stdout", "")).strip(),
            "testsPassed": t_rep.get("passed"),
            "lockPreserved": True,
        },
        "schemaValidatedCalls": schema_checked,
    }


def check_portable_header_diagnosis(
    rec: CallRecorder,
    cxc: Path,
    work: Path,
    include_dir: Path,
) -> dict[str, object]:
    env = restricted_env(work, cache_tag="port")
    pdir = work / "port"
    pdir.mkdir(parents=True, exist_ok=True)
    src = pdir / "portable_text.cpp"
    src.write_text(
        "// SPDX-License-Identifier: Apache-2.0\n"
        "#include <cx/core/text.hpp>\n"
        "int main() {\n"
        "    auto tv = cx::TextView::check(\"hi\\xE4\\xB8\\xAD\");\n"
        "    if (!tv) return 1;\n"
        "    auto s = tv->slice_bytes(2, 3);\n"
        "    if (!s) return 2;\n"
        "    return static_cast<int>(s->code_points());\n"
        "}\n",
        encoding="utf-8",
        newline="\n",
    )
    p = rec.run(
        "portable:header-text",
        [str(cxc), "-std=c++23", "-fcx-portable", "-fsyntax-only", "-I", str(include_dir), str(src)],
        cwd=pdir,
        env=env,
        timeout=60,
    )
    codes = sorted(set(re.findall(r"\[CX\d+\]", p.stderr)))
    print(f"INFO direct cxc -fcx-portable on text.hpp: rc={p.returncode} codes={codes}", flush=True)
    return {
        "exitCode": p.returncode,
        "diagnosticCodes": codes,
        "stderrExcerpt": "\n".join(p.stderr.splitlines()[:12]),
    }


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cx", type=Path, required=True, help="Path to cx executable")
    parser.add_argument("--cxc", type=Path, required=True, help="Path to cxc executable")
    parser.add_argument("--gcc", type=Path, help="Optional g++ executable")
    parser.add_argument("--clang", type=Path, help="Optional clang++ executable")
    parser.add_argument("--index", type=Path, default=ROOT / "cx-index", help="Path to cx-index directory")
    parser.add_argument("--work", type=Path, default=ROOT / "build/tv2", help="Working/evidence directory")
    parser.add_argument("--schema", action="store_true", help="Validate CX JSON against automation schema")
    parser.add_argument(
        "--skip-runtime-matrix",
        action="store_true",
        help="Skip repeating the 8x 36.8M-check runtime sweep after verifying canonical C++ pins match build/tv",
    )
    parser.add_argument("--json-out", type=Path, help="Write structured JSON report (default: <work>/summary.json)")
    args = parser.parse_args()

    cx = args.cx.resolve(strict=True)
    cxc = args.cxc.resolve(strict=True)
    index_dir = args.index.resolve(strict=True)
    pkg_src = (index_dir / f"sources/{ACTIVE_PROJECT}/src").resolve(strict=True)
    support_dir = (ROOT / "support").resolve(strict=True)
    gcc = args.gcc.resolve(strict=True) if args.gcc is not None else None
    clang = args.clang.resolve(strict=True) if args.clang is not None else None

    work = args.work.resolve()
    work.mkdir(parents=True, exist_ok=True)
    json_out = args.json_out.resolve() if args.json_out is not None else (work / "summary.json")
    rec = CallRecorder(work / "calls.jsonl")

    validator = None
    if args.schema:
        from jsonschema import Draft202012Validator

        schema = json.loads((ROOT / "schema/automation.schema.json").read_bytes())
        validator = Draft202012Validator(schema)

    base_env = restricted_env(work, cxc=cxc, cache_tag="info")
    toolchains: dict[str, object] = {
        "python": {
            "path": str(Path(sys.executable).resolve()),
            "sha256": sha256_file(Path(sys.executable).resolve()),
            "version": sys.version.splitlines()[0],
        },
        "cx": tool_info(rec, cx, base_env, "cx"),
        "cxc": tool_info(rec, cxc, base_env, "cxc"),
        "gcc": {"status": "not_provided"},
        "clang": {"status": "not_provided"},
    }
    prov_path = ROOT / ".agent-tools/provisioned-tools.json"
    if prov_path.is_file():
        toolchains["provisionedToolsManifest"] = json.loads(prov_path.read_bytes().decode("utf-8"))

    pins = collect_source_pins(index_dir)
    (work / "pins.json").write_text(
        json.dumps({"toolchains": toolchains, "sources": pins}, indent=2) + "\n",
        encoding="utf-8",
        newline="\n",
    )

    sync_report = check_sync_multi_version(rec, work, index_dir)

    header_results: list[dict[str, object]] = []
    if args.skip_runtime_matrix:
        # Verify canonical C++ pins match build/tv AND compile+run standalone <cx/core/text.hpp>
        # against the new active cxcore-0-2-0/src package root.
        header_results.extend(
            check_header_matrix(
                rec,
                cxc,
                "cxc",
                restricted_env(work, cache_tag="hc-p"),
                work,
                pkg_src,
                "pkg-0.2.0",
                [
                    ("cpp23_strict", [*CPP23_FLAGS, "-fcx-safety=strict"]),
                    ("cpp26_strict", [*CPP26_FLAGS, "-fcx-safety=strict"]),
                    ("cpp29_six_flag_strict", [*CPP29_SIX_FLAGS, "-fcx-safety=strict"]),
                ],
                skip_runtime_matrix=True,
            )
        )
    else:
        cxc_profiles = [
            ("cpp23_ordinary", CPP23_FLAGS),
            ("cpp23_strict", [*CPP23_FLAGS, "-fcx-safety=strict"]),
            ("cpp26_ordinary", CPP26_FLAGS),
            ("cpp26_strict", [*CPP26_FLAGS, "-fcx-safety=strict"]),
            ("cpp29_six_flag_ordinary", CPP29_SIX_FLAGS),
            ("cpp29_six_flag_strict", [*CPP29_SIX_FLAGS, "-fcx-safety=strict"]),
        ]
        header_results.extend(
            check_header_matrix(
                rec, cxc, "cxc", restricted_env(work, cache_tag="hc-s"), work, support_dir, "support", cxc_profiles
            )
        )
        header_results.extend(
            check_header_matrix(
                rec,
                cxc,
                "cxc",
                restricted_env(work, cache_tag="hc-p"),
                work,
                pkg_src,
                "pkg-0.2.0",
                [
                    ("cpp23_strict", [*CPP23_FLAGS, "-fcx-safety=strict"]),
                    ("cpp29_six_flag_strict", [*CPP29_SIX_FLAGS, "-fcx-safety=strict"]),
                ],
            )
        )

    if gcc is not None:
        gcc_env = restricted_env(work, extra_bins=[gcc.parent], cache_tag="hg")
        toolchains["gcc"] = tool_info(rec, gcc, gcc_env, "gcc")
        header_results.extend(
            check_header_matrix(
                rec, gcc, "gcc", gcc_env, work, pkg_src, "pkg-0.2.0", [("cpp23", CPP23_FLAGS)]
            )
        )
    if clang is not None:
        clang_env = restricted_env(work, extra_bins=[clang.parent], cache_tag="hl")
        toolchains["clang"] = tool_info(rec, clang, clang_env, "clang")
        header_results.extend(
            check_header_matrix(
                rec, clang, "clang", clang_env, work, pkg_src, "pkg-0.2.0", [("cpp23", CPP23_FLAGS)]
            )
        )

    neg_report: dict[str, object]
    if args.skip_runtime_matrix:
        neg_report = {"status": "cited_from_build_tv_identical_cxx_pins", "priorHeaderNegatives": 81, "priorStrictBorrowNegatives": 5}
    else:
        neg_report = check_compile_negatives(rec, cxc, work, support_dir)

    imponly_report = check_include_free_module_consumer(rec, cxc, work, pkg_src)
    mixed_report = check_mixed_tu_and_ordering(rec, cxc, work, pkg_src, support_dir)
    compat010_report = check_010_compat_and_live_index_add(
        rec, cx, cxc, index_dir, str(sync_report["activeSourceSha256"]), work, validator
    )
    offline_report = check_cx_offline_text_projects(
        rec, cx, cxc, index_dir, str(sync_report["activeSourceSha256"]), work, validator
    )
    portable_header = check_portable_header_diagnosis(rec, cxc, work, pkg_src)

    total_schema_calls = int(compat010_report["schemaValidatedCalls"]) + int(
        offline_report["schemaValidatedCalls"]
    )
    summary = {
        "format": "cx-core-text-test/2",
        "system": os.name,
        "skipRuntimeMatrix": args.skip_runtime_matrix,
        "totalSubprocessCalls": rec.count,
        "totalSchemaValidatedCxCalls": total_schema_calls,
        "callsLog": str(work / "calls.jsonl"),
        "pinsFile": str(work / "pins.json"),
        "toolchains": toolchains,
        "sourcePins": pins,
        "preservedValidatedCxxPins": VALIDATED_CXX_PINS,
        "syncAndMultiVersion": sync_report,
        "headerMatrix": header_results,
        "compileNegatives": neg_report,
        "includeFreeModuleConsumer": imponly_report,
        "mixedTuAndOrdering": mixed_report,
        "compat010AndLiveIndexAdd": compat010_report,
        "cxOffline020Workflows": offline_report,
        "portableDiagnosis": {
            "directHeader": portable_header,
            "viaModuleProject": offline_report["cpp23"]["portable"],
        },
    }
    json_out.parent.mkdir(parents=True, exist_ok=True)
    json_out.write_text(json.dumps(summary, indent=2) + "\n", encoding="utf-8", newline="\n")
    print(
        f"ALL PASS: core_text v2 suite verified ({rec.count} subprocess calls, "
        f"{total_schema_calls} schema-validated cx calls, summary={json_out})",
        flush=True,
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
