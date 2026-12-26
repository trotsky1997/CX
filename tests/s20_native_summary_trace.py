#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Observe actual ordered source-group compilation, not imported summary sidecars."""
from pathlib import Path

from s01_native_first_dogfood_cli import absolute, flag_path


def summary_trace(rows, driver, project, expected_sources, grouped, linked, executed, app_name):
    compiles = [r for r in rows if "-c" in r["argv"]]
    assert len(compiles) == 1, rows
    actual = compiles[0]
    argv = actual["argv"]
    assert absolute(actual["exe"], project) == driver and "--backend=native" in argv and "--strict" in argv
    assert ("--strict-program" in argv) is grouped, argv
    actual_sources = [absolute(a, project) for a in argv if a.endswith((".cpp", ".cc", ".cxx"))]
    assert actual_sources == expected_sources, (argv, expected_sources)
    assert not any(a.startswith(("--module-import", "--module-provider", "--module-bmi",
                                 "--import-ownership", "--summary-input", "-fmodule-file")) for a in argv), argv
    obj = flag_path(argv, "-o", project)
    ownership = flag_path(argv, "--ownership-facts", project)
    safety = flag_path(argv, "--safety-report", project)
    assert len({obj, ownership, safety, *actual_sources}) == 3 + len(actual_sources)
    links = [r for r in rows if "--linker=cxclinker" in r["argv"]]
    apps = [r for r in rows if Path(r["exe"]).name == app_name]
    assert len(links) == int(linked) and len(apps) == int(executed), rows
    for row in rows:
        exe = absolute(row["exe"], project)
        if exe.name in ("cxc", "cxcfronted"):
            assert exe == driver, row
    if linked:
        row = links[0]
        argv = row["argv"]
        assert absolute(row["exe"], project) == driver and "--backend=native" in argv, row
        assert [absolute(a, project) for a in argv if a.endswith((".o", ".obj"))] == [obj], row
        assert "--strict-program" not in argv and not any(a.startswith("--ownership-facts") for a in argv), row
    return {"object": obj, "ownership": ownership, "safety": safety,
            "sources": actual_sources, "grouped": grouped}
