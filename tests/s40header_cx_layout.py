#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Hosted CX private-header regression and optional paired preprocessing.

Use --baseline and --report together for the exact S40blood r13 CX-X1 action
selection. Hosted preprocessing measures source expansion, not Native cost.
"""
import argparse
import csv
import hashlib
import json
import os
from pathlib import Path
import shlex
import subprocess
import tempfile


ROOT = Path(__file__).resolve().parents[1]
H0 = "3eb2155a3813b300d9bb39310cc464eb518cf2b00aefa19a87b6269fc49eaa53"
JSON_HEADER = "third_party/include/nlohmann/json.hpp"
NARROW = (
    "feature_catalog", "msvc_response_reader", "msvc_link_argument_roles",
    "cps_component", "cps_search", "cps_relocatable_install_paths",
    "cps_cmake_consumer", "cps_pkgconfig_export",
)
# Union of the H0 consumers of all changed leaf interfaces. Do not filter
# out TUs which still use cx.hpp, e.g. CLI and session setup.
LEAVES = (
    "feature_catalog", "msvc_response_reader", "msvc_link_argument_roles",
    "cps_cmake_consumer", "cps_pkgconfig_export", "cps_search_work",
    "cps_relocatable_install_paths", "editor_protocol", "editor_semantic_delta",
    "editor_dap_client", "editor_tsp_client", "editor_cxtsp", "editor_ipc",
    "editor_dap_value_views", "editor_dap_local_value_paging", "editor_regex_completion",
    "msvc_compile_context_for_editor", "msvc_config_material_roles",
    "msvc_import_library_plan", "msvc_incremental", "msvc_library_kind",
    "msvc_linker_diagnostic_context", "msvc_material", "msvc_module_partitions",
    "msvc_pch", "msvc_project_include_context", "msvc_runtime_dll_stage",
)
FLAGS = ["-std=c++23", "-Isrc", "-Isupport", "-Iexamples/core-next/compat",
         "-Ithird_party/include", "-DCX_HAS_IPC=1", "-DCX_WITH_TENSOR=1",
         '-DCX_VERSION="0.1.0-dev"']


def require(value, context):
    if not value:
        raise ValueError(context)


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def select(report, baseline, work):
    summary = report / "summary.json"
    require(sha(summary) == H0, "Expected S40blood r13 H0 summary")
    tables = json.loads(summary.read_text())["entry"]["tables"]

    def rows(name):
        data = report / "entry" / (name + ".csv")
        require(sha(data) == tables[name]["sha256"], name)
        with data.open(newline="") as stream:
            return [r for r in csv.DictReader(stream) if r["graph"] == "CX-X1"]

    units = {int(r["tu"]): r for r in rows("tu")}
    headers = {r["spelling"].split("/ws/")[-1]: r for r in rows("headers")}
    physical = {r["physical"]: r["sha256"] for r in rows("physical")}
    selected = set()
    consumer_sets = {}
    leaves = {"src/" + p + ".hpp" for p in LEAVES}
    for name in sorted(leaves | {"src/cx.hpp", "src/filesystem.hpp", "src/machine.hpp",
                                "src/cps.hpp", "src/doc_standard.hpp",
                                "src/cps_native_install.hpp", JSON_HEADER}):
        header = headers[name]
        require(sha(baseline / name) == physical[header["physical"]], name)
        ids = json.loads(header["consumers"])
        require(len(set(ids)) == int(header["consumerCount"]), name)
        consumer_sets[name] = ids
        if name in leaves:
            selected.update(ids)
    actions = {}
    for i in sorted(set().union(*consumer_sets.values())):
        row = units[i]
        source = Path(row["source"]).relative_to(row["cwd"]).as_posix()
        require(sha(baseline / source) == row["sourceSha256"], source)
        actions[i] = {"action": row["action"], "package": row["package"], "source": source,
                      "sha256": row["sourceSha256"]}
        if source == "src/path_conversion.cpp" or source == "src/cps_component.cpp":
            selected.add(i)
    (work / "actions.json").write_text(json.dumps(
        {"source": H0, "consumers": consumer_sets, "actions": actions,
         "preprocess": sorted(selected)}, indent=2) + "\n")
    return {i: actions[i]["source"] for i in sorted(selected)}


def dependencies(dep):
    return set(shlex.split(dep.read_text().replace("\\\n", " "))[1:])


def boundaries(compiler, work):
    # Compile the interfaces independently. A later include cannot supply
    # missing types, and accidental transitive CLI imports are visible.
    for name in ("editor_cli", "editor_protocol", "editor_semantic_delta",
                 "msvc_incremental", "msvc_module_partitions", "document",
                 "cps_values", "msvc_response_reader"):
        dep = work / (name + ".d")
        subprocess.run([compiler, *FLAGS, "-x", "c++", "-fsyntax-only", "-MMD", "-MF",
                        str(dep), "-MT", "unit", "-"], input=f'#include "{name}.hpp"\n',
                       text=True, cwd=ROOT, check=True)
        paths = dependencies(dep)
        require("src/" + name + ".hpp" in paths, name)
        require(not paths.intersection({"src/cx.hpp", "src/machine.hpp"}), name)
        if name in ("editor_cli", "cps_values", "msvc_response_reader"):
            require(JSON_HEADER not in paths, name)
        if name == "editor_cli":
            require("src/editor_protocol.hpp" not in paths, name)


def preprocess(compiler, root, source, work):
    dep = work / "unit.d"
    result = subprocess.run([compiler, *FLAGS, "-E", "-P", "-MMD", "-MF", str(dep),
                             "-MT", "unit", source], cwd=root, check=True, stdout=subprocess.PIPE)
    files = dependencies(dep) - {source}
    private = {f for f in files if f.startswith("src/")}
    return {"bytes": len(result.stdout), "privateHeaders": len(private),
            "cx": "src/cx.hpp" in private, "json": JSON_HEADER in files,
            "sha256": hashlib.sha256(result.stdout).hexdigest()}


def compare(compiler, baseline, report, work):
    sources = select(report, baseline, work)
    rows = []
    for i, source in sources.items():
        before = preprocess(compiler, baseline, source, work)
        after = preprocess(compiler, ROOT, source, work)
        rows.append({"tu": i, "source": source, "before": before, "after": after})
    counts = {}
    for side in ("before", "after"):
        counts[side] = {k: sum(r[side][k] for r in rows)
                        for k in ("bytes", "privateHeaders", "json", "cx")}
        counts[side]["srcHpp"] = len(list((baseline if side == "before" else ROOT).joinpath(
            "src").rglob("*.hpp")))
    out = {"measurement": "hosted preprocessing only", "flags": FLAGS, "summary": counts,
           "compiler": subprocess.check_output([compiler, "--version"], text=True).splitlines()[0],
           "rows": rows}
    (work / "preprocess.json").write_text(json.dumps(out, indent=2) + "\n")
    missing = {r["source"] for r in rows if r["before"]["json"] and not r["after"]["json"]}
    require(missing == {"src/" + f + ".cpp" for f in NARROW}, missing)
    require(not any(not r["before"]["cx"] and r["after"]["cx"] for r in rows), "new cx.hpp edge")
    for k in ("bytes", "json", "cx"):
        require(counts["after"][k] < counts["before"][k], k)
    require(counts["after"]["srcHpp"] <= counts["before"]["srcHpp"], "private header growth")
    print(len(rows), "hosted preprocessing pairs", counts)


def exercise(compiler, root, work):
    work.mkdir()
    objects = []
    for name in (*NARROW, "path_conversion"):
        obj = work / (name + ".o")
        flags = ["-std=c++23", "-Isrc"] if name in NARROW and root == ROOT else FLAGS
        subprocess.run([compiler, *flags, "-c", "src/" + name + ".cpp", "-o", obj],
                       cwd=root, check=True)
        objects.append(obj)
    app = work / "layout"
    subprocess.run([compiler, *FLAGS, ROOT / "tests/s40header_cx_layout.cpp", *objects,
                    "-o", app], cwd=root, check=True)
    result = subprocess.check_output([app], cwd=work)
    (work / "observed.bin").write_bytes(result)
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--compiler", default=os.getenv("CXX", "c++"))
    parser.add_argument("--baseline", type=Path)
    parser.add_argument("--report", type=Path)
    parser.add_argument("--directory", type=Path)
    args = parser.parse_args()
    if bool(args.baseline) != bool(args.report):
        parser.error("--baseline and --report are a pair")
    with tempfile.TemporaryDirectory() as tmp:
        work = args.directory.resolve() if args.directory else Path(tmp)
        if args.directory:
            work.mkdir(parents=True)
        boundaries(args.compiler, work)
        if args.baseline:
            compare(args.compiler, args.baseline.resolve(), args.report, work)
        after = exercise(args.compiler, ROOT, work / "candidate")
        if args.baseline:
            before = exercise(args.compiler, args.baseline.resolve(), work / "baseline")
            require(after == before, "production observation changed")
        print("observed", len(after), hashlib.sha256(after).hexdigest())


if __name__ == "__main__":
    main()
