#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual workspace process and source-selection observation, no external fallback."""
from pathlib import Path

from s01_native_first_dogfood_cli import absolute, flag_path

MEMBERS = {"default-app", "chosen-app", "unit-test"}


def workspace_trace(rows, driver, workspace, caller, expected_members, links, apps):
    compiles = []
    application_rows = []
    link_rows = []
    for row in rows:
        exe = absolute(row["exe"], caller)
        argv = row["argv"]
        if exe.name in ("cxc", "cxcfronted"):
            assert exe == driver, row
        if "-c" in argv:
            assert exe == driver and "--backend=native" in argv and "--strict" in argv, row
            paths = [absolute(a, workspace) for a in argv if a.endswith(".cpp")]
            assert len(paths) == 1 and paths[0].is_relative_to(workspace), row
            member = paths[0].relative_to(workspace).parts[0]
            assert member in MEMBERS and paths[0] == workspace / member / "main.cpp", row
            obj = flag_path(argv, "-o", workspace)
            assert obj.is_relative_to(workspace), row
            compiles.append({"member": member, "source": paths[0], "object": obj,
                             "sidecar": Path(str(obj) + ".native-safety.jsonl")})
        if "--linker=cxclinker" in argv:
            assert exe == driver and "--backend=native" in argv, row
            link_rows.append(row)
        if exe.name in MEMBERS:
            assert exe.is_relative_to(workspace), row
            application_rows.append(exe)
    assert [row["member"] for row in compiles] == expected_members, rows
    assert len(link_rows) == links and [p.name for p in application_rows] == apps, rows
    if link_rows:
        expected_objects = {row["object"] for row in compiles}
        actual_objects = {absolute(arg, workspace) for row in link_rows for arg in row["argv"] if arg.endswith(".o")}
        assert expected_objects == actual_objects, (expected_objects, actual_objects)
    return {"compiles": compiles, "apps": application_rows, "links": link_rows}
