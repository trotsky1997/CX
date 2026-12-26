#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Trace exact Native module-provider compilation and no accidental import/link."""
from pathlib import Path

from s01_native_first_dogfood_cli import absolute, flag_path

MODULE = "sdk_provider"
PACKAGE = "s17-native-provider"


def provider_trace(records, driver, project, sdk_root):
    compiles = []
    for row in records:
        exe = absolute(row["exe"], project)
        argv = row["argv"]
        if exe.name in ("cxc", "cxcfronted"):
            assert exe == driver, row
        assert "--linker=cxclinker" not in argv and Path(row["exe"]).name != PACKAGE, row
        # Any compile, even for an unexpected tool, must be the exact
        # approved Native provider action and not an importer.
        if "-c" not in argv:
            continue
        assert exe == driver and "--backend=native" in argv and "--strict" in argv, row
        assert "-nostdinc" in argv and "-nostdinc++" in argv, row
        assert "--module-provider=" + MODULE in argv, row
        assert [arg for arg in argv if arg.startswith("-std=")] == ["-std=c++26"], row
        assert [arg for arg in argv if arg.startswith("--sysroot=")] == [f"--sysroot={sdk_root / 'sysroot'}"], row
        assert not any(arg.startswith(("--module-import", "-fmodule-file", "-fmodule-mapper")) for arg in argv), row
        sources = [absolute(arg, project) for arg in argv if arg.endswith(".cppm")]
        assert sources == [project / "provider.cppm"], row
        compiles.append({"source": sources[0], "object": flag_path(argv, "-o", project),
                         "bmi": flag_path(argv, "--module-bmi", project),
                         "facts": flag_path(argv, "--module-facts", project),
                         "safety": flag_path(argv, "--safety-report", project)})
    assert len(compiles) == 1, records
    action = compiles[0]
    assert len({action[key] for key in ("source", "object", "bmi", "facts", "safety")}) == 5, action
    return action


def reject_provider_publication(action):
    # These are the actual new producer paths observed from the trace,
    # not previously accepted public artifacts from earlier CX builds.
    assert all(not action[name].exists() for name in ("object", "bmi", "facts")), action
