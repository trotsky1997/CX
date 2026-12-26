#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Observe one actual default Strict compile and its real link/execution gate."""
from pathlib import Path

from s01_native_first_dogfood_cli import absolute, flag_path

PACKAGE = "s21-native-rule-closure"


def closure_trace(rows, driver, root, sdk, linked, executed):
    compiles = [r for r in rows if "-c" in r["argv"]]
    assert len(compiles) == 1, rows
    row = compiles[0]
    argv = row["argv"]
    assert absolute(row["exe"], root) == driver and "--backend=native" in argv and "--strict" in argv, row
    assert "-std=c++26" in argv and "-nostdinc" in argv and "-nostdinc++" in argv, row
    assert f"--sysroot={sdk / 'sysroot'}" in argv, row
    assert not any(a.startswith(("--strict-program", "--ownership-facts", "--module-import", "--module-provider")) for a in argv), row
    source = root / "main.cpp"
    assert [absolute(a, root) for a in argv if a.endswith(".cpp")] == [source], row
    obj = flag_path(argv, "-o", root)
    received = flag_path(argv, "--safety-report", root)
    assert source != obj and obj != received
    links = [r for r in rows if "--linker=cxclinker" in r["argv"]]
    apps = [r for r in rows if Path(r["exe"]).name == PACKAGE]
    assert len(links) == int(linked) and len(apps) == int(executed), rows
    for process in rows:
        if Path(process["exe"]).name in ("cxc", "cxcfronted"):
            assert absolute(process["exe"], root) == driver, process
    if linked:
        row = links[0]
        assert absolute(row["exe"], root) == driver and "--backend=native" in row["argv"], row
        assert [absolute(a, root) for a in row["argv"] if a.endswith(".o")] == [obj], row
    return {"source": source, "object": obj, "requestedSafety": received,
            "acceptedSidecar": Path(str(obj) + ".native-safety.jsonl")}
