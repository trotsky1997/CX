#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Read actual compile/report/link/run flags for the opt-in facts contract."""
from pathlib import Path

from s01_native_first_dogfood_cli import absolute, flag_path

FACT_FLAG = "--typed-facts"
DIAGNOSTIC_FLAG = "--diagnostic-facts"


def facts_trace(records, driver, root, requested_sources, expected_sources, links, apps, app_name):
    compiles = []
    for row in records:
        exe, argv = absolute(row["exe"], root), row["argv"]
        if exe.name in ("cxc", "cxcfronted"):
            assert exe == driver, row
        if "-c" not in argv:
            continue
        assert exe == driver and "--backend=native" in argv, row
        sources = [absolute(a, root) for a in argv if a.endswith((".cpp", ".cppm"))]
        assert len(sources) == 1, row
        requested = sources[0] in requested_sources
        reports = [a for a in argv if a == FACT_FLAG or a.startswith(FACT_FLAG + "=")]
        diagnostics = [a for a in argv if a == DIAGNOSTIC_FLAG or a.startswith(DIAGNOSTIC_FLAG + "=")]
        assert len(reports) == len(diagnostics) == int(requested), row
        compiles.append({"source": sources[0], "object": flag_path(argv, "-o", root),
                         "facts": flag_path(argv, FACT_FLAG, root) if requested else None,
                         "diagnosticFacts": flag_path(argv, DIAGNOSTIC_FLAG, root) if requested else None,
                         "strict": "--strict" in argv})
    assert [row["source"] for row in compiles] == expected_sources, records
    actual_links = [row for row in records if "--linker=cxclinker" in row["argv"]]
    actual_apps = [row for row in records if Path(row["exe"]).name == app_name]
    assert len(actual_links) == links and len(actual_apps) == apps, records
    for row in actual_links:
        assert absolute(row["exe"], root) == driver and "--backend=native" in row["argv"], row
        assert not any(a in (FACT_FLAG, DIAGNOSTIC_FLAG) or a.startswith((FACT_FLAG + "=", DIAGNOSTIC_FLAG + "=")) for a in row["argv"]), row
    return compiles
