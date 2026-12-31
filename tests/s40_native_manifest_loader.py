#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Build and run the CX manifest loader with an installed Native Linux SDK."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import subprocess
import tomllib


ROOT = Path(__file__).resolve().parents[1]
REGEX = ["support/cx/regex/linear_compile.cpp", "support/cx/regex/linear_execute.cpp"]
OVERLAY = "tests/native_manifest_overlay_schema.cpp"
CLI = "tests/manifest_loader_cli.cpp"
TEST = "tests/manifest_pattern_unit.cpp"
PROJECT = "tests/project_package_cli.cpp"
POLICY = "tests/native_language_policy.cpp"
CONFIG = "tests/config_command_cli.cpp"
CONFIG_UNITS = ["src/" + name + ".cpp" for name in ("config", "arguments", "programs", "codec", "content_hash")]
PACKAGE_UNITS = ["src/" + name + ".cpp" for name in (
    "project", "feature_catalog", "config_patterns", "pattern_diagnostics", "config_conditional",
    "config_pattern_conditions", "native_patterns", "diagnostic_patterns", "workspace_patterns")]


def require(ok, message):
    if not ok:
        raise AssertionError(message)


def digest(file):
    return hashlib.sha256(file.read_bytes()).hexdigest()


def verify_inputs(record, embedded_schema=None):
    """Reopen the actual SDK, project and resource bytes reported by CXC."""
    rows = record["inputs"]
    # Relative include spellings may denote the same physical file.
    # Check every path, but count its contribution only once per identity.
    physical = {(row["device"], row["inode"]): row["bytes"] for row in rows}
    require(record["inputIdentities"] == len(physical) > 0 and
            record["inputBytes"] == sum(physical.values()), ("input totals", record["source"]))
    require(any(row["path"] == record["source"] for row in rows), "source absent from inputs")
    for row in rows:
        path = Path(row["path"])
        stat = path.stat()
        require((stat.st_dev, stat.st_ino, stat.st_size, digest(path)) ==
                (row["device"], row["inode"], row["bytes"], row["sha256"]), path)
    if embedded_schema is not None:
        require(record["resourceEmbed"] and record["complete"] and record["cacheable"]
                and not record["volatileTime"], "embedded schema must be cacheable")
        indices = record["resourceInputs"]
        require(len(indices) == 1 and type(indices[0]) is int and 0 <= indices[0] < len(rows),
                "expected one embedded schema resource")
        actual = Path(rows[indices[0]]["path"])
        require(actual.resolve(strict=True) == embedded_schema.resolve(strict=True), "wrong embedded schema")


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--sdk", required=True, type=Path)
    ap.add_argument("--output", required=True, type=Path, help="fresh output directory")
    ap.add_argument("--runner", type=Path, help="optional cross-host launcher with shared absolute paths")
    ap.add_argument("--project", action="store_true", help="also build package evaluation and language policy")
    ap.add_argument("--config", action="store_true", help="also build project config with its registered CLI fields")
    args = ap.parse_args()
    if args.config:
        args.project = True
    sdk = args.sdk.resolve(strict=True)
    out = args.output.resolve()
    out.mkdir()
    runner = [args.runner.resolve(strict=True)] if args.runner else []
    target_env = dict(os.environ)
    for key in ("CX_CXX", "CX_SCANNER", "GCC_EXEC_PREFIX", "COMPILER_PATH", "CPATH",
                "C_INCLUDE_PATH", "CPLUS_INCLUDE_PATH", "LIBRARY_PATH", "LD_LIBRARY_PATH"):
        target_env.pop(key, None)
    if not runner:
        target_env["PATH"] = str(sdk / "bin")
    target_env.update(LC_ALL="C", NO_COLOR="1")
    package = ROOT / "packages/cx-native-manifest-overlay-test/cx.toml"
    cfg = tomllib.loads(package.read_text())["native"]
    units = cfg["sources"]
    require(len(set(units)) == len(units), "duplicate unit")
    # The package also lists the system and nonce providers. The manifest
    # API uses neither. This target measures the callable loader closure.
    for name in (OVERLAY, "src/system.cpp", "src/system_primitives.cpp"):
        units.remove(name)
    require(set(REGEX + ["src/manifest.cpp", "src/manifest_parse.cpp", "src/manifest_locations.cpp",
                         "src/toml.cpp", "src/cxfmt.cpp", "src/cxfmt_toml.cpp"]) <= set(units), units)
    require("CX_EMBED_SCHEMA" in cfg["common"]["defines"], "package schema declaration changed")
    # Reproduce CMake configure_file(... @ONLY) to obtain a second compile
    # using a generated header. Both paths must account for the actual input.
    schema = ROOT / "schema/cx.schema.json"
    header = out / "schema.hpp"
    template = (ROOT / "src/schema.hpp.in").read_bytes()
    require(template.count(b"@CX_SCHEMA@") == 1, "schema template changed")
    header.write_bytes(template.replace(b"@CX_SCHEMA@", schema.read_bytes()))
    flags = [sdk / "bin/cxc", "--backend=native", "--target=linux", "--compile-device=cpu", "-std=c++29",
             "--sysroot=" + str(sdk / "sysroot"), "--sdk-component=freestanding-runtime", "-ffreestanding",
             "-nostdinc", "-nostdinc++", "-O0", "-I", out]
    for inc in cfg["common"]["includes"]:
        flags += ["-I", ROOT / inc]

    def command(*argv):
        subprocess.run([*runner, *argv], check=True, cwd=out, env=target_env, timeout=180)

    def compile_unit(unit, embed=False):
        key = Path(unit).stem + ("-embed" if embed else "")
        print(key, flush=True)
        deps = out / (key + ".dependencies.json")
        diag = out / (key + ".diagnostics.json")
        obj = out / (key + ".o")
        source = ROOT / unit
        command(*flags, *(["-DCX_EMBED_SCHEMA"] if embed else []),
                "--dependency-facts=" + str(deps), "--diagnostic-facts=" + str(diag),
                "-c", source, "-o", obj)
        d = json.loads(deps.read_bytes())
        e = json.loads(diag.read_bytes())
        inputs = {Path(i["path"]) for i in d["inputs"]}
        require(d["source"] == e["source"] == str(source)
                and d["accepted"] and d["safety"] == "ordinary-native"
                and d["target"] == "linux-x64" and d["cxxEdition"] == 29
                and d["objectBytes"] == obj.stat().st_size > 0
                and not any("toml++" in p.parts for p in inputs), unit)
        require(e["accepted"] and e["complete"] and e["diagnosticCount"] == e["omittedDiagnostics"] == 0, unit)
        verify_inputs(d, schema if embed else None)
        if not embed:
            require(d["complete"], unit)
            if unit == "src/content_hash.cpp":
                require(any(p.name == "content_sha256.hpp" and p.is_relative_to(sdk) for p in inputs),
                        "SHA-256 provider must come from the installation")
            if unit == "src/manifest.cpp":
                require(header in inputs, "configured schema header is missing")
        return obj

    production = list(units)
    drivers = [OVERLAY, CLI, TEST]
    if args.project:
        production.extend(PACKAGE_UNITS)
        drivers.extend((PROJECT, POLICY))
        if args.config:
            production.extend(CONFIG_UNITS)
            drivers.append(CONFIG)
        for name in ("cx", "cx-editor-runtime"):
            manifest = ROOT / "packages" / name / "cx.toml"
            sources = tomllib.loads(manifest.read_text())["native"]["sources"]
            require(all(sources.count(path) == 1 for path in production), name)
    require(len({Path(path).stem for path in production + drivers}) == len(production + drivers),
            "duplicate object name")
    objects = {unit: compile_unit(unit) for unit in production + drivers}
    embedded = compile_unit("src/manifest.cpp", True)
    summary = {"sdkDriver": digest(sdk / "bin/cxc"), "schema": digest(schema), "package": digest(package),
               "productionUnits": len(production), "drivers": len(drivers), "images": {}}

    def link(name, providers, embed=False, run=True):
        binary = out / name
        facts = out / (name + ".link.json")
        inputs = [embedded if embed and item == "src/manifest.cpp" else objects[item] for item in providers]
        command(*flags, "--linker=cxclinker", "--link-facts", facts, *inputs, "-o", binary)
        proof = json.loads(facts.read_bytes())["proof"]
        require(proof["accepted"] and proof["validatedInputs"] and proof["validatedImage"]
                and proof["linker"] == "cxclinker" and proof["executableBytes"] == binary.stat().st_size, name)
        if run:
            command(binary)
        summary["images"][name] = {"bytes": binary.stat().st_size, "sha256": digest(binary),
                                   "inputs": len(inputs), "ran": run}

    link("manifest_pattern_unit", REGEX + [TEST])
    link("native_manifest_overlay_schema", units + [OVERLAY])
    link("native_manifest_overlay_embed", units + [OVERLAY], embed=True)
    link("manifest_loader_cli", units + [CLI], run=False)
    if args.project:
        link("native_language_policy", [POLICY])
        link("project_package_cli", units + PACKAGE_UNITS + [PROJECT], run=False)
    if args.config:
        link("config_command_cli", production + [CONFIG], run=False)
    (out / "loader-build.json").write_text(json.dumps(summary, indent=2) + "\n")
    print(json.dumps(summary))


if __name__ == "__main__":
    main()
