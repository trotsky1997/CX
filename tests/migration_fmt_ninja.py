#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Replay the real Ninja graph retained by migration_upstream.py --case fmt.

The retained original source, build graph, archives and reference executables are
read-only. Only new native candidates are built. This is selected generated-graph
snapshot evidence, not implementation of CMake's implicit manifest regeneration.
"""
import argparse
import hashlib
import importlib.util
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import time
import zipfile

HERE = Path(__file__).resolve().parent


def sha(path):
    with Path(path).open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def inventory(root):
    return {p.relative_to(root).as_posix(): sha(p) for p in root.rglob("*") if p.is_file()}


def load_sibling():
    spec = importlib.util.spec_from_file_location("fmt_upstream_fixture", HERE / "migration_upstream.py")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def selected_flags(unit, root):
    result, args, index = [], unit["arguments"], 0
    while index < len(args):
        token = args[index]
        prefix, value = "", ""
        if token in {"-I", "-isystem"}:
            prefix = token
            index += 1
            value = args[index]
        elif token.startswith("-isystem"):
            prefix, value = "-isystem", token[8:]
        elif token.startswith("-I"):
            prefix, value = "-I", token[2:]
        if prefix:
            directory = (Path(unit["directory"]) / value).resolve(strict=True)
            token = prefix + directory.relative_to(root).as_posix()
        if token.startswith(("-std=", "-D", "-I", "-isystem", "-O", "-g", "-fPIC", "-fPIE")):
            result.append(token)
        index += 1
    return sorted(result)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cx", type=Path, required=True)
    parser.add_argument("--cmake-reference", type=Path, required=True,
                        help="successful --case fmt --keep-work JSON receipt")
    parser.add_argument("--archives", type=Path, required=True)
    parser.add_argument("--work", type=Path, required=True, help="new isolated output directory")
    parser.add_argument("--out", type=Path, required=True)
    parser.add_argument("--linux-mode", choices=("namespace", "host-glibc"))
    parser.add_argument("--trace-exec", type=Path, help="optional existing maintainer strace executable")
    parser.add_argument("--validate", action="store_true")
    args = parser.parse_args()
    if not sys.platform.startswith("linux"):
        parser.error("use a native Linux retained graph; no cross-platform path rewrite or Windows runtime claim")
    cx = args.cx.resolve(strict=True)
    reference_json = args.cmake_reference.resolve(strict=True)
    reference = json.loads(reference_json.read_bytes())
    trials = [r for r in reference["results"] if r["name"] == "fmt"]
    if len(trials) != 1 or len(trials[0].get("variants", [])) != 2:
        parser.error("reference must contain the successful two-profile fmt differential")
    trial = trials[0]
    original_root = Path(trial["retainedRoot"]).resolve(strict=True)
    original = original_root / "reference"
    module = load_sibling()
    pin = module.pin("fmt")
    archive = args.archives.resolve(strict=True) / pin["file"]
    assert sha(archive) == pin["sha256"] == trial["archives"]["fmt"]
    with zipfile.ZipFile(archive) as release:
        pinned_files = {str(Path(n).relative_to("fmt-12.2.1")).replace("\\", "/"):
                        hashlib.sha256(release.read(n)).hexdigest()
                        for n in release.namelist() if not n.endswith("/")}
    assert inventory(original / "upstream") == pinned_files
    assert sha(original / "client.cpp") == trial["clientSha256"]
    assert sha(original / "CMakeLists.txt") == trial["wrapperSha256"]
    before_source = inventory(original)
    args.work.mkdir(parents=True, exist_ok=False)
    work = args.work.resolve(strict=True)
    empty = work / "no-upstream-tools"
    empty.mkdir()
    env = {k: v for k, v in os.environ.items() if not k.startswith("CX_") and k not in
           {"CPATH", "CPLUS_INCLUDE_PATH", "C_INCLUDE_PATH", "LIBRARY_PATH", "COMPILER_PATH",
            "GCC_EXEC_PREFIX", "LD_PRELOAD", "LD_AUDIT"}}
    env.update(PATH=str(empty), HOME=str(work), CX_SDK_STORE=str(work / "sdk"),
               CX_TARGET_STORE=str(work / "targets"), NO_COLOR="1")
    if args.linux_mode:
        env["CX_LINUX_MODE"] = args.linux_mode
    validator = None
    if args.validate:
        from jsonschema import Draft202012Validator
        schema = json.loads((HERE.parent / "schema/automation.schema.json").read_bytes())
        Draft202012Validator.check_schema(schema)
        validator = Draft202012Validator(schema)
    if args.trace_exec:
        args.trace_exec = args.trace_exec.resolve(strict=True)
    rows, checks, variants = [], [], []
    report = dict(format="cx.fmt-ninja-differential/1", ok=False, sourceReference=str(reference_json),
                  sourceReferenceSha256=sha(reference_json), archiveSha256=pin["sha256"],
                  originalRoot=str(original_root), work=str(work), cxSha256=sha(cx),
                  scope="Selected generated Ninja snapshot only; compare with already-built original Ninja and CMake->CX products. Original inputs/products are read-only. No generator/input freshness, whole-graph equivalence or staging authorization claim.",
                  wholeGraphSemanticsVerified=False, generatorFreshnessVerified=False,
                  stagingAuthorizedByFixture=False, responses=rows, checks=checks, variants=variants)
    if args.trace_exec:
        report["maintainerStrace"] = dict(path=str(args.trace_exec), sha256=sha(args.trace_exec))

    def save():
        report.update(calls=len(rows), checkCount=len(checks))
        args.out.write_text(json.dumps(report, indent=2) + "\n")

    def check(value, label):
        assert value, label
        checks.append(label)

    def call(label, command, cwd=original, status=0, json_output=True):
        command = list(map(str, command))
        wrapped, trace = command, None
        if args.trace_exec:
            trace = work / (str(len(rows)) + ".execve.log")
            wrapped = [str(args.trace_exec), "-f", "-qq", "-s", "65535", "-e", "trace=execve", "-o", str(trace), *command]
        started = time.monotonic()
        proc = subprocess.run(wrapped, cwd=cwd, env=env, capture_output=True, text=True,
                              encoding="utf8", errors="strict", timeout=600)
        row = dict(label=label, arguments=command, actualArguments=wrapped, cwd=str(cwd),
                   incomingPATH=str(empty), exitCode=proc.returncode, stdout=proc.stdout,
                   stderr=proc.stderr, seconds=time.monotonic()-started)
        rows.append(row)
        if trace:
            text = trace.read_text()
            executables = [json.loads(m.group(1)) for m in re.finditer(r'execve\(("(?:[^"\\]|\\.)*")', text)]
            row.update(execveLog=str(trace), execveSha256=sha(trace), execve=text.splitlines(), executables=executables)
            check(not any(Path(p).name in {"cmake", "ninja", "lua", "luajit", "xmake"} for p in executables), label + " no upstream interpreter execution or attempt")
        save()
        check(proc.returncode == status, label + " exact exit status")
        if json_output:
            data = json.loads(proc.stdout)
            if validator:
                validator.validate(data)
            row["response"] = data
        else:
            data = proc.stdout
        save()
        return data

    try:
        for old in trial["variants"]:
            profile = old["profile"]
            compiled = original_root / ("reference-" + profile)
            database = compiled / "compile_commands.json"
            check(sha(database) == old["referenceDatabaseSha256"], profile + " original compile database unchanged")
            archive_name = Path(old["build"]["outputs"]["fmt"]).name
            reference_artifacts = [compiled / "format-client", compiled / "header-client",
                                   compiled / "upstream" / archive_name,
                                   *(Path(p) for p in old["build"]["outputs"].values())]
            artifact_snapshot = {str(p): sha(p) for p in reference_artifacts}
            graph = compiled / "build.ninja"
            rules = compiled / "CMakeFiles/rules.ninja"
            graph_hashes = {"build.ninja": sha(graph), "CMakeFiles/rules.ninja": sha(rules)}
            graph_lines = graph.read_text().splitlines(keepends=True)
            rule_lines = rules.read_text().splitlines(keepends=True)
            regeneration = [(i+1, line) for i, line in enumerate(graph_lines)
                            if line.startswith("build ") and ": RERUN_CMAKE" in line]
            rule_start = next(i for i, line in enumerate(rule_lines) if line.strip() == "rule RERUN_CMAKE")
            rule_end = next((i for i in range(rule_start+1, len(rule_lines)) if not rule_lines[i].startswith((" ", "\t"))), len(rule_lines))
            constraint = dict(kind="unrepresented-manifest-regeneration", rule="RERUN_CMAKE",
                              ruleOrigin=dict(file="$build/CMakeFiles/rules.ninja", line=rule_start+1, column=1),
                              ruleText="".join(rule_lines[rule_start:rule_end]),
                              edges=[dict(file="$build/build.ninja", line=n, column=1, text=text) for n, text in regeneration],
                              freshnessVerified=False, commandExecuted=False,
                              boundary="Producer input list includes CMake modules outside declared source/build roots. These files are not opened or implicitly authorized. Refresh with the original configuration producer and recapture for a new snapshot; this test does not implement or approve that refresh.")
            check(len(regeneration) == 1 and "generator = 1" in constraint["ruleText"], profile + " original implicit manifest refresh preserved as an unrepresented constraint")
            sidecar = work / (profile + ".unrepresented-constraints.json")
            sidecar.write_text(json.dumps(constraint, indent=2) + "\n")
            options = ["ninja", "--from-build", compiled, "--config", profile,
                       "--target", "format-client", "--target", "header-client"]
            parsed = call(profile + "-parse", [cx, "migrate", *options, "--json"])
            check(all(parsed["buildInputs"].get(name) == digest for name, digest in graph_hashes.items()), profile + " byte-bound actual build.ninja and included rules.ninja")
            producer = parsed["generatorConstraints"]
            check(len(producer) == 1 and producer[0]["kind"] == "manifest-regeneration" and
                  producer[0]["rule"] == "RERUN_CMAKE" and producer[0]["freshness"] == "unverified" and
                  producer[0]["origin"] == {key: constraint["edges"][0][key] for key in ("file", "line", "column")} and
                  producer[0]["ruleOrigin"] == constraint["ruleOrigin"] and
                  producer[0]["manifestInputs"] == {"$build/"+name: digest for name, digest in graph_hashes.items()} and
                  producer[0]["represented"] is False and producer[0]["executed"] is False,
                  profile + " exact manifest producer constraint is preserved in product IR")
            check(all(item["read"] is False and item["observation"] == "unobserved"
                      for item in producer[0]["inputs"] if item["boundary"] == "outside"),
                  profile + " external producer inputs remain unobserved")
            targets = {t["name"]: t for t in parsed["builds"][0]["configs"][0]["targets"]}
            libraries = [name for name, t in targets.items() if t["config"]["native"]["kind"] == "static"]
            check(len(libraries) == 1 and set(targets) == set(libraries) | {"format-client", "header-client"}, profile + " exact selected executable/archive closure")
            library = libraries[0]
            mapping = {library: "fmt", "format-client": "format-client", "header-client": "header-client"}
            candidate = work / ("candidate-" + profile)
            call(profile + "-emit", [cx, "migrate", *options, "--out", candidate, "--json"])
            call(profile + "-diff", [cx, "migrate", "diff", candidate, "--from-build", compiled, "--json"])
            built = call(profile + "-build", [cx, "build", "--workspace", "--offline", "-j2", "--json",
                                               *(("--release",) if profile == "Release" else ())], candidate)
            expected_count = 4 if old["FMT_OS"] else 3
            check(built["compiled"] == expected_count and built["cached"] == 0, profile + " cold physical source compilations")
            expected_flags = old["targetSourceFlags"]
            actual_flags, sources = {}, {}
            for unit in built["units"]:
                source = Path(unit["source"]).relative_to(candidate).as_posix()
                key = mapping[unit["group"]] + ":" + source
                check(key not in actual_flags, profile + " unique compilation context " + key)
                actual_flags[key] = selected_flags(unit, candidate)
                sources[key] = unit["sourceSha256"]
            check(actual_flags == expected_flags, profile + " Ninja->CX versus CMake->CX all target/source flags, definitions and includes")
            expected_sources = {u["group"] + ":" + Path(u["source"]).relative_to(Path(old["build"]["units"][0]["directory"])).as_posix(): u["sourceSha256"] for u in old["build"]["units"]}
            check(sources == expected_sources, profile + " every actual compiler main source byte matches CMake->CX")
            check(built["compiler"] == old["build"]["compiler"], profile + " same selected compiler engine identities")
            check(Path(built["outputs"][library]).name == archive_name, profile + " same archive/debug postfix output name")
            check(built["linkDetails"]["format-client"]["orderedLibraries"] == [library] and
                  not built["linkDetails"]["header-client"]["orderedLibraries"], profile + " archive versus header-only link closure")
            for name in ("format-client", "header-client"):
                operands = [x for x in built["links"][name] if x == built["outputs"][library]]
                check(len(operands) == (1 if name == "format-client" else 0), profile + " actual archive operands " + name)
            def archive_sources(build, name):
                by_object = {u["object"]: Path(u["source"]).relative_to(Path(u["directory"])).as_posix() for u in build["units"]}
                return [by_object[arg] for arg in build["links"][name] if arg in by_object]
            archive_edges = [line for line in graph_lines if line.startswith("build upstream/" + archive_name + ": ")]
            assert len(archive_edges) == 1
            archive_inputs = archive_edges[0].split(": ", 1)[1].split()[1:]
            object_sources = {str((Path(row["directory"]) / row["output"]).resolve()):
                              (Path(row["directory"]) / row["file"]).resolve().relative_to(original).as_posix()
                              for row in json.loads(database.read_bytes())}
            original_archive_sources = [object_sources[str((compiled / value).resolve())] for value in archive_inputs]
            check(archive_sources(built, library) == archive_sources(old["build"], "fmt") == original_archive_sources,
                  profile + " original Ninja/CMake->CX/Ninja->CX archive object/source member order")
            products = {}
            for name in ("format-client", "header-client"):
                programs = [compiled / name, Path(old["build"]["outputs"][name]), Path(built["outputs"][name])]
                before = {str(p): sha(p) for p in programs}
                outputs = [call(profile + "-" + name + "-" + str(i), [program], program.parent, json_output=False) for i, program in enumerate(programs)]
                check(outputs == ["fmt=120201; int=0042; pi=3.14\njoin=2,4,8; hex=ff\n"] * 3,
                      profile + " " + name + " original Ninja/CMake->CX/Ninja->CX normal format behavior")
                check(before == {str(p): sha(p) for p in programs}, profile + " immutable reference/client programs " + name)
                products[name] = before
            unsupported = []
            for target in ("build.ninja", "rebuild_cache"):
                failed = call(profile + "-reject-" + target, [cx, "migrate", "ninja", "--from-build", compiled,
                              "--config", profile, "--target", target, "--json"], status=1)
                diagnostic = failed["diagnostics"][0]
                check(diagnostic["file"] == "$build/build.ninja" and diagnostic["line"] > 0 and diagnostic["column"] > 0,
                      profile + " unsupported original generator/utility has physical source position " + target)
                unsupported.append(failed)
            check(graph_hashes == {"build.ninja": sha(graph), "CMakeFiles/rules.ninja": sha(rules)} and
                  sha(database) == old["referenceDatabaseSha256"], profile + " original generated graph/database unchanged")
            check(artifact_snapshot == {str(p): sha(p) for p in reference_artifacts},
                  profile + " all original Ninja/CMake->CX archives and programs unchanged")
            variants.append(dict(profile=profile, artifactGroupMapping=mapping, graphInputs=graph_hashes,
                                 unrepresentedConstraint=constraint, constraintSidecar=dict(path=str(sidecar), sha256=sha(sidecar)),
                                 flags=actual_flags, build=built, referenceProducts=products,
                                 originalArchiveSources=original_archive_sources,
                                 immutableReferenceArtifacts=artifact_snapshot, unsupported=unsupported))
        check(inventory(original) == before_source and inventory(original / "upstream") == pinned_files,
              "all pinned upstream and outer reference sources unchanged")
        check(sha(reference_json) == report["sourceReferenceSha256"] and sha(cx) == report["cxSha256"], "CMake receipt and selected CX unchanged")
        report.update(ok=True, validatedJsonResponses=sum("response" in row for row in rows),
                      translationUnitPairs=7, execEvidenceCaptured=bool(args.trace_exec))
    except Exception as error:
        report["failure"] = str(error)
        raise
    finally:
        save()
    print(json.dumps(dict(ok=True, calls=len(rows), checks=len(checks), profiles=len(variants))))


if __name__ == "__main__":
    main()
