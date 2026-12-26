#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Minimal documented SDK layout and independent discovery report guards."""
import json
import os
from pathlib import Path
from struct import Struct

TARGET = "linux-x64"
TRIPLE = "x86_64-pc-linux-gnu"
PROFILE = "native-minimal"
VERSION = "0.1.0"
MANIFEST = Path("share/cxc/sdk.json")
SDK_SCHEMA = "cxc.native-sdk-discovery.v1"
SDK_SCOPE = "native-sdk-layout-v1"
HEADERS = ("limits.h", "stdint.h", "stddef.h", "string.h", "climits", "cstdint", "cstddef", "cstring")
INCLUDE = Path("sysroot/usr/include")
ARCHIVE = Path("sysroot/usr/lib/libcxrt-minimal.a")
ELF_HEADER = Struct("<16sHHIQQQIHHHHHH")


def write_descriptor(root, descriptor):
    (root / MANIFEST).write_text(json.dumps(descriptor, indent=2) + "\n", encoding="utf-8")


def sdk_report_ok(report, root, manifest_bytes, driver_bytes, archive_bytes):
    """Validate the actual installed minimal SDK identity and component boundary."""
    root = Path(root).resolve()
    driver = root / "bin/cxc"
    sysroot = root / "sysroot"
    manifest = root / MANIFEST
    expected = {"schema": SDK_SCHEMA, "scope": SDK_SCOPE, "accepted": True,
                "backend": "native", "frontend": "CXCfronted", "profile": PROFILE,
                "version": VERSION, "host": "linux", "target": TARGET, "triple": TRIPLE,
                "abi": "x86-64-sysv-itanium", "objectFormat": "elf64", "pointerBytes": 8,
                "longBytes": 8, "root": str(root), "manifest": str(manifest),
                "driver": str(driver), "sysroot": str(sysroot), "driverIdentity": "same-file"}
    if not isinstance(report, dict) or any(report.get(k) != v for k, v in expected.items()):
        return False
    if report.get("accepted") is not True or type(report.get("pointerBytes")) is not int or type(report.get("longBytes")) is not int:
        return False
    comps = report.get("components")
    if not isinstance(comps, dict) or set(comps) != {"driver", "frontend", "linker", "runtime", "sysroot", "headers", "libraries"}:
        return False
    components = {"driver": ("file", str(driver)), "frontend": ("in-process", str(driver)),
                  "linker": ("in-process", str(driver)), "runtime": ("in-process", str(driver)),
                  "sysroot": ("directory", str(sysroot)), "headers": ("directory", str(root / INCLUDE)),
                  "libraries": ("archive", str(root / ARCHIVE))}
    for name, (kind, path) in components.items():
        component = comps[name]
        if (not isinstance(component, dict) or component.get("kind") != kind or "path" not in component or
                component["path"] != path or component.get("available") is not (path is not None)):
            return False
    capabilities = report.get("capabilities")
    if not isinstance(capabilities, dict) or capabilities.get("nativeCompile") is not True or capabilities.get("staticTls") is not True:
        return False
    if any(capabilities.get(k) != v for k, v in {"strictScope": "native-runtime-scope-v1",
           "linkProofScope": "native-link-scope-v1", "moduleProviderScope": "native-module-provider-v1",
           "moduleImporterScope": "native-module-importer-v1",
           "moduleBatchScope": "native-module-batch-v1",
           "tuDependencyScope": "native-tu-dependencies-v1",
           "typedFactsScope": "native-typed-facts-v1",
           "diagnosticFactsScope": "native-production-diagnostics-v1",
           "ownershipSummaryScope": "native-interprocedural-ownership-v1",
           "strictRuleScope": "native-language-rules-v1",
           "runtimeModel": "course-initial-thread"}.items()):
        return False
    work = report.get("work")
    return (isinstance(work, dict) and all(type(work.get(k)) is int and work[k] > 0
            for k in ("manifestBytes", "pathProbes", "driverBytes", "headerFiles", "archiveBytes", "archiveMembers")) and
            work["manifestBytes"] == manifest_bytes and work["driverBytes"] == driver_bytes and
            work["headerFiles"] == len(HEADERS) and work["archiveBytes"] == archive_bytes and
            work["archiveMembers"] == 2)


def actual_sdk_report(report, root, driver):
    """Check the selected local files and actual ELF identity, no hashing."""
    root = root.resolve()
    assert driver == root / "bin/cxc" and driver.is_file() and os.access(driver, os.X_OK)
    assert not driver.is_symlink() and not (root / MANIFEST).is_symlink() and not (root / "sysroot").is_symlink()
    assert (root / MANIFEST).is_file() and (root / "sysroot").is_dir()
    include, archive = root / INCLUDE, root / ARCHIVE
    assert include.is_dir() and not include.is_symlink() and archive.is_file() and not archive.is_symlink()
    assert all((include / name).is_file() and not (include / name).is_symlink() for name in HEADERS)
    assert sdk_report_ok(report, root, (root / MANIFEST).stat().st_size, ELF_HEADER.size, archive.stat().st_size), report
    from s13_native_linker_observe import archive_members
    members = archive_members(archive.read_bytes())
    assert set(members) == {"memory.obj", "string.obj"} and all(data[:4] == b"\x7fELF" for data in members.values()), members.keys()
    with driver.open("rb") as stream:
        ident, kind, machine, version, *_ = ELF_HEADER.unpack(stream.read(ELF_HEADER.size))
    assert ident[:7] == b"\x7fELF\x02\x01\x01" and kind in (2, 3) and machine == 62 and version == 1
    return report


def sdk_link_proof(facts, root, selected=None):
    proof = facts["proof"]
    assert proof.get("sdkScope") == "native-sdk-installed-v1", proof
    assert proof.get("sdkRoot") == str(root.resolve()) and proof.get("sdkSysroot") == str(root / "sysroot"), proof
    assert proof.get("sdkRuntimeArchive") == str(root / ARCHIVE), proof
    for key in ("sdkRuntimeMembersDecoded", "sdkRuntimeMembersSelected"):
        assert type(proof.get(key)) is int and proof[key] >= 0, proof
    assert proof["sdkRuntimeMembersDecoded"] == 2 and 0 <= proof["sdkRuntimeMembersSelected"] <= 2, proof
    if selected is not None:
        assert proof["sdkRuntimeMembersSelected"] == selected, proof
    return proof
