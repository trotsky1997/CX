#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Compare the Native project config handler and its CLI fields to a hosted Linux build."""
import argparse
from collections import Counter
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import tomllib

from cx_s40_project_package_compare import hosted_units
from s40_native_manifest_loader import ROOT, CONFIG, CONFIG_UNITS, digest, require


def reference(out, build, source):
    binary = out / "hosted"
    units = hosted_units(source) + [name for name in CONFIG_UNITS if (source / name).is_file()]
    units.append("src/digest.cpp")
    if not (source / "src/content_hash.cpp").exists():
        units.append("src/output.cpp")
    # A prior checkout has the bindings inside main. Compile the harness
    # with today's extracted fields and the reference checkout's own headers.
    shutil.copyfile(ROOT / "src/config_options.hpp", out / "config_options.hpp")
    subprocess.run([os.environ.get("CXX", "g++"), "-std=c++23", "-ffunction-sections", "-fdata-sections",
                    '-DCX_VERSION="0.1.0-dev"', "-I", build, "-I", source / "src", "-I", source / "support",
                    "-I", out, "-isystem", source / "third_party/include", *(source / name for name in units),
                    ROOT / CONFIG, "-Wl,--gc-sections", "-lcrypto", "-o", binary], check=True)
    return binary


def check_data(data, config, name):
    settings = json.dumps(config, sort_keys=True, separators=(",", ":"), ensure_ascii=False).encode()
    require(data["status"] == "valid" and data["packages"] == [{"name": config["name"], "alias": name,
            "cpp": config["cpp"], "configSha256": hashlib.sha256(settings).hexdigest()}], data)


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--build", required=True, type=Path, help="s40_native_manifest_loader.py --config output")
    ap.add_argument("--output", required=True, type=Path, help="fresh output directory")
    ap.add_argument("--runner", type=Path, help="optional cross-host launcher preserving absolute paths")
    ap.add_argument("--project", type=Path, default=ROOT, help="CX source tree for the root checks")
    ref = ap.add_mutually_exclusive_group()
    ref.add_argument("--reference", type=Path, help="hosted config_command_cli binary")
    ref.add_argument("--source", type=Path, default=ROOT, help="checkout to build the hosted reference from")
    args = ap.parse_args()
    build = args.build.resolve(strict=True)
    out = args.output.resolve()
    out.mkdir()
    runner = [args.runner.resolve(strict=True)] if args.runner else []
    binary = build / "config_command_cli"
    record = json.loads((build / "loader-build.json").read_bytes())
    require(record["images"][binary.name]["sha256"] == digest(binary)
            and record["schema"] == digest(ROOT / "schema/cx.schema.json"), "config build mismatch")
    host = args.reference.resolve(strict=True) if args.reference else reference(out, build, args.source.resolve())
    stats = {}

    def compare(label, folder, *flags, status=0, diagnostic=None):
        results = []
        command = [folder, *flags]
        if "--target" not in flags and "--toml" not in flags:
            command += ["--target", "linux-x64"]
        for name, driver in (("host", [host]), ("native", [*runner, binary])):
            proc = subprocess.run([*driver, *command], cwd=ROOT, capture_output=True, timeout=240)
            for stream in ("stdout", "stderr"):
                (out / (label + "-" + name + "." + stream)).write_bytes(getattr(proc, stream))
            require(proc.returncode == status, (label, name, proc.returncode, proc.stderr[:360], proc.stdout[:360]))
            stdout = proc.stdout
            if "--check" in flags and "--json" in flags and not proc.stderr:
                data = json.loads(stdout)
                elapsed = data["work"].pop("elapsedNs")
                require(data["format"] == "cx-config-check/1" and type(elapsed) is int and elapsed >= 0, data)
                if diagnostic:
                    require(data["status"] == "invalid" and data["diagnostics"][0]["code"] == diagnostic, data)
                stdout = json.dumps(data, sort_keys=True).encode()
            results.append((stdout, proc.stderr))
        require(results[0] == results[1], (label, str(results[0])[:220], str(results[1])[:220]))
        stdout, stderr = results[0]
        require(bool(stderr) == bool(status and not diagnostic) and bool(stdout) != bool(stderr), label)
        stats[label] = {"flags": flags, "status": status, "outputSha256": hashlib.sha256(stdout + stderr).hexdigest()}
        print(label, status, flush=True)
        if stderr:
            return stderr.decode()
        if "--toml" in flags:
            return tomllib.loads(stdout.decode())
        if "--json" in flags or ("--check" not in flags and "--explain" not in flags):
            return json.loads(stdout)
        return stdout.decode()

    root = args.project.resolve(strict=True)
    workspace = tomllib.loads((root / "cx.toml").read_text())["workspace"]
    native = tomllib.loads((root / "packages/cx/cx.toml").read_text())["native"]
    cfg = compare("root", root)
    require(cfg["native"]["sources"] == native["sources"], "different production source set")
    result = compare("root-check", root, "--check", "--json")
    check_data(result, cfg, "cx")
    require(result["work"]["workspaceAliases"] == len(workspace["members"]), result)
    origin = compare("cpp-origin", root, "--explain", "cpp", "--json")
    require(origin["value"] == 29 and {d["kind"] for d in origin["definitions"]} >=
            {"package", "default", "constraint"}, origin)
    authored = compare("root-toml", root, "--workspace", "--toml")
    require(authored["workspace"]["members"] == workspace["members"], "different authored member list")
    if len(workspace["members"]) >= 128:
        result = compare("workspace-budget", root, "--workspace", "--check", "--json",
                         status=1, diagnostic="project-budget")
        require(result["work"]["manifestFiles"] == 128 and result["work"]["manifestReads"] == 128, result)

    with tempfile.TemporaryDirectory(dir=out) as tmp:
        project = Path(tmp)
        (project / "cx.toml").write_text("""
[workspace]
default="demo"
[workspace.members]
demo="demo"
other="other"
[experiments.speed.features]
fast=true
""")
        demo = project / "demo"
        other = project / "other"
        (demo / "apps").mkdir(parents=True)
        (demo / "apps/Run_1.cpp").touch()
        other.mkdir()
        (other / "cx.toml").write_text('[package]\nname="other"\ncpp=23\n')
        specification = """[package]
name="demo"
cpp=26
[features]
fast=false
[feature.fast.requires]
contracts=true
"""
        manifest = demo / "cx.toml"
        manifest.write_text(specification)
        before = digest(manifest)
        chosen = compare("settings", project, "--feature", "fast", "--cpp", "26")
        enabled = compare("enabled", project, "--experiment", "speed", "--json")
        require(chosen == enabled and chosen["requires"]["contracts"], chosen)
        check_data(compare("check", project, "--feature", "fast", "--check", "--json"), chosen, "demo")
        require(compare("workspace", project, "--workspace", "--check") == "Valid  2 package(s) on linux-x64\n",
                "workspace check text")
        require(compare("member", project, "-p", "other")["name"] == "other", "wrong selection")
        require(compare("toml", project, "--toml") == tomllib.loads(specification), "authored manifest changed")
        origin = compare("flag", project, "--feature", "fast=false", "--explain", "features.fast", "--json")
        require(origin["value"] is False and any(d.get("option") == "--feature fast=false"
                and d["matchesValue"] for d in origin["definitions"]), origin)
        text = compare("explanation", project, "--explain", '"package"."cpp"')
        require(text.startswith("package.cpp = 26  (demo, linux-x64)") and "demo/cx.toml:3:" in text, text)
        compare("line-break", project, "--explain", "package.\rcpp", status=1)
        compare("flag-conflict", project, "--toml", "--json", status=108)
        compare("workspace-selector", project, "--workspace", "-p", "other", "--check", "--json",
                status=1, diagnostic="config")
        compare("bad-feature", project, "--feature", "unknown", "--check", "--json", status=1, diagnostic="feature")
        require(digest(manifest) == before, "config changed the manifest")
        for i, name in enumerate(("bad..cpp", "-first.cpp", "a" * 81 + ".cpp", "项目.cpp")):
            file = demo / "apps" / name
            file.touch()
            compare("bad-name-" + str(i), project, "--check", "--json", status=1, diagnostic="entry")
            file.unlink()
        long_name = demo / "apps" / ("a" * 80 + ".cpp")
        long_name.touch()
        compare("valid-long-name", project, "--check", "--json")
        (demo / "apps/linked.cpp").symlink_to(long_name)
        compare("linked", project, "--check", "--json", status=1, diagnostic="path")
        manifest.write_text('[package]\nname="demo"\ncpp=42\n')
        located = compare("invalid", project, "--check", "--json", status=1, diagnostic="toml")
        require(located["diagnostics"][0].get("line") == 3, located)
    report = {"reference": digest(host), "native": digest(binary), "results": stats}
    (out / "config-comparison.json").write_text(json.dumps(report, indent=2, sort_keys=True) + "\n")
    print(len(stats), dict(Counter(item["status"] for item in stats.values())))


if __name__ == "__main__":
    main()
