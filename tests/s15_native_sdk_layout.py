#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Minimal documented SDK layout and independent discovery report guards."""
import json
import os
from pathlib import Path
import shutil
from struct import Struct

TARGET = "linux-x64"
TRIPLE = "x86_64-pc-linux-gnu"
PROFILE = "native-minimal"
VERSION = "0.1.0"
MANIFEST = Path("share/cxc/sdk.json")
SDK_SCHEMA = "cxc.native-sdk-discovery.v1"
SDK_SCOPE = "native-sdk-layout-v1"
ELF_HEADER = Struct("<16sHHIQQQIHHHHHH")


def stage_minimal(root, actual_cxc):
    """Stage the real current artifact and documented minimal descriptor.

    This is a fixture-only local layout, not an SDK installer or generator
    of any external component, header or library.
    """
    (root / "bin").mkdir(parents=True)
    (root / "sysroot").mkdir()
    (root / MANIFEST).parent.mkdir(parents=True)
    driver = root / "bin/cxc"
    shutil.copy2(actual_cxc, driver)
    descriptor = {"schema": "cxc.sdk.v1", "profile": PROFILE, "version": VERSION,
                  "host": "linux", "triple": TRIPLE, "frontend": "bin/cxc",
                  "sysroot": "sysroot", "files": {"bin/cxc": {"kind": "native-driver"}}}
    write_descriptor(root, descriptor)
    return driver.resolve(), descriptor


def write_descriptor(root, descriptor):
    (root / MANIFEST).write_text(json.dumps(descriptor, indent=2) + "\n", encoding="utf-8")


def sdk_report_ok(report, root, manifest_bytes, driver_bytes):
    """Validate the actual declared identity and the non-installation boundary."""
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
                  "sysroot": ("directory", str(sysroot)), "headers": ("deferred", None),
                  "libraries": ("deferred", None)}
    for name, (kind, path) in components.items():
        component = comps[name]
        if (not isinstance(component, dict) or component.get("kind") != kind or "path" not in component or
                component["path"] != path or component.get("available") is not (path is not None)):
            return False
    capabilities = report.get("capabilities")
    if not isinstance(capabilities, dict) or capabilities.get("nativeCompile") is not True or capabilities.get("staticTls") is not True:
        return False
    if any(capabilities.get(k) != v for k, v in {"strictScope": "native-runtime-scope-v1",
           "linkProofScope": "native-link-scope-v1", "runtimeModel": "course-initial-thread"}.items()):
        return False
    work = report.get("work")
    return (isinstance(work, dict) and all(type(work.get(k)) is int and work[k] > 0
            for k in ("manifestBytes", "pathProbes", "driverBytes")) and
            work["manifestBytes"] == manifest_bytes and work["driverBytes"] == driver_bytes)


def actual_sdk_report(report, root, driver):
    """Check the selected local files and actual ELF identity, no hashing."""
    root = root.resolve()
    assert driver == root / "bin/cxc" and driver.is_file() and os.access(driver, os.X_OK)
    assert not driver.is_symlink() and not (root / MANIFEST).is_symlink() and not (root / "sysroot").is_symlink()
    assert (root / MANIFEST).is_file() and (root / "sysroot").is_dir()
    assert sdk_report_ok(report, root, (root / MANIFEST).stat().st_size, driver.stat().st_size), report
    with driver.open("rb") as stream:
        ident, kind, machine, version, *_ = ELF_HEADER.unpack(stream.read(ELF_HEADER.size))
    assert ident[:7] == b"\x7fELF\x02\x01\x01" and kind in (2, 3) and machine == 62 and version == 1
    return report
