#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Maintainer verification suite for the native indexed cxcore package and cx.core module.

Exercises:
1. Authoritative header sync and drift rejection (tools/sync_cxcore.py) plus cx-index/1
   validation and preservation of existing cx-model/fmt index records.
2. Standalone C++23 header package consumption (-I cx-index/sources/cxcore/src) for
   cx/core.hpp, cx/core/bounded.hpp, cx/core/result.hpp, and unchanged cx/safety.hpp.
3. Real mixed translation-unit linking (module consumer importing cx.core + header consumer
   including <cx/core.hpp> / <cx/core/bounded.hpp>) under CXC Strict in both C++23 and the
   six-flag C++29 profile, plus module-path compile-negative checks and same-TU
   include-before-import / import-before-include diagnostics.
4. Real offline CX user-project workflows with private caches and restricted PATH:
   cx add --index-dir, cx.lock verification, cold check/build/run/test/safety report/release,
   six-flag C++29 consumer recompilation, exported-bundle offline replay after snapshot
   removal, Strict negative checks via import cx.core, and transparent Portable diagnosis.
"""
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

CPP23_MODULE_FLAGS = ["-std=c++23", "-fmodules"]
CPP29_SIX_FLAGS = [
    "-std=c++29",
    "-fmodules",
    "-freflection",
    "-fcontracts",
    "-fcontract-evaluation-semantic=enforce",
    "-fpattern-matching",
]

EXPECTED_PRESERVED_DIGESTS = {
    "cx-model@0.1.0": "8bf8fea0ed442b92c166406bcff388cefa1fe1b863c2d4327ec6f8fc5022779a",
    "fmt@12.2.1": "60c675d1c21c60749be967d0fa35b52cd64144f5ec67ef2dabed571bea86903d",
}


def sha256_file(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def restricted_env(
    work: Path,
    *,
    extra_bins: list[Path] | None = None,
    cxc: Path | None = None,
    cache_tag: str = "default",
) -> dict[str, str]:
    tmp_dir = work / f"tmp-{cache_tag}"
    sdk_dir = work / f"sdk-{cache_tag}"
    tgt_dir = work / f"targets-{cache_tag}"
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
    return env


def run(
    cmd: list[str],
    *,
    cwd: Path,
    env: dict[str, str],
    timeout: int = 240,
) -> subprocess.CompletedProcess[str]:
    return subprocess.run(cmd, cwd=cwd, env=env, capture_output=True, text=True, timeout=timeout)


def tool_info(exe: Path, env: dict[str, str]) -> dict[str, str]:
    res = run([str(exe), "--version"], cwd=ROOT, env=env, timeout=30)
    if res.returncode != 0:
        raise RuntimeError(f"failed to query version for {exe}: {res.stderr}")
    first = res.stdout.splitlines()[0].strip() if res.stdout.strip() else ""
    return {"path": str(exe), "sha256": sha256_file(exe), "version": first}


def check_sync_and_drift(work: Path, index_dir: Path) -> dict[str, object]:
    py = sys.executable
    env = restricted_env(work, cache_tag="sync")
    sync_script = ROOT / "tools/sync_cxcore.py"

    # 1. Real repository check must pass.
    res = run([py, "-I", str(sync_script), "--json"], cwd=ROOT, env=env, timeout=60)
    if res.returncode != 0:
        raise RuntimeError(f"sync_cxcore.py failed on repo:\n{res.stdout}\n{res.stderr}")
    sync_report = json.loads(res.stdout)
    assert sync_report["status"] == "ok", sync_report
    cxcore_sha = sync_report["sourceSha256"]
    active_pkg_rel = sync_report["active"]["packageDir"]
    active_ver = sync_report["active"]["version"]
    active_published = sync_report.get("activePublished", False)
    pub_010_sha = sync_report["published"]["0.1.0"]["sourceSha256"]

    # 2. Verify preserved cx-model@0.1.0 / fmt@12.2.1 digests in cx-index/index.json.
    index_doc = json.loads((index_dir / "index.json").read_bytes().decode("utf-8"))
    for pkg_spec, expected_sha in EXPECTED_PRESERVED_DIGESTS.items():
        pkg_name, pkg_ver = pkg_spec.split("@", 1)
        pkg_versions = {v["version"]: v for v in index_doc["packages"][pkg_name]["versions"]}
        if pkg_ver not in pkg_versions:
            raise RuntimeError(f"preserved record {pkg_spec} missing from cx-index/index.json")
        actual_sha = pkg_versions[pkg_ver]["source"]["sha256"]
        if actual_sha != expected_sha:
            raise RuntimeError(f"{pkg_spec} source sha256 changed: {actual_sha} != {expected_sha}")
    by_ver = {v["version"]: v for v in index_doc["packages"]["cxcore"]["versions"]}
    if by_ver["0.1.0"]["source"]["sha256"] != pub_010_sha:
        raise RuntimeError(f"historical 0.1.0 sha256 mismatch")
    actual_cxcore = by_ver[active_ver]["source"]["sha256"]
    if actual_cxcore != cxcore_sha:
        raise RuntimeError(f"index cxcore@{active_ver} sha256 mismatch: {actual_cxcore} != {cxcore_sha}")

    # 3. Drift, metadata mismatch, and preflight rejection tests on isolated owned copies.
    drift_cases: list[dict[str, object]] = []
    metadata_mismatch_cases: list[dict[str, object]] = []
    preflight_cases: list[dict[str, object]] = []

    def make_sandbox_copy(tag: str) -> Path:
        copy_root = work / f"drift-{tag}"
        if copy_root.exists():
            shutil.rmtree(copy_root)
        shutil.copytree(ROOT / "support/cx", copy_root / "support/cx")
        package_dirs = {active_pkg_rel}
        package_dirs.update(p["packageDir"] for p in sync_report["published"].values())
        for package_dir in sorted(package_dirs):
            shutil.copytree(ROOT / package_dir, copy_root / package_dir)
        (copy_root / "cx-index/sources/cx-model").mkdir(parents=True, exist_ok=True)
        shutil.copyfile(
            ROOT / "cx-index/sources/cx-model/LICENSE",
            copy_root / "cx-index/sources/cx-model/LICENSE",
        )
        shutil.copyfile(index_dir / "index.json", copy_root / "cx-index/index.json")
        return copy_root

    def expect_drift(tag: str, mutate_fn) -> None:
        croot = make_sandbox_copy(tag)
        mutate_fn(croot)
        p = run([py, "-I", str(sync_script), "--root", str(croot)], cwd=croot, env=env, timeout=60)
        if p.returncode == 0:
            raise RuntimeError(f"drift case '{tag}' unexpectedly passed sync check!")
        drift_cases.append({"case": tag, "rejected": True, "stderr": p.stderr.strip()})

    def snapshot_key_bytes(croot: Path) -> dict[str, bytes]:
        paths = [
            "cx-index/index.json",
            "cx-index/sources/cxcore/cx.toml",
            "cx-index/sources/cxcore/LICENSE",
            "cx-index/sources/cxcore/src/cx.core.cppm",
            "cx-index/sources/cxcore/src/cx/core/bounded.hpp",
            f"{active_pkg_rel}/cx.toml",
            f"{active_pkg_rel}/LICENSE",
            f"{active_pkg_rel}/src/cx.core.cppm",
            f"{active_pkg_rel}/src/cx/safety.hpp",
            f"{active_pkg_rel}/src/cx/core.hpp",
        ]
        return {
            rel: (croot / rel).read_bytes()
            for rel in paths
            if (croot / rel).is_file() and not (croot / rel).is_symlink()
        }

    def expect_metadata_mismatch(tag: str, mutate_fn) -> None:
        croot = make_sandbox_copy(tag)
        mutate_fn(croot)
        # Also pre-drift active LICENSE so --write would mutate it if preflight didn't abort first.
        (croot / f"{active_pkg_rel}/LICENSE").write_text("DRIFTED\n", encoding="utf-8")
        before = snapshot_key_bytes(croot)
        p_chk = run([py, "-I", str(sync_script), "--root", str(croot)], cwd=croot, env=env, timeout=60)
        if p_chk.returncode == 0:
            raise RuntimeError(f"metadata mismatch '{tag}' unexpectedly passed check mode!")
        p_wr = run(
            [py, "-I", str(sync_script), "--root", str(croot), "--write"],
            cwd=croot,
            env=env,
            timeout=60,
        )
        if p_wr.returncode == 0:
            raise RuntimeError(f"metadata mismatch '{tag}' unexpectedly passed --write mode!")
        after = snapshot_key_bytes(croot)
        if after != before:
            raise RuntimeError(f"metadata mismatch '{tag}' mutated files despite failed preflight!")
        metadata_mismatch_cases.append(
            {
                "case": tag,
                "checkRejected": True,
                "writeRejected": True,
                "bytesPreserved": True,
                "stderr": p_wr.stderr.strip(),
            }
        )

    expect_drift(
        "header_byte_drift",
        lambda r: (r / f"{active_pkg_rel}/src/cx/core/bounded.hpp").write_text(
            (r / f"{active_pkg_rel}/src/cx/core/bounded.hpp").read_text(encoding="utf-8")
            + "\n// drift\n",
            encoding="utf-8",
            newline="\n",
        ),
    )
    expect_drift(
        "extra_unexpected_header",
        lambda r: (r / f"{active_pkg_rel}/src/cx/stray.hpp").write_text(
            "#pragma once\n", encoding="utf-8", newline="\n"
        ),
    )
    expect_drift(
        "stale_index_digest",
        lambda r: (r / "cx-index/index.json").write_text(
            (r / "cx-index/index.json").read_text(encoding="utf-8").replace(cxcore_sha, "0" * 64),
            encoding="utf-8",
            newline="\n",
        ),
    )
    expect_drift(
        "license_drift",
        lambda r: (r / f"{active_pkg_rel}/LICENSE").write_text("MIT\n", encoding="utf-8"),
    )

    # Metadata contract & historical immutability rejections (both check and --write reject & preserve bytes).
    expect_metadata_mismatch(
        "published_010_source_tampered",
        lambda r: (r / "cx-index/sources/cxcore/src/cx/core/bounded.hpp").write_text(
            (r / "cx-index/sources/cxcore/src/cx/core/bounded.hpp").read_text(encoding="utf-8")
            + "\n// tamper\n",
            encoding="utf-8",
            newline="\n",
        ),
    )
    expect_metadata_mismatch(
        "published_010_index_sha_tampered",
        lambda r: (r / "cx-index/index.json").write_text(
            (r / "cx-index/index.json").read_text(encoding="utf-8").replace(pub_010_sha, "0" * 64),
            encoding="utf-8",
            newline="\n",
        ),
    )
    expect_metadata_mismatch(
        "toml_index_version_mismatch",
        lambda r: (r / f"{active_pkg_rel}/cx.toml").write_text(
            (r / f"{active_pkg_rel}/cx.toml")
            .read_text(encoding="utf-8")
            .replace(f'version = "{active_ver}"', 'version = "0.9.0"'),
            encoding="utf-8",
            newline="\n",
        ),
    )
    expect_metadata_mismatch(
        "toml_index_exports_mismatch",
        lambda r: (r / f"{active_pkg_rel}/cx.toml").write_text(
            (r / f"{active_pkg_rel}/cx.toml")
            .read_text(encoding="utf-8")
            .replace('exports = ["cx.core"]', 'exports = ["cx.core.alt"]'),
            encoding="utf-8",
            newline="\n",
        ),
    )
    expect_metadata_mismatch(
        "toml_index_cpp_mismatch",
        lambda r: (r / f"{active_pkg_rel}/cx.toml").write_text(
            (r / f"{active_pkg_rel}/cx.toml")
            .read_text(encoding="utf-8")
            .replace("cpp = 23\nconsumer-cpp = [23, 26, 29]", "cpp = 26\nconsumer-cpp = [26, 29]"),
            encoding="utf-8",
            newline="\n",
        ),
    )

    def mutate_index_field(r: Path, updater) -> None:
        p = r / "cx-index/index.json"
        doc = json.loads(p.read_bytes().decode("utf-8"))
        updater(doc)
        p.write_text(json.dumps(doc, indent=2, sort_keys=True) + "\n", encoding="utf-8", newline="\n")

    expect_metadata_mismatch(
        "index_owner_mismatch",
        lambda r: mutate_index_field(r, lambda d: d["packages"]["cxcore"].__setitem__("owner", "other")),
    )
    expect_metadata_mismatch(
        "index_source_project_mismatch",
        lambda r: mutate_index_field(
            r,
            lambda d: next(
                v for v in d["packages"]["cxcore"]["versions"] if v["version"] == active_ver
            )["source"].__setitem__("project", "other"),
        ),
    )
    expect_metadata_mismatch(
        "index_source_path_mismatch",
        lambda r: mutate_index_field(
            r,
            lambda d: next(
                v for v in d["packages"]["cxcore"]["versions"] if v["version"] == active_ver
            )["source"].__setitem__("path", "sub"),
        ),
    )

    # Defensive write preflight rejections inside isolated owned trees:
    # Pre-drift active LICENSE, safety.hpp, and index.json so any partial write before preflight
    # failure would be caught immediately.
    # (a) Parent directory replaced by a regular file.
    pf_file = make_sandbox_copy("pf-parent-file")
    shutil.rmtree(pf_file / f"{active_pkg_rel}/src/cx/core")
    (pf_file / f"{active_pkg_rel}/src/cx/core").write_text("not a dir\n", encoding="utf-8")
    (pf_file / f"{active_pkg_rel}/LICENSE").write_text("PRE-DRIFT\n", encoding="utf-8")
    (pf_file / f"{active_pkg_rel}/src/cx/safety.hpp").write_text("// pre-drift\n", encoding="utf-8")
    (pf_file / "cx-index/index.json").write_text(
        (pf_file / "cx-index/index.json").read_text(encoding="utf-8").replace(cxcore_sha, "0" * 64),
        encoding="utf-8",
        newline="\n",
    )
    before_pf_file = snapshot_key_bytes(pf_file)
    p_pf_file = run(
        [py, "-I", str(sync_script), "--root", str(pf_file), "--write"],
        cwd=pf_file,
        env=env,
        timeout=60,
    )
    if p_pf_file.returncode == 0:
        raise RuntimeError("preflight_parent_is_regular_file unexpectedly succeeded!")
    if snapshot_key_bytes(pf_file) != before_pf_file:
        raise RuntimeError("preflight_parent_is_regular_file mutated files before aborting!")
    preflight_cases.append(
        {
            "case": "preflight_parent_is_regular_file",
            "rejected": True,
            "bytesPreserved": True,
            "stderr": p_pf_file.stderr.strip(),
        }
    )

    # (b) Parent directory replaced by an owned directory junction / symlink strictly inside the
    # isolated temp tree (never pointing outside this test's owned directory).
    # On Windows sandboxes where FSCTL_SET_REPARSE_POINT / SeCreateSymbolicLinkPrivilege is denied,
    # record the OS privilege block honestly (Linux CI executes the live symlink check) and also
    # run an in-process preflight test injecting S_IFLNK and FILE_ATTRIBUTE_REPARSE_POINT on the
    # exact parent directory path to verify check_or_sync(..., write=True) aborts before any write.
    pf_link = make_sandbox_copy("pf-parent-link")
    owned_target = pf_link / "owned-dir-target"
    owned_target.mkdir()
    marker_file = owned_target / "marker.txt"
    marker_file.write_text("untouched\n", encoding="utf-8")
    core_dir_link = pf_link / f"{active_pkg_rel}/src/cx/core"
    shutil.rmtree(core_dir_link)
    link_created = False
    link_kind = ""
    link_error = ""
    if os.name == "nt":
        try:
            import _winapi

            _winapi.CreateJunction(str(owned_target), str(core_dir_link))
            link_created = True
            link_kind = "windows_junction"
        except OSError as exc:
            link_error = repr(exc)
    else:
        try:
            os.symlink(owned_target, core_dir_link, target_is_directory=True)
            link_created = True
            link_kind = "posix_symlink"
        except OSError as exc:
            link_error = repr(exc)

    if link_created:
        try:
            (pf_link / f"{active_pkg_rel}/LICENSE").write_text("PRE-DRIFT\n", encoding="utf-8")
            (pf_link / f"{active_pkg_rel}/src/cx/safety.hpp").write_text(
                "// pre-drift\n", encoding="utf-8"
            )
            (pf_link / "cx-index/index.json").write_text(
                (pf_link / "cx-index/index.json").read_text(encoding="utf-8").replace(cxcore_sha, "0" * 64),
                encoding="utf-8",
                newline="\n",
            )
            before_pf_link = snapshot_key_bytes(pf_link)
            p_pf_link = run(
                [py, "-I", str(sync_script), "--root", str(pf_link), "--write"],
                cwd=pf_link,
                env=env,
                timeout=60,
            )
            if p_pf_link.returncode == 0:
                raise RuntimeError(f"preflight_parent_{link_kind} unexpectedly succeeded!")
            if snapshot_key_bytes(pf_link) != before_pf_link:
                raise RuntimeError(f"preflight_parent_{link_kind} mutated sibling files before aborting!")
            if sorted(p.name for p in owned_target.iterdir()) != ["marker.txt"] or marker_file.read_text(
                encoding="utf-8"
            ) != "untouched\n":
                raise RuntimeError(f"preflight_parent_{link_kind} wrote into owned junction/symlink target!")
            preflight_cases.append(
                {
                    "case": f"preflight_parent_{link_kind}",
                    "mode": "live_filesystem",
                    "rejected": True,
                    "bytesPreserved": True,
                    "targetUntouched": True,
                    "stderr": p_pf_link.stderr.strip(),
                }
            )
        finally:
            if os.name == "nt":
                run(["cmd", "/c", "rmdir", str(core_dir_link)], cwd=pf_link, env=env, timeout=30)
            elif core_dir_link.is_symlink():
                core_dir_link.unlink()
    else:
        preflight_cases.append(
            {
                "case": "preflight_parent_live_link_or_junction",
                "mode": "skipped_os_privilege_denied",
                "error": link_error,
            }
        )

    # (c) Deterministic in-process preflight checks exercising sync_cxcore.check_or_sync(..., write=True)
    # directly when a parent directory reports S_IFLNK or Windows FILE_ATTRIBUTE_REPARSE_POINT.
    import importlib.util
    import stat as stat_mod

    spec = importlib.util.spec_from_file_location("sync_cxcore_mod", sync_script)
    assert spec is not None and spec.loader is not None
    sync_mod = importlib.util.module_from_spec(spec)
    sys.modules[spec.name] = sync_mod
    spec.loader.exec_module(sync_mod)

    for sim_case, mode_bits, file_attrs in [
        ("preflight_parent_s_iflnk_inprocess", stat_mod.S_IFLNK | 0o777, 0),
        ("preflight_parent_reparse_attr_inprocess", stat_mod.S_IFDIR | 0o755, 0x400),
    ]:
        sim_root = make_sandbox_copy(sim_case)
        (sim_root / f"{active_pkg_rel}/LICENSE").write_text("PRE-DRIFT\n", encoding="utf-8")
        (sim_root / f"{active_pkg_rel}/src/cx/safety.hpp").write_text(
            "// pre-drift\n", encoding="utf-8"
        )
        (sim_root / "cx-index/index.json").write_text(
            (sim_root / "cx-index/index.json").read_text(encoding="utf-8").replace(cxcore_sha, "0" * 64),
            encoding="utf-8",
            newline="\n",
        )
        before_sim = snapshot_key_bytes(sim_root)
        target_parent = (sim_root / f"{active_pkg_rel}/src/cx/core").resolve()
        real_lstat = sync_mod.lstat_or_none

        class _FakeStat:
            def __init__(self, st_mode: int, st_file_attributes: int) -> None:
                self.st_mode = st_mode
                self.st_file_attributes = st_file_attributes

        def _injected_lstat(path: Path, _target=target_parent, _m=mode_bits, _a=file_attrs):
            if path.absolute() == _target:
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

        if snapshot_key_bytes(sim_root) != before_sim:
            raise RuntimeError(f"{sim_case} mutated files before aborting!")
        preflight_cases.append(
            {
                "case": sim_case,
                "mode": "inprocess_stat_injection",
                "rejected": True,
                "bytesPreserved": True,
                "error": err_msg,
            }
        )

    # 4. Only unpublished active versions may be repaired. Published current
    #    versions must reject drift before writing; unrelated entries stay intact.
    repair_root = make_sandbox_copy("repair")
    orig_index_doc = json.loads((repair_root / "cx-index/index.json").read_bytes().decode("utf-8"))
    orig_unrelated_pkgs = {
        k: json.dumps(v, sort_keys=True, separators=(",", ":"))
        for k, v in orig_index_doc["packages"].items()
        if k != "cxcore"
    }
    orig_bindings = json.dumps(orig_index_doc.get("bindings"), sort_keys=True, separators=(",", ":"))
    (repair_root / f"{active_pkg_rel}/src/cx/core/result.hpp").write_text(
        "// stale\n", encoding="utf-8"
    )
    (repair_root / "cx-index/index.json").write_text(
        (repair_root / "cx-index/index.json").read_text(encoding="utf-8").replace(cxcore_sha, "0" * 64),
        encoding="utf-8",
        newline="\n",
    )
    repair_before = snapshot_key_bytes(repair_root)
    p_write = run(
        [py, "-I", str(sync_script), "--root", str(repair_root), "--write", "--json"],
        cwd=repair_root,
        env=env,
        timeout=60,
    )
    if active_published:
        if p_write.returncode == 0:
            raise RuntimeError("published current --write unexpectedly repaired immutable material")
        assert snapshot_key_bytes(repair_root) == repair_before, "rejected write changed bytes"
    else:
        if p_write.returncode != 0:
            raise RuntimeError(f"sync --write repair failed: {p_write.stderr}")
        p_recheck = run(
            [py, "-I", str(sync_script), "--root", str(repair_root), "--json"],
            cwd=repair_root,
            env=env,
            timeout=60,
        )
        if p_recheck.returncode != 0:
            raise RuntimeError(f"sync recheck after --write failed: {p_recheck.stderr}")
        repaired = json.loads(p_recheck.stdout)
        assert repaired["sourceSha256"] == cxcore_sha, (repaired["sourceSha256"], cxcore_sha)
    repaired_index_doc = json.loads((repair_root / "cx-index/index.json").read_bytes().decode("utf-8"))
    repaired_unrelated_pkgs = {
        k: json.dumps(v, sort_keys=True, separators=(",", ":"))
        for k, v in repaired_index_doc["packages"].items()
        if k != "cxcore"
    }
    repaired_bindings = json.dumps(
        repaired_index_doc.get("bindings"), sort_keys=True, separators=(",", ":")
    )
    assert repaired_unrelated_pkgs == orig_unrelated_pkgs, "unrelated index packages changed on --write!"
    assert repaired_bindings == orig_bindings, "index bindings changed on --write!"
    if not active_published:
        assert (repair_root / "cx-index/index.json").read_bytes() == (index_dir / "index.json").read_bytes()

    rejected_pf = sum(1 for c in preflight_cases if c.get("rejected"))
    skipped_pf = len(preflight_cases) - rejected_pf
    print(
        f"PASS sync, metadata & preflight: sha256={cxcore_sha[:16]}..., "
        f"{len(drift_cases)} drift + {len(metadata_mismatch_cases)} metadata + "
        f"{rejected_pf} preflight cases rejected ({skipped_pf} skipped), --write lifecycle verified",
        flush=True,
    )
    return {
        "sourceSha256": cxcore_sha,
        "activePackageDir": active_pkg_rel,
        "activeVersion": active_ver,
        "published010Sha256": pub_010_sha,
        "inventory": sync_report["inventory"],
        "preservedDigests": EXPECTED_PRESERVED_DIGESTS,
        "driftRejected": drift_cases,
        "metadataMismatchesRejected": metadata_mismatch_cases,
        "preflightRejected": preflight_cases,
        "activePublished": active_published,
        "writeRepairOk": not active_published,
        "publishedWriteRejected": active_published,
        "unrelatedIndexEntriesByteEquivalent": True,
    }


def check_standalone_headers(
    label: str,
    compiler: Path,
    env: dict[str, str],
    work: Path,
    pkg_include: Path,
    *,
    skip_bounded_matrix: bool = False,
) -> dict[str, object]:
    exe_suffix = ".exe" if os.name == "nt" else ""
    out_dir = work / f"headers-{label}"
    out_dir.mkdir(parents=True, exist_ok=True)

    # 1. Full 938,193-check core_bounded_test.cpp against package-internal headers
    #    (skippable via --skip-bounded-matrix when only Python/test/doc files changed).
    checks: int | str
    if skip_bounded_matrix:
        checks = "skipped_headers_unchanged"
    else:
        bounded_exe = out_dir / f"core_bounded_pkg{exe_suffix}"
        cmd = [
            str(compiler),
            "-std=c++23",
            *WARNING_FLAGS,
            "-O2",
            "-I",
            str(pkg_include),
            str(ROOT / "tests/core_bounded_test.cpp"),
            "-o",
            str(bounded_exe),
        ]
        b = run(cmd, cwd=out_dir, env=env)
        if b.returncode != 0:
            raise RuntimeError(f"[{label}] standalone package core_bounded_test failed:\n{b.stderr}")
        r = run([str(bounded_exe)], cwd=out_dir, env=env)
        if r.returncode != 0:
            raise RuntimeError(
                f"[{label}] standalone package core_bounded_test run failed:\n{r.stderr}"
            )
        m = re.search(r"PASS core_bounded_test checks=(\d+)", r.stdout)
        if not m:
            raise RuntimeError(f"[{label}] unexpected stdout: {r.stdout!r}")
        checks = int(m.group(1))

    # 2. Unchanged safety_support.cpp against package-internal cx/safety.hpp.
    safety_exe = out_dir / f"safety_pkg{exe_suffix}"
    b2 = run(
        [
            str(compiler),
            "-std=c++23",
            "-O2",
            "-I",
            str(pkg_include),
            str(ROOT / "tests/safety_support.cpp"),
            "-o",
            str(safety_exe),
        ],
        cwd=out_dir,
        env=env,
    )
    if b2.returncode != 0:
        raise RuntimeError(f"[{label}] standalone package safety_support failed:\n{b2.stderr}")
    r2 = run([str(safety_exe)], cwd=out_dir, env=env)
    if r2.returncode != 0:
        raise RuntimeError(f"[{label}] standalone package safety_support run failed")

    # 3. Umbrella <cx/core.hpp> test.
    umbrella_src = out_dir / "umbrella.cpp"
    umbrella_src.write_text(
        "#include <array>\n#include <vector>\n#include <cx/core.hpp>\n"
        "int main() {\n"
        "    static_assert(cx::integer<int> && !cx::integer<bool>);\n"
        "    const std::array<int, 3> a{5, 10, 15};\n"
        "    auto idx = cx::Bounded<int, 0, 2>::make(1);\n"
        "    if (!idx || cx::at(a, *idx) != 10) return 1;\n"
        "    auto sum = cx::try_add(cx::at(a, *idx), 7);\n"
        "    if (!sum || *sum != 17) return 2;\n"
        "    std::vector<int> v{1, 2, 3};\n"
        "    auto sl = cx::slice(v, 1, 2);\n"
        "    if (!sl || sl->size() != 2 || (*sl)[1] != 3) return 3;\n"
        "    return cx::ok() ? 0 : 4;\n"
        "}\n",
        encoding="utf-8",
        newline="\n",
    )
    umbrella_exe = out_dir / f"umbrella{exe_suffix}"
    b3 = run(
        [
            str(compiler),
            "-std=c++23",
            *WARNING_FLAGS,
            "-O2",
            "-I",
            str(pkg_include),
            str(umbrella_src),
            "-o",
            str(umbrella_exe),
        ],
        cwd=out_dir,
        env=env,
    )
    if b3.returncode != 0:
        raise RuntimeError(f"[{label}] umbrella <cx/core.hpp> build failed:\n{b3.stderr}")
    r3 = run([str(umbrella_exe)], cwd=out_dir, env=env)
    if r3.returncode != 0:
        raise RuntimeError(f"[{label}] umbrella <cx/core.hpp> run failed")

    print(
        f"PASS standalone headers [{label}]: {checks} bounded checks + safety.hpp + <cx/core.hpp>",
        flush=True,
    )
    return {
        "label": label,
        "compiler": str(compiler),
        "boundedChecks": checks,
        "safetyCompatOk": True,
        "umbrellaHeaderOk": True,
    }


def check_mixed_tu_and_ordering(
    cxc: Path,
    work: Path,
    pkg_src: Path,
    support_dir: Path,
) -> dict[str, object]:
    env = restricted_env(work, cache_tag="mixed")
    mix_root = work / "mixed-tu"
    if mix_root.exists():
        shutil.rmtree(mix_root)
    mix_root.mkdir(parents=True)

    # Module-only TU (imports cx.core, does NOT include Core headers).
    mod_unit = mix_root / "mod_unit.cpp"
    mod_unit.write_text(
        """// SPDX-License-Identifier: Apache-2.0
#include <array>
#include <cstdint>
#include <expected>
#include <functional>
#include <span>
#include <string_view>
#include <vector>
import cx.core;

// Implemented in header-only TU (hdr_unit.cpp):
cx::Result<int> hdr_add_bounded(cx::Bounded<int, 0, 99> idx, int delta);
cx::Result<cx::Bounded<int, 0, 99>> hdr_make_slot(int raw);
cx::Result<void> hdr_require_even(int v);
cx::Result<std::reference_wrapper<const int>> hdr_pick_const(const std::vector<int> &v,
                                                             cx::Bounded<int, 0, 99> idx);
cx::Result<std::span<const int>> hdr_window_const(const std::vector<int> &v,
                                                  cx::Bounded<int, 0, 99> off,
                                                  std::size_t count);
cx::Error hdr_overflow_error();
cx::Error hdr_div0_error();

// Exported to header-only TU (called from hdr_unit.cpp):
cx::Result<int> mod_lookup_and_scale(const std::array<int, 100> &table,
                                     cx::Bounded<int, 0, 99> idx,
                                     int scale) {
    const int &elem = cx::at(table, idx);
    return cx::try_mul(elem, scale);
}

cx::Result<std::uint8_t> mod_cast_u8(int raw) {
    return cx::try_cast<std::uint8_t>(raw);
}

cx::Error mod_invalid_shift_error() {
    auto r = cx::try_shl(-2, 1);
    return r ? cx::Error::out_of_range() : r.error();
}

template <cx::integer T>
static cx::Result<T> mod_double_value(T x) {
    return cx::try_add(x, x);
}

int run_module_side_checks() {
    std::array<int, 100> table{};
    for (int i = 0; i < 100; ++i)
        table[static_cast<std::size_t>(i)] = i * 3;

    auto slot = hdr_make_slot(12);
    if (!slot || slot->value() != 12)
        return 101;
    auto bad_slot = hdr_make_slot(100);
    if (bad_slot || bad_slot.error() != cx::Error::out_of_range(cx::CoreOperation::bounded_make) ||
        bad_slot.error().code() != "cx.core.out_of_range" ||
        bad_slot.error().domain() != "cx.core" ||
        bad_slot.error().operation() != "Bounded::make")
        return 102;

    auto added = hdr_add_bounded(*slot, 30);
    if (!added || *added != 42)
        return 103;
    auto ov = hdr_add_bounded(*slot, 2147483647);
    if (ov || ov.error() != hdr_overflow_error() ||
        ov.error() != cx::Error::overflow(cx::CoreOperation::try_add))
        return 104;

    auto scaled = mod_lookup_and_scale(table, *slot, 4);
    if (!scaled || *scaled != 144)
        return 105;

    auto doubled = mod_double_value(21);
    if (!doubled || *doubled != 42)
        return 106;

    auto ok_even = hdr_require_even(8);
    if (!ok_even)
        return 107;
    auto odd = hdr_require_even(9);
    if (odd || odd.error() != cx::Error::out_of_range())
        return 108;

    auto div0 = cx::try_div(10, 0);
    if (div0 || div0.error() != hdr_div0_error() ||
        div0.error().kind() != cx::ErrorCode::division_by_zero)
        return 109;

    const std::vector<int> data{5, 10, 15, 20, 25};
    auto small_idx = hdr_make_slot(3);
    if (!small_idx)
        return 110;
    auto picked = hdr_pick_const(data, *small_idx);
    if (!picked || picked->get() != 20)
        return 111;
    auto picked_oob = hdr_pick_const(data, *slot);
    if (picked_oob || picked_oob.error() != cx::Error::out_of_range(cx::CoreOperation::try_at))
        return 112;

    auto win_off = hdr_make_slot(1);
    if (!win_off)
        return 113;
    auto win = hdr_window_const(data, *win_off, 3);
    if (!win || win->size() != 3 || (*win)[0] != 10 || (*win)[2] != 20)
        return 114;
    auto tail = hdr_window_const(data, *hdr_make_slot(5), 0);
    if (!tail || !tail->empty())
        return 115;

    return 0;
}
""",
        encoding="utf-8",
        newline="\n",
    )

    # Header-only TU (includes <cx/core.hpp> and <cx/core/bounded.hpp>, NO import cx.core).
    hdr_unit = mix_root / "hdr_unit.cpp"
    hdr_unit.write_text(
        """// SPDX-License-Identifier: Apache-2.0
#include <array>
#include <cstdint>
#include <vector>
#include <cx/core.hpp>
#include <cx/core/bounded.hpp>

// Implemented in module-only TU (mod_unit.cpp):
cx::Result<int> mod_lookup_and_scale(const std::array<int, 100> &table,
                                     cx::Bounded<int, 0, 99> idx,
                                     int scale);
cx::Result<std::uint8_t> mod_cast_u8(int raw);
cx::Error mod_invalid_shift_error();

cx::Result<int> hdr_add_bounded(cx::Bounded<int, 0, 99> idx, int delta) {
    return cx::try_add(idx.value(), delta);
}

cx::Result<cx::Bounded<int, 0, 99>> hdr_make_slot(int raw) {
    return cx::Bounded<int, 0, 99>::make(raw);
}

cx::Result<void> hdr_require_even(int v) {
    auto rem = cx::try_mod(v, 2);
    if (!rem)
        return std::unexpected(rem.error());
    if (*rem != 0)
        return std::unexpected(cx::Error::out_of_range());
    return cx::ok();
}

cx::Result<std::reference_wrapper<const int>> hdr_pick_const(const std::vector<int> &v,
                                                             cx::Bounded<int, 0, 99> idx) {
    return cx::try_at(v, idx);
}

cx::Result<std::span<const int>> hdr_window_const(const std::vector<int> &v,
                                                  cx::Bounded<int, 0, 99> off,
                                                  std::size_t count) {
    return cx::slice(v, off, count);
}

cx::Error hdr_overflow_error() {
    return cx::Error::overflow(cx::CoreOperation::try_add);
}

cx::Error hdr_div0_error() {
    return cx::Error::division_by_zero(cx::CoreOperation::try_div);
}

int run_header_side_checks() {
    std::array<int, 100> table{};
    for (int i = 0; i < 100; ++i)
        table[static_cast<std::size_t>(i)] = i + 1;

    auto slot = cx::Bounded<int, 0, 99>::make(9);
    if (!slot)
        return 201;
    auto res = mod_lookup_and_scale(table, *slot, 7);
    if (!res || *res != 70)
        return 202;

    auto good_u8 = mod_cast_u8(200);
    if (!good_u8 || *good_u8 != 200)
        return 203;
    auto bad_u8 = mod_cast_u8(300);
    if (bad_u8 || bad_u8.error() != cx::Error::out_of_range(cx::CoreOperation::try_cast))
        return 204;

    if (mod_invalid_shift_error() != cx::Error::invalid_shift(cx::CoreOperation::try_shl) ||
        mod_invalid_shift_error().code() != "cx.core.invalid_shift")
        return 205;

    return 0;
}
""",
        encoding="utf-8",
        newline="\n",
    )

    # Linking application main TU (uses <iostream> to print mixed-TU status; see
    # check_import_only_compare below for the genuinely include-free / import-std-free fixture).
    main_unit = mix_root / "main.cpp"
    main_unit.write_text(
        """// SPDX-License-Identifier: Apache-2.0
#include <iostream>
import cx.core;

int run_module_side_checks();
int run_header_side_checks();

int main() {
    if (int rc = run_module_side_checks(); rc != 0)
        return rc;
    if (int rc = run_header_side_checks(); rc != 0)
        return rc;
    auto a = cx::Bounded<int, 0, 7>::make(3);
    auto b = cx::Bounded<int, 0, 7>::make(5);
    if (!a || !b || !(*a < *b) || !(*b > *a) || (*a == *b) || b->value() != 5 || !cx::ok())
        return 301;
    std::cout << "PASS mixed-tu-interop value=" << b->value() << '\\n';
    return 0;
}
""",
        encoding="utf-8",
        newline="\n",
    )

    # Module-path compile-negative cases.
    mod_negatives = [
        (
            "mod_at_rvalue_std_array",
            "#include <array>\nimport cx.core;\n"
            "int f() { auto i = *cx::Bounded<int, 0, 3>::make(0); return cx::at(std::array<int, 4>{1, 2, 3, 4}, i); }\n",
        ),
        (
            "mod_explicit_make_u8_narrow",
            "#include <cstdint>\nimport cx.core;\n"
            "auto f() { return cx::Bounded<std::uint8_t, 0, 10>::make<std::uint8_t>(257); }\n",
        ),
        (
            "mod_explicit_try_add_u8_narrow",
            "#include <cstdint>\nimport cx.core;\n"
            "auto f() { return cx::try_add<std::uint8_t>(256, std::uint8_t{1}); }\n",
        ),
        (
            "mod_try_at_rvalue_vector",
            "#include <vector>\nimport cx.core;\n"
            "auto f() { return cx::try_at(std::vector<int>{1, 2, 3}, 0); }\n",
        ),
        (
            "mod_try_at_const_mutation",
            "#include <vector>\nimport cx.core;\n"
            "void f(const std::vector<int> &v) { auto r = cx::try_at(v, 0); if (r) r->get() = 5; }\n",
        ),
        (
            "mod_slice_const_mutation",
            "#include <vector>\nimport cx.core;\n"
            "void f(const std::vector<int> &v) { auto s = cx::slice(v, 0, 1); if (s) (*s)[0] = 5; }\n",
        ),
    ]

    # Same-TU include/import ordering cases.
    ordering_cases = [
        (
            "include_core_before_import",
            True,
            "#include <cx/core.hpp>\nimport cx.core;\n"
            "int f() { auto b = cx::Bounded<int, 0, 10>::make(3); return b ? b->value() : -1; }\n",
        ),
        (
            "include_bounded_before_import",
            True,
            "#include <cx/core/bounded.hpp>\nimport cx.core;\n"
            "int f() { auto b = cx::Bounded<int, 0, 10>::make(4); return b ? b->value() : -1; }\n",
        ),
        (
            "include_result_before_import",
            True,
            "#include <cx/core/result.hpp>\nimport cx.core;\n"
            "cx::Result<void> f() { return cx::ok(); }\n",
        ),
        (
            "include_safety_before_import",
            True,
            "#include <cx/safety.hpp>\nimport cx.core;\n"
            "int f() { int a[4] = {1, 2, 3, 4}; cx::span<int, 4> s(a); "
            "auto b = cx::Bounded<int, 0, 3>::make(2); return b ? cx::at(s, *b) : -1; }\n",
        ),
        (
            "std_headers_then_import_then_include_core",
            True,
            "#include <array>\n#include <compare>\n#include <concepts>\n#include <cstddef>\n"
            "#include <cstdint>\n#include <cstdlib>\n#include <expected>\n#include <functional>\n"
            "#include <iterator>\n#include <limits>\n#include <memory>\n#include <ranges>\n"
            "#include <span>\n#include <string_view>\n#include <type_traits>\n#include <utility>\n"
            "import cx.core;\n#include <cx/core.hpp>\n"
            "int f() { auto b = cx::Bounded<int, 0, 10>::make(5); return b ? b->value() : -1; }\n",
        ),
        (
            "import_before_include_core",
            None,  # Platform/libc dependent (rejected on Windows UCRT wchar.h _Mbstatet)
            "import cx.core;\n#include <cx/core.hpp>\n"
            "int f() { auto b = cx::Bounded<int, 0, 10>::make(6); return b ? b->value() : -1; }\n",
        ),
        (
            "import_before_include_bounded",
            None,
            "import cx.core;\n#include <cx/core/bounded.hpp>\n"
            "int f() { auto b = cx::Bounded<int, 0, 10>::make(7); return b ? b->value() : -1; }\n",
        ),
    ]

    profiles_report: dict[str, object] = {}
    exe_suffix = ".exe" if os.name == "nt" else ""

    for profile_name, base_flags in [
        ("cpp23_strict", [*CPP23_MODULE_FLAGS, "-fcx-safety=strict", *WARNING_FLAGS]),
        ("cpp29_six_flag_strict", [*CPP29_SIX_FLAGS, "-fcx-safety=strict", *WARNING_FLAGS]),
    ]:
        pdir = mix_root / profile_name
        pdir.mkdir(parents=True)

        # Compile cx.core.cppm from cx-index/sources/cxcore/src.
        r_mod = run(
            [str(cxc), *base_flags, "-c", str(pkg_src / "cx.core.cppm"), "-o", "cx.core.o"],
            cwd=pdir,
            env=env,
        )
        if r_mod.returncode != 0:
            raise RuntimeError(f"[{profile_name}] cx.core.cppm failed:\n{r_mod.stderr}")

        # Compile module-only consumer TU and main TU (no -I cxcore/src!).
        for src_file, obj_name in [(mod_unit, "mod_unit.o"), (main_unit, "main.o")]:
            r_u = run(
                [str(cxc), *base_flags, "-c", str(src_file), "-o", obj_name],
                cwd=pdir,
                env=env,
            )
            if r_u.returncode != 0:
                raise RuntimeError(f"[{profile_name}] {src_file.name} failed:\n{r_u.stderr}")

        # Link and run against BOTH packaged headers (-I cxcore/src) and authoritative headers (-I support).
        link_variants: dict[str, object] = {}
        for h_label, h_inc in [("package_headers", pkg_src), ("authoritative_support", support_dir)]:
            h_obj = f"hdr_{h_label}.o"
            r_h = run(
                [str(cxc), *base_flags, "-I", str(h_inc), "-c", str(hdr_unit), "-o", h_obj],
                cwd=pdir,
                env=env,
            )
            if r_h.returncode != 0:
                raise RuntimeError(f"[{profile_name}] hdr_unit ({h_label}) failed:\n{r_h.stderr}")
            app_exe = pdir / f"mixed_{h_label}{exe_suffix}"
            r_l = run(
                [
                    str(cxc),
                    *base_flags,
                    "cx.core.o",
                    "mod_unit.o",
                    h_obj,
                    "main.o",
                    "-o",
                    str(app_exe),
                ],
                cwd=pdir,
                env=env,
            )
            if r_l.returncode != 0:
                raise RuntimeError(f"[{profile_name}] link ({h_label}) failed:\n{r_l.stderr}")
            r_run = run([str(app_exe)], cwd=pdir, env=env)
            if r_run.returncode != 0 or "PASS mixed-tu-interop value=5" not in r_run.stdout:
                raise RuntimeError(
                    f"[{profile_name}] run ({h_label}) failed ({r_run.returncode}): "
                    f"{r_run.stdout!r} {r_run.stderr!r}"
                )
            link_variants[h_label] = {"exitCode": r_run.returncode, "stdout": r_run.stdout.strip()}

        # Module-path compile negatives.
        neg_dir = pdir / "neg"
        neg_dir.mkdir()
        neg_passed = 0
        for neg_name, neg_src in mod_negatives:
            f = neg_dir / f"{neg_name}.cpp"
            f.write_text(neg_src, encoding="utf-8", newline="\n")
            r_n = run([str(cxc), *base_flags, "-fsyntax-only", str(f)], cwd=pdir, env=env, timeout=60)
            if r_n.returncode == 0:
                raise RuntimeError(f"[{profile_name}] module negative '{neg_name}' unexpectedly compiled!")
            neg_passed += 1

        # Same-TU include/import ordering matrix.
        ord_dir = pdir / "order"
        ord_dir.mkdir()
        order_results: dict[str, object] = {}
        for ord_name, expected_ok, ord_src in ordering_cases:
            f = ord_dir / f"{ord_name}.cpp"
            f.write_text(ord_src, encoding="utf-8", newline="\n")
            r_o = run(
                [str(cxc), *base_flags, "-I", str(pkg_src), "-fsyntax-only", str(f)],
                cwd=pdir,
                env=env,
                timeout=60,
            )
            ok = r_o.returncode == 0
            if expected_ok is True and not ok:
                raise RuntimeError(f"[{profile_name}] ordering '{ord_name}' failed:\n{r_o.stderr[:800]}")
            first_error = ""
            for line in r_o.stderr.splitlines():
                if "error:" in line:
                    first_error = line.strip()
                    break
            order_results[ord_name] = {
                "supported": ok,
                "exitCode": r_o.returncode,
                "firstError": first_error,
            }

        profiles_report[profile_name] = {
            "flags": base_flags,
            "mixedLinks": link_variants,
            "moduleCompileNegativesRejected": neg_passed,
            "sameTuOrdering": order_results,
        }
        print(
            f"PASS mixed-TU [{profile_name}]: 2 header roots linked+run, "
            f"{neg_passed}/{len(mod_negatives)} mod-negatives rejected, "
            f"import-before-include supported={order_results['import_before_include_core']['supported']}",
            flush=True,
        )

    return profiles_report


def check_import_only_compare(cxc: Path, work: Path, pkg_src: Path) -> dict[str, object]:
    """Verify a genuinely include-free and import-std-free consumer using only `import cx.core;`."""
    env = restricted_env(work, cache_tag="imp-only")
    imp_root = work / "imp-only"
    if imp_root.exists():
        shutil.rmtree(imp_root)
    imp_root.mkdir(parents=True)

    consumer = imp_root / "import_only_compare.cpp"
    consumer.write_text(
        """// SPDX-License-Identifier: Apache-2.0
import cx.core;

constexpr bool check_constexpr() noexcept {
    constexpr auto a = cx::Bounded<int, 0, 7>::make(3);
    constexpr auto b = cx::Bounded<int, 0, 7>::make(5);
    constexpr auto oob = cx::Bounded<int, 0, 7>::make(9);
    if (!a || !b || oob)
        return false;
    static_assert(noexcept(*a <=> *b));
    static_assert(noexcept(*a == *b));
    static_assert(noexcept(cx::Bounded<int, 0, 7>::make(3)));
    static_assert(noexcept(cx::try_add(3, 5)));
    if (!(*a == *a) || (*a == *b) || !(*a != *b))
        return false;
    if (!(*a < *b) || !(*a <= *b) || !(*a <= *a))
        return false;
    if (!(*b > *a) || !(*b >= *a) || !(*b >= *b))
        return false;
    if (!((*a <=> *b) < 0) || !((*b <=> *a) > 0) || !((*a <=> *a) == 0))
        return false;
    return true;
}

static_assert(check_constexpr());

int main() {
    auto a = cx::Bounded<int, 0, 7>::make(3);
    auto b = cx::Bounded<int, 0, 7>::make(5);
    auto oob = cx::Bounded<int, 0, 7>::make(8);
    if (!a || !b || oob)
        return 1;
    if (!(*a < *b) || !(*b > *a) || (*a == *b) || !(*a <= *a) || !(*b >= *b))
        return 2;
    if (!((*a <=> *b) < 0) || !((*b <=> *a) > 0) || !((*a <=> *a) == 0))
        return 3;
    auto sum = cx::try_add(a->value(), b->value());
    if (!sum || *sum != 8)
        return 4;
    return cx::ok() ? 0 : 5;
}
""",
        encoding="utf-8",
        newline="\n",
    )
    src_text = consumer.read_text(encoding="utf-8")
    assert "#include" not in src_text and "import std" not in src_text

    exe_suffix = ".exe" if os.name == "nt" else ""
    results: dict[str, object] = {}
    for label, flags in [
        ("cpp23_ordinary", [*CPP23_MODULE_FLAGS, *WARNING_FLAGS]),
        ("cpp23_strict", [*CPP23_MODULE_FLAGS, "-fcx-safety=strict", *WARNING_FLAGS]),
        ("cpp29_six_flag_ordinary", [*CPP29_SIX_FLAGS, *WARNING_FLAGS]),
        ("cpp29_six_flag_strict", [*CPP29_SIX_FLAGS, "-fcx-safety=strict", *WARNING_FLAGS]),
    ]:
        pdir = imp_root / label
        pdir.mkdir(parents=True)
        r_mod = run(
            [str(cxc), *flags, "-c", str(pkg_src / "cx.core.cppm"), "-o", "cx.core.o"],
            cwd=pdir,
            env=env,
        )
        if r_mod.returncode != 0:
            raise RuntimeError(f"[import-only {label}] cx.core.cppm failed:\n{r_mod.stderr}")
        r_use = run(
            [str(cxc), *flags, "-c", str(consumer), "-o", "import_only.o"],
            cwd=pdir,
            env=env,
        )
        if r_use.returncode != 0:
            raise RuntimeError(f"[import-only {label}] consumer failed:\n{r_use.stderr}")
        exe = pdir / f"import_only{exe_suffix}"
        r_lnk = run(
            [str(cxc), *flags, "cx.core.o", "import_only.o", "-o", str(exe)],
            cwd=pdir,
            env=env,
        )
        if r_lnk.returncode != 0:
            raise RuntimeError(f"[import-only {label}] link failed:\n{r_lnk.stderr}")
        r_run = run([str(exe)], cwd=pdir, env=env)
        if r_run.returncode != 0:
            raise RuntimeError(f"[import-only {label}] run failed ({r_run.returncode}): {r_run.stderr}")
        results[label] = {"flags": flags, "exitCode": r_run.returncode, "includeFree": True}

    print(
        f"PASS import-only compare (no #include, no import std): {len(results)}/4 profiles passed",
        flush=True,
    )
    return results


def check_cx_offline_workflows(
    cx: Path,
    cxc: Path,
    index_dir: Path,
    expected_cxcore_sha: str,
    work: Path,
    validate_schema: bool,
) -> dict[str, object]:
    validator = None
    if validate_schema:
        from jsonschema import Draft202012Validator

        schema = json.loads((ROOT / "schema/automation.schema.json").read_bytes())
        validator = Draft202012Validator(schema)

    def call_cx(
        cwd: Path,
        env: dict[str, str],
        *argv: str,
        expected_status: int = 0,
    ) -> dict[str, object]:
        p = run([str(cx), "--json", *argv], cwd=cwd, env=env, timeout=300)
        if p.returncode != expected_status:
            raise RuntimeError(
                f"cx {' '.join(argv)} returned {p.returncode}, expected {expected_status}\n"
                f"stdout:\n{p.stdout[-1500:]}\nstderr:\n{p.stderr[-1000:]}"
            )
        obj = json.loads(p.stdout)
        if validator is not None:
            validator.validate(obj)
        return obj

    env_main = restricted_env(work, cxc=cxc, cache_tag="cx-main")

    # 0. cx index check on this checkout's cx-index.
    idx_check = call_cx(ROOT, env_main, "registry", "index", "check", "--index-dir", str(index_dir))
    assert idx_check.get("status") == "passed" and idx_check.get("packages", 0) >= 5, idx_check

    # 1. C++23 example (examples/core-bounded): strip [dependencies], run cx add, lock,
    #    cold check/build/run/test/safety report/release build.
    ex_src = ROOT / "examples/core-bounded"
    ex23 = work / "ex23"
    if ex23.exists():
        shutil.rmtree(ex23)
    shutil.copytree(ex_src / "src", ex23 / "src")
    shutil.copytree(ex_src / "tests", ex23 / "tests")
    base_toml = (ex_src / "cx.toml").read_text(encoding="utf-8").split("[dependencies]")[0]
    (ex23 / "cx.toml").write_text(base_toml, encoding="utf-8", newline="\n")

    add23 = call_cx(ex23, env_main, "add", "cxcore", "--index-dir", str(index_dir), "--offline")
    lock23_bytes = (ex23 / "cx.lock").read_bytes()
    lock23 = json.loads(lock23_bytes.decode("utf-8"))
    (req23,) = lock23["requests"].values()
    dep23 = req23["packages"]["cx-index:cxcore"]
    assert dep23["config"]["cpp"] == 23, dep23
    assert dep23["config"]["safety"]["mode"] == "strict", dep23
    assert dep23["config"]["exports"] == ["cx.core"], dep23
    assert dep23["registry"]["release"]["source"]["sha256"] == expected_cxcore_sha, dep23

    call_cx(ex23, env_main, "check", "--locked", "--offline")
    call_cx(ex23, env_main, "build", "--locked", "--offline")
    run23 = call_cx(ex23, env_main, "run", "--locked", "--offline")
    if "core-bounded ok value=150 cell=7 slice_sum=18 miss=cx.core.out_of_range" not in str(
        run23.get("stdout", "")
    ):
        raise RuntimeError(f"unexpected C++23 example stdout: {run23.get('stdout')!r}")
    # Test requires dev lock if --locked is used after add without --dev; verify cx test --offline
    # and locked test after cx lock --dev --offline.
    call_cx(ex23, env_main, "lock", "--dev", "--offline", "--index-dir", str(index_dir))
    lock23_dev_bytes = (ex23 / "cx.lock").read_bytes()
    test23 = call_cx(ex23, env_main, "test", "--locked", "--offline")
    assert test23.get("failed") == 0 and test23.get("passed") == 1, test23
    safety23 = call_cx(ex23, env_main, "inspect", "safety", "report", "--locked", "--offline")
    if not (
        safety23.get("ok")
        and safety23.get("complete")
        and safety23.get("unsafeBlocks") == 0
        and safety23.get("unsafeFunctions") == 0
        and safety23.get("diagnostics") == []
    ):
        raise RuntimeError(f"unexpected C++23 safety report: {safety23}")
    call_cx(ex23, env_main, "build", "--release", "--locked", "--offline")
    assert (ex23 / "cx.lock").read_bytes() == lock23_dev_bytes
    print("PASS cx C++23 offline workflow (add/lock/check/build/run/test/safety/release)", flush=True)

    # 2. Portable diagnosis on import cx.core consumer (kept transparent, never masked).
    port_proc = run(
        [str(cx), "--json", "check", "--portable", "--locked", "--offline"],
        cwd=ex23,
        env=env_main,
        timeout=300,
    )
    port_json = json.loads(port_proc.stdout)
    if validator is not None:
        validator.validate(port_json)
    port_codes = sorted({d.get("code") for d in port_json.get("diagnostics", []) if d.get("code")})
    portable_module_diagnosis = {
        "exitCode": port_proc.returncode,
        "ok": port_json.get("ok"),
        "diagnosticCodes": port_codes,
    }
    print(
        f"INFO cx portable check via import cx.core: rc={port_proc.returncode} codes={port_codes}",
        flush=True,
    )

    # 3. True offline replay: temporary index snapshot -> cx add -> cx fetch --out bundle ->
    #    DELETE temporary snapshot -> clean project dir + fresh private caches ->
    #    cx fetch --from bundle -> cold check/build/run/test --locked --offline.
    temp_snap = work / "sn"
    if temp_snap.exists():
        shutil.rmtree(temp_snap)
    shutil.copytree(index_dir, temp_snap)

    replay_origin = work / "rs"
    if replay_origin.exists():
        shutil.rmtree(replay_origin)
    shutil.copytree(ex_src / "src", replay_origin / "src")
    shutil.copytree(ex_src / "tests", replay_origin / "tests")
    (replay_origin / "cx.toml").write_text(base_toml, encoding="utf-8", newline="\n")
    env_origin = restricted_env(work, cxc=cxc, cache_tag="ro")
    call_cx(replay_origin, env_origin, "add", "cxcore", "--index-dir", str(temp_snap), "--offline")
    call_cx(replay_origin, env_origin, "lock", "--dev", "--offline", "--index-dir", str(temp_snap))
    bundle_dir = work / "b"
    if bundle_dir.exists():
        shutil.rmtree(bundle_dir)
    call_cx(
        replay_origin,
        env_origin,
        "pkg", "fetch",
        "--all-locked",
        "--offline",
        "--out",
        str(bundle_dir),
    )

    # Remove the temporary index snapshot completely before replay!
    shutil.rmtree(temp_snap)

    replay_dest = work / "rd"
    if replay_dest.exists():
        shutil.rmtree(replay_dest)
    shutil.copytree(replay_origin / "src", replay_dest / "src")
    shutil.copytree(replay_origin / "tests", replay_dest / "tests")
    shutil.copyfile(replay_origin / "cx.toml", replay_dest / "cx.toml")
    shutil.copyfile(replay_origin / "cx.lock", replay_dest / "cx.lock")
    replay_lock_before = (replay_dest / "cx.lock").read_bytes()

    env_replay = restricted_env(work, cxc=cxc, cache_tag="rc")
    call_cx(replay_dest, env_replay, "pkg", "fetch", "--all-locked", "--offline", "--from", str(bundle_dir))
    call_cx(replay_dest, env_replay, "check", "--locked", "--offline")
    call_cx(replay_dest, env_replay, "build", "--locked", "--offline")
    replay_run = call_cx(replay_dest, env_replay, "run", "--locked", "--offline")
    assert "core-bounded ok value=150 cell=7 slice_sum=18 miss=cx.core.out_of_range" in str(
        replay_run.get("stdout", "")
    ), replay_run
    replay_test = call_cx(replay_dest, env_replay, "test", "--locked", "--offline")
    assert replay_test.get("failed") == 0 and replay_test.get("passed") == 1, replay_test
    assert (replay_dest / "cx.lock").read_bytes() == replay_lock_before
    print("PASS cx offline bundle replay (snapshot deleted, fresh private caches)", flush=True)

    # 4. C++26 Strict positive check (verifying consumer-cpp = [23, 26, 29] middle mode).
    ex26 = work / "ex26"
    if ex26.exists():
        shutil.rmtree(ex26)
    shutil.copytree(ex_src / "src", ex26 / "src")
    shutil.copytree(ex_src / "tests", ex26 / "tests")
    (ex26 / "cx.toml").write_text(
        '[package]\nname = "core-bounded-cpp26"\nversion = "0.1.0"\ncpp = 26\n\n'
        '[safety]\nmode = "strict"\n',
        encoding="utf-8",
        newline="\n",
    )
    env_26 = restricted_env(work, cxc=cxc, cache_tag="cx-cpp26")
    call_cx(ex26, env_26, "add", "cxcore", "--index-dir", str(index_dir), "--offline")
    call_cx(ex26, env_26, "lock", "--dev", "--offline", "--index-dir", str(index_dir))
    lock26_bytes = (ex26 / "cx.lock").read_bytes()
    lock26 = json.loads(lock26_bytes.decode("utf-8"))
    cpp26_deps = [
        req["packages"]["cx-index:cxcore"]["config"]
        for req in lock26["requests"].values()
        if "cx-index:cxcore" in req["packages"]
    ]
    assert cpp26_deps, lock26
    for cfg in cpp26_deps:
        assert cfg["cpp"] == 26, cfg
        assert cfg["safety"]["mode"] == "strict", cfg
    call_cx(ex26, env_26, "check", "--locked", "--offline")
    call_cx(ex26, env_26, "build", "--locked", "--offline")
    run26 = call_cx(ex26, env_26, "run", "--locked", "--offline")
    assert "core-bounded ok value=150 cell=7 slice_sum=18 miss=cx.core.out_of_range" in str(
        run26.get("stdout", "")
    ), run26
    test26 = call_cx(ex26, env_26, "test", "--locked", "--offline")
    assert test26.get("failed") == 0 and test26.get("passed") == 1, test26
    safety26 = call_cx(ex26, env_26, "inspect", "safety", "report", "--locked", "--offline")
    assert (
        safety26.get("ok")
        and safety26.get("complete")
        and safety26.get("unsafeBlocks") == 0
        and safety26.get("unsafeFunctions") == 0
        and safety26.get("diagnostics") == []
    ), safety26
    assert (ex26 / "cx.lock").read_bytes() == lock26_bytes
    print("PASS cx C++26 offline workflow (add/lock/check/build/run/test/safety)", flush=True)

    # 5. Six-flag C++29 Strict consumer (also verifying both import std; import cx.core;
    #    and import cx.core; import std;).
    ex29 = work / "ex29"
    if ex29.exists():
        shutil.rmtree(ex29)
    shutil.copytree(ex_src / "src", ex29 / "src")
    shutil.copytree(ex_src / "tests", ex29 / "tests")
    (ex29 / "tests/import_core_first.cpp").write_text(
        "// SPDX-License-Identifier: Apache-2.0\n"
        "import cx.core;\nimport std;\n"
        "int main() {\n"
        "    auto b = cx::Bounded<int, 0, 10>::make(7);\n"
        "    auto s = cx::try_add(b ? b->value() : 0, 5);\n"
        "    return (s && *s == 12) ? 0 : 1;\n"
        "}\n",
        encoding="utf-8",
        newline="\n",
    )
    (ex29 / "cx.toml").write_text(
        '[package]\nname = "core-bounded-cpp29"\nversion = "0.1.0"\ncpp = 29\n\n'
        '[toolchain]\ncompiler = "cxc"\nchannel = "preview"\n\n'
        '[requires]\nreflection = true\ncontracts = true\n'
        'proposals = ["P2688R7", "P2841R7", "P2996R13", "P3097R3"]\n\n'
        '[safety]\nmode = "strict"\n',
        encoding="utf-8",
        newline="\n",
    )
    env_29 = restricted_env(work, cxc=cxc, cache_tag="cx-cpp29")
    call_cx(ex29, env_29, "add", "cxcore", "--index-dir", str(index_dir), "--offline")
    call_cx(ex29, env_29, "lock", "--dev", "--offline", "--index-dir", str(index_dir))
    lock29_bytes = (ex29 / "cx.lock").read_bytes()
    lock29 = json.loads(lock29_bytes.decode("utf-8"))
    cpp29_deps = [
        req["packages"]["cx-index:cxcore"]["config"]
        for req in lock29["requests"].values()
        if "cx-index:cxcore" in req["packages"]
    ]
    assert cpp29_deps, lock29
    for cfg in cpp29_deps:
        assert cfg["cpp"] == 29, cfg
        assert cfg["requires"]["reflection"] is True, cfg
        assert cfg["requires"]["contracts"] is True, cfg
        assert sorted(cfg["requires"]["proposals"]) == [
            "P2688R7",
            "P2841R7",
            "P2996R13",
            "P3097R3",
        ], cfg
        assert cfg["safety"]["mode"] == "strict", cfg

    call_cx(ex29, env_29, "check", "--locked", "--offline")
    call_cx(ex29, env_29, "build", "--locked", "--offline")
    run29 = call_cx(ex29, env_29, "run", "--locked", "--offline")
    assert "core-bounded ok value=150 cell=7 slice_sum=18 miss=cx.core.out_of_range" in str(
        run29.get("stdout", "")
    ), run29
    test29 = call_cx(ex29, env_29, "test", "--locked", "--offline")
    assert test29.get("failed") == 0 and test29.get("passed") == 2, test29
    safety29 = call_cx(ex29, env_29, "inspect", "safety", "report", "--locked", "--offline")
    assert (
        safety29.get("ok")
        and safety29.get("complete")
        and safety29.get("unsafeBlocks") == 0
        and safety29.get("unsafeFunctions") == 0
        and safety29.get("diagnostics") == []
    ), safety29
    assert (ex29 / "cx.lock").read_bytes() == lock29_bytes
    print("PASS cx six-flag C++29 offline workflow (add/lock/check/build/run/test/safety)", flush=True)

    # 5. Strict negative checks through import cx.core (confirming no safety weakening).
    neg_proj = work / "ng"
    if neg_proj.exists():
        shutil.rmtree(neg_proj)
    (neg_proj / "src").mkdir(parents=True)
    (neg_proj / "cx.toml").write_text(
        '[package]\nname = "core-strict-neg"\nversion = "0.1.0"\ncpp = 23\n\n'
        '[safety]\nmode = "strict"\n',
        encoding="utf-8",
        newline="\n",
    )
    (neg_proj / "src/main.cpp").write_text("import cx.core;\nint main() { return 0; }\n", encoding="utf-8")
    call_cx(neg_proj, env_main, "add", "cxcore", "--index-dir", str(index_dir), "--offline")
    strict_neg_cases = [
        (
            "mod_try_at_invalidated_by_push_back",
            "CX2003",
            "import std;\nimport cx.core;\n"
            "int main() {\n"
            "    std::vector<int> v{1, 2, 3};\n"
            "    auto cell = cx::try_at(v, 0);\n"
            "    v.push_back(4);\n"
            "    return cell ? cell->get() : 0;\n"
            "}\n",
        ),
        (
            "mod_slice_escapes_local_vector",
            "CX2004",
            "import std;\nimport cx.core;\n"
            "cx::Result<std::span<int>> escape_slice() {\n"
            "    std::vector<int> local{1, 2, 3};\n"
            "    return cx::slice(local, 0, 2);\n"
            "}\n"
            "int main() { return escape_slice() ? 0 : 1; }\n",
        ),
    ]
    strict_neg_report = []
    for name, expected_code, code_text in strict_neg_cases:
        (neg_proj / "src/main.cpp").write_text(code_text, encoding="utf-8", newline="\n")
        resp = call_cx(neg_proj, env_main, "check", "--locked", "--offline", expected_status=1)
        codes = sorted({d.get("code") for d in resp.get("diagnostics", []) if d.get("code")})
        if expected_code not in codes:
            raise RuntimeError(f"strict negative '{name}' expected {expected_code}, got {codes}")
        strict_neg_report.append({"case": name, "expected": expected_code, "codes": codes})
        print(f"PASS cx strict negative via import cx.core [{name}]: {expected_code}", flush=True)

    return {
        "indexCheck": idx_check,
        "cpp23": {
            "add": add23.get("added", add23.get("command")),
            "stdout": str(run23.get("stdout", "")).strip(),
            "testsPassed": test23.get("passed"),
            "safety": {
                "complete": safety23.get("complete"),
                "unsafeBlocks": safety23.get("unsafeBlocks"),
                "unsafeFunctions": safety23.get("unsafeFunctions"),
                "functions": safety23.get("functions"),
            },
        },
        "offlineBundleReplay": {
            "snapshotDeleted": True,
            "stdout": str(replay_run.get("stdout", "")).strip(),
            "lockPreserved": True,
        },
        "cpp26": {
            "stdout": str(run26.get("stdout", "")).strip(),
            "testsPassed": test26.get("passed"),
            "safety": {
                "complete": safety26.get("complete"),
                "unsafeBlocks": safety26.get("unsafeBlocks"),
                "unsafeFunctions": safety26.get("unsafeFunctions"),
                "functions": safety26.get("functions"),
            },
        },
        "cpp29SixFlag": {
            "stdout": str(run29.get("stdout", "")).strip(),
            "importOrderChecked": ["import std; import cx.core;", "import cx.core; import std;"],
            "safety": {
                "complete": safety29.get("complete"),
                "unsafeBlocks": safety29.get("unsafeBlocks"),
                "unsafeFunctions": safety29.get("unsafeFunctions"),
                "functions": safety29.get("functions"),
            },
        },
        "strictNegativesViaModule": strict_neg_report,
        "portableViaModule": portable_module_diagnosis,
    }


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cx", type=Path, required=True, help="Path to cx executable")
    parser.add_argument("--cxc", type=Path, required=True, help="Path to cxc executable")
    parser.add_argument("--gcc", type=Path, help="Optional g++ executable for header portability")
    parser.add_argument("--clang", type=Path, help="Optional clang++ executable for header portability")
    parser.add_argument(
        "--index",
        type=Path,
        default=ROOT / "cx-index",
        help="Path to cx-index directory (default: repo cx-index)",
    )
    parser.add_argument("--work", type=Path, help="Working directory for generated build artifacts")
    parser.add_argument("--schema", action="store_true", help="Validate CX JSON against automation schema")
    parser.add_argument(
        "--skip-bounded-matrix",
        action="store_true",
        help="Skip the 938k core_bounded_test.cpp arithmetic matrix when reviewed headers are unchanged",
    )
    parser.add_argument("--json-out", type=Path, help="Write structured JSON report to this path")
    args = parser.parse_args()

    cx = args.cx.resolve(strict=True)
    cxc = args.cxc.resolve(strict=True)
    index_dir = args.index.resolve(strict=True)
    support_dir = (ROOT / "support").resolve(strict=True)

    temp_ctx = None
    if args.work is not None:
        work = args.work.resolve()
        work.mkdir(parents=True, exist_ok=True)
    else:
        temp_ctx = tempfile.TemporaryDirectory(prefix="cx-core-pkg-")
        work = Path(temp_ctx.name).resolve()

    try:
        base_env = restricted_env(work, cxc=cxc, cache_tag="info")
        toolchains: dict[str, object] = {
            "cx": tool_info(cx, base_env),
            "cxc": tool_info(cxc, base_env),
            "gcc": {"status": "not_provided"},
            "clang": {"status": "not_provided"},
        }

        sync_report = check_sync_and_drift(work, index_dir)
        active_rel = str(sync_report["activePackageDir"])
        active_project = active_rel.removeprefix("cx-index/")
        pkg_src = (index_dir / active_project / "src").resolve(strict=True)
        header_reports: list[dict[str, object]] = [
            check_standalone_headers(
                "cxc",
                cxc,
                restricted_env(work, cache_tag="hdr-cxc"),
                work,
                pkg_src,
                skip_bounded_matrix=args.skip_bounded_matrix,
            )
        ]

        if args.gcc is not None:
            gcc = args.gcc.resolve(strict=True)
            gcc_env = restricted_env(work, extra_bins=[gcc.parent], cache_tag="hdr-gcc")
            toolchains["gcc"] = tool_info(gcc, gcc_env)
            header_reports.append(
                check_standalone_headers(
                    "gcc", gcc, gcc_env, work, pkg_src, skip_bounded_matrix=args.skip_bounded_matrix
                )
            )

        if args.clang is not None:
            clang = args.clang.resolve(strict=True)
            clang_env = restricted_env(work, extra_bins=[clang.parent], cache_tag="hdr-clang")
            toolchains["clang"] = tool_info(clang, clang_env)
            header_reports.append(
                check_standalone_headers(
                    "clang",
                    clang,
                    clang_env,
                    work,
                    pkg_src,
                    skip_bounded_matrix=args.skip_bounded_matrix,
                )
            )

        import_only_report = check_import_only_compare(cxc, work, pkg_src)
        mixed_report = check_mixed_tu_and_ordering(cxc, work, pkg_src, support_dir)
        cx_report = check_cx_offline_workflows(
            cx,
            cxc,
            index_dir,
            str(sync_report["sourceSha256"]),
            work,
            args.schema,
        )

        summary = {
            "format": "cx-core-package-test/1",
            "system": os.name,
            "toolchains": toolchains,
            "syncAndDrift": sync_report,
            "standaloneHeaders": header_reports,
            "importOnlyCompare": import_only_report,
            "mixedTuAndOrdering": mixed_report,
            "cxOfflineWorkflows": cx_report,
        }
        if args.json_out is not None:
            args.json_out.parent.mkdir(parents=True, exist_ok=True)
            args.json_out.write_text(json.dumps(summary, indent=2) + "\n", encoding="utf-8", newline="\n")

        print("ALL PASS: cxcore package, cx.core module, mixed-TU interop, and offline workflows verified", flush=True)
        return 0
    finally:
        if temp_ctx is not None:
            temp_ctx.cleanup()


if __name__ == "__main__":
    raise SystemExit(main())
