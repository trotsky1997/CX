#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Observe the actual explicit Native importer action without source substitution."""
from pathlib import Path

from s01_native_first_dogfood_cli import absolute, flag_path

MODULE = "sdk_provider"
APP = "consumer"


def importer_trace(records, driver, root, sdk, source, obj, facts, mapping, strict):
    compiles = []
    for row in records:
        exe = absolute(row["exe"], root)
        argv = row["argv"]
        if exe.name in ("cxc", "cxcfronted"):
            assert exe == driver, row
        assert "--linker=cxclinker" not in argv and exe.name != APP, row
        if "-c" not in argv:
            continue
        assert exe == driver and "--backend=native" in argv and ("--strict" in argv) is strict, row
        assert "-nostdinc" in argv and "-nostdinc++" in argv and "-std=c++26" in argv, row
        assert [a for a in argv if a.startswith("--sysroot=")] == [f"--sysroot={sdk / 'sysroot'}"], row
        expected = [] if mapping is None else [f"--module-import={mapping[0]}={mapping[1]}"]
        assert [a for a in argv if a.startswith("--module-import=")] == expected, row
        assert not any(a.startswith(("--module-provider", "--module-bmi", "-fmodule-file", "-fmodule-mapper")) for a in argv), row
        assert [absolute(a, root) for a in argv if a.endswith((".cppm", ".cpp"))] == [source], row
        assert flag_path(argv, "-o", root) == obj and flag_path(argv, "--module-import-facts", root) == facts, row
        compiles.append(row)
    assert len(compiles) == 1, records
    return compiles[0]


def no_new_importer_artifacts(obj, facts, safety):
    assert not obj.exists() and not facts.exists() and not safety.exists(), (obj, facts, safety)


def workspace_trace(records, driver, root, sdk, ordinary, linked, executed):
    from s17_native_provider_trace import provider_trace

    compiler_rows = [r for r in records if "-c" in r["argv"]]
    assert len(compiler_rows) == 2, records
    provider, importer = compiler_rows
    previous = provider_trace([provider], driver, root / "provider", sdk)
    argv = importer["argv"]
    obj = flag_path(argv, "-o", root)
    facts = flag_path(argv, "--module-import-facts", root)
    importer_trace([importer], driver, root, sdk, root / "app/main.cpp", obj, facts,
                   (MODULE, previous["bmi"]), strict=not ordinary)
    assert previous["object"].parent == previous["bmi"].parent == obj.parent == facts.parent
    assert len({previous["object"], previous["bmi"], previous["facts"], obj, facts}) == 5
    assert previous["object"].is_relative_to(root) and previous["object"].parent.parent.name == "native-provider"
    links = [r for r in records if "--linker=cxclinker" in r["argv"]]
    apps = [r for r in records if Path(r["exe"]).name == APP]
    assert len(links) == int(linked) and len(apps) == int(executed), records
    for row in records:
        exe = absolute(row["exe"], root)
        if exe.name in ("cxc", "cxcfronted"):
            assert exe == driver, row
    app = None
    if linked:
        row = links[0]
        argv = row["argv"]
        assert absolute(row["exe"], root) == driver and "--backend=native" in argv, row
        assert f"--sysroot={sdk / 'sysroot'}" in argv, row
        assert {absolute(a, root) for a in argv if a.endswith((".o", ".obj"))} == {previous["object"], obj}, row
        assert not any(a.endswith(".bmi") for a in argv), row
        app = flag_path(argv, "-o", root)
        if executed:
            # The linker may use staged output followed by a rename; actual
            # exec must belong to this attempt, never an old directory.
            actual = absolute(apps[0]["exe"], root)
            assert actual.parent == obj.parent and actual.name == APP, (actual, obj)
            app = actual
    return {"provider": previous, "importer": {"source": root / "app/main.cpp", "object": obj, "facts": facts},
            "app": app}
