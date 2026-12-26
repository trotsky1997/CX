#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual selected installed Core header closure, two ordinary Native TUs."""
import argparse
import json
import os
from pathlib import Path
import shutil
import tempfile
import time

from s01_native_first_dogfood_cli import absolute
from s15_native_sdk_trace import step
from s12_native_abi_elf import inspect_external_pair
from s30_native_scalar_result_cli import elf_kind

# Exact current public header closure; no ambient/legacy hosted umbrellas.
NAMES = (
    "bounded_buffer", "bounded_regex", "bounded_utf8", "byte_buffer",
    "byte_storage", "byte_text", "core_scalar_api", "regex_match",
    "regex_storage", "resource", "resource_slot", "scalar_buffer_storage",
    "scalar_collection_storage", "scalar_csv", "scalar_matrix",
    "scalar_matrix_storage", "scalar_numeric", "scalar_numeric_bounds",
    "scalar_regex", "scalar_result", "scalar_result_storage", "scalar_ring",
    "scalar_static_vec", "strict",
)
HEADERS = {"core.hpp", *("core/" + name + ".hpp" for name in NAMES)}
UMBRELLA_HEADERS = HEADERS - {"core/core_scalar_api.hpp", "core/strict.hpp"}

def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--cxc", required=True, type=Path)
    p.add_argument("--work", type=Path)
    p.add_argument("--receipts", required=True, type=Path)
    p.add_argument("--strace", default="strace")
    a = p.parse_args()
    driver = a.cxc.resolve()
    sdk = driver.parent.parent
    installed = sdk / "sysroot/usr/lib/cxc/core-headers/include/cx"
    tests = Path(__file__).resolve().parent
    authored = tests.parent / "support/cx"
    receipts = a.receipts.resolve()
    receipts.mkdir(parents=True, exist_ok=True)
    if a.work: a.work.mkdir(parents=True, exist_ok=True)
    # Observe physical installed headers, not manifest names alone. No
    # hash verification: compare the exact selected authored/installed bytes.
    paths = {str(path.relative_to(installed)) for path in installed.rglob("*.hpp")}
    assert paths == HEADERS, (paths, HEADERS)
    header_bytes = {}
    for name in sorted(HEADERS):
        path = installed / name
        assert path.is_file() and not path.is_symlink()
        data = path.read_bytes()
        assert data == (authored / name).read_bytes(), name
        header_bytes[name] = len(data)
    started = time.monotonic()
    env = {**os.environ, "NO_COLOR": "1", "LC_ALL": "C"}
    actions = []
    with tempfile.TemporaryDirectory(prefix="s34-core-headers-", dir=a.work) as tmp:
        root = Path(tmp).resolve()
        fixture = tests / "fixtures/s34-core-public-header"
        base = [driver, "--backend=native", "--compile-device=cpu", "--target=linux",
                f"--sysroot={sdk / 'sysroot'}"]
        def invoke(label, command, expected):
            before = time.monotonic()
            result, rows = step(label, a.strace, command, root, env, receipts)
            assert result.returncode == expected, (label, result)
            assert len(rows) == 1 and absolute(rows[0]["exe"], root) == Path(command[0]), rows
            argv = rows[0]["argv"]
            actions.append({"step": label, "compile": int("-c" in argv),
                            "link": int("--linker=cxclinker" in argv),
                            "target": int(Path(command[0]) != driver),
                            "query": int("inspect" in argv and "sdk" in argv),
                            "elapsedSeconds": time.monotonic() - before})
            return result
        inspected = invoke("inspect", [driver, "sdk", "inspect", "--root", sdk, "--target", "linux-x64", "--json", "--component", "core-headers"], 0)
        discovery = json.loads(inspected.stdout)
        selected = discovery["components"]["core-headers"]
        assert selected["kind"] == "directory" and selected["available"] is True
        assert Path(selected["path"]) == installed.parent and selected["headerFiles"] == len(HEADERS)
        assert selected["headerExtentBytes"] == sum(header_bytes.values())
        assert discovery["work"]["coreHeaderFiles"] == len(HEADERS) and discovery["work"]["coreHeaderBytes"] == 0
        assert "core-headers" in discovery["selectedComponents"]
        dependencies = {}
        objects = {}
        for name in ("provider", "consumer"):
            src = fixture / (name + ".cpp")
            obj = root / (name + ".obj")
            dep = root / (name + ".dependencies.json")
            # No -I source tree. Only the selected installed SDK supplies
            # cx/core.hpp and its actual authored relative dependency closure.
            invoke(name + "-compile", [*base, "-std=c++26", "-O0", "-nostdinc",
                                        "-nostdinc++", "--sdk-component=core-headers", f"--dependency-facts={dep}",
                                        "-c", src, "-o", obj], 0)
            data = elf_kind(obj, 1)
            actual = json.loads(dep.read_text())
            assert actual["schema"] == "cxc.native-tu-dependencies.v1"
            assert actual["scope"] == "native-tu-dependencies-v1"
            assert actual["complete"] is True and actual["cacheable"] is True
            paths = {Path(x["path"]) for x in actual["inputs"]}
            expected = {src, *(installed / h for h in UMBRELLA_HEADERS)}
            assert paths == expected, (paths - expected, expected - paths, actual)
            assert all(x["bytes"] == Path(x["path"]).stat().st_size for x in actual["inputs"])
            dependencies[name] = actual
            shutil.copyfile(dep, receipts / dep.name)
            shutil.copyfile(obj, receipts / obj.name)
            objects[name] = obj
        witness = inspect_external_pair(objects["consumer"].read_bytes(),
                                        objects["provider"].read_bytes(),
                                        "core_header_provider")
        assert len(witness["externalCallRelocations"]) == 2, witness
        app, facts = root / "core-headers.app", root / "link.json"
        invoke("link", [*base, "--linker=cxclinker", "--link-facts", facts,
                        objects["provider"], objects["consumer"], "-o", app], 0)
        image = elf_kind(app, 2)
        link = json.loads(facts.read_text())
        assert link["proof"]["accepted"] is True and link["proof"]["validatedImage"] is True
        assert link["proof"]["executableBytes"] == len(image), link
        shutil.copyfile(facts, receipts / facts.name)
        invoke("run", [app], 42)
        report = {"safety": "ordinary-native", "selectedHeaderFiles": len(header_bytes),
                  "selectedHeaderBytes": sum(header_bytes.values()), "headerBytes": header_bytes,
                  "observedHeaderClosure": len(UMBRELLA_HEADERS),
                  "discovery": discovery, "dependencies": dependencies, "physicalCrossTU": witness,
                  "executableBytes": len(image), "link": link,
                  "observedWork": {k: sum(x[k] for x in actions) for k in ("compile","link","target","query")},
                  "actions": actions, "elapsedSeconds": time.monotonic() - started}
        (receipts / "observation.json").write_text(json.dumps(report, indent=2))
        print(json.dumps(report))

if __name__ == "__main__":
    main()
