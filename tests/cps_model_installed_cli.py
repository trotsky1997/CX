#!/usr/bin/env python3
"""Focused actual CX Model/Core CPS install and C++23 consumer acceptance."""
import argparse
import json
from pathlib import Path
import shutil
import subprocess

parser = argparse.ArgumentParser()
parser.add_argument("--cx", required=True, type=Path)
parser.add_argument("--source", required=True, type=Path)
parser.add_argument("--workspace", required=True, type=Path)
parser.add_argument("--output", required=True, type=Path)
parser.add_argument("--reuse-build-output", type=Path, action="append", default=[],
                    help="Actual saved successful build response from this workspace; no new producer build")
parser.add_argument("--disk-reserve-gib", type=float, default=3.5)
args = parser.parse_args()
cx, source, workspace, out = (
    p.resolve() for p in (args.cx, args.source, args.workspace, args.output)
)
out.mkdir(parents=True, exist_ok=True)
reserve = int(args.disk_reserve_gib * (1024 ** 3))
if reserve < 0:
    raise RuntimeError("Disk reserve must be nonnegative")
def check_capacity():
    free = min(shutil.disk_usage(workspace).free, shutil.disk_usage(out).free)
    if free < reserve:
        raise RuntimeError("Insufficient requested disk reserve; installation acceptance pending")
check_capacity()
consumer = out / "consumer"
consumer.mkdir(exist_ok=True)
prefix = out / "installed"
if prefix.exists():
    raise RuntimeError("Select a fresh output directory; preserve the prior installation")
shutil.copyfile(source / "examples/cps-self-use/model-capnp-installed.cpp", consumer / "main.cpp")
(consumer / "cx.toml").write_text("""[package]
name = "cx-installed-model-capnp-consumer"
version = "0.1.0"
cpp = 23
license = "Apache-2.0"
[toolchain]
compiler = "cxc"
channel = "preview"
[dependencies]
core = { cps = "cx-core", descriptor = "../installed/lib/cps/cx-core/cx-core.cps", version = "0.1.0", exact = true, components = ["cx-core"], configuration = "Debug" }
model = { cps = "cx-model", descriptor = "../installed/lib/cps/cx-model/cx-model.cps", version = "0.3.0", exact = true, components = ["cx-model"], configuration = "Debug" }
[native]
kind = "app"
modules = false
sources = ["main.cpp"]
output = "installed-model-capnp"
""")

def run(label, cwd, *command):
    check_capacity()
    result = subprocess.run([str(cx), "--json", *map(str, command)],
                            cwd=cwd, text=True, capture_output=True, timeout=1800)
    (out / (label + ".json")).write_text(result.stdout)
    (out / (label + ".stderr")).write_text(result.stderr)
    if result.returncode:
        raise RuntimeError(f"{label} exited {result.returncode}; inspect captured output")
    check_capacity()
    return json.loads(result.stdout)

# Retain the exact public source mapping for two components and real Debug artifacts.
mapping = json.loads((source / "examples/cps-self-use/workspace-linux-x64.json").read_text())
names = {"cx-core", "cx-model"}
mapping["packages"] = {k: v for k, v in mapping["packages"].items() if k in names}
for package in mapping["packages"].values():
    package["configurations"] = {"Debug": package["configurations"]["Debug"]}
mapping["nativeLayout"]["packages"] = [
    p for p in mapping["nativeLayout"]["packages"] if p["package"] in names
]
for package in mapping["nativeLayout"]["packages"]:
    package["configurations"] = [c for c in package["configurations"] if c["configuration"] == "Debug"]
mapping_path = out / "focused-mapping.json"
mapping_path.write_text(json.dumps(mapping, indent=2))

# Reuse only genuine actual build responses when provided, and verify each
# required native producer still exists in the explicitly selected workspace.
# The normal branch builds actual products; neither branch fabricates a report.
def saved_response(path):
    text = path.read_text(encoding="utf-8")
    # Some actual saved build logs have ordinary progress lines before JSON.
    try:
        return json.loads(text)
    except json.JSONDecodeError:
        for line_start in (i for i, character in enumerate(text) if character == "{" and
                           (i == 0 or text[i - 1] == "\n")):
            try:
                result, _ = json.JSONDecoder().raw_decode(text[line_start:])
            except json.JSONDecodeError:
                continue
            if isinstance(result, dict) and isinstance(result.get("artifactReport"), dict):
                return result
        raise RuntimeError("Saved output does not contain a genuine build response artifactReport")

def native_report(response):
    report = response.get("artifactReport")
    if not isinstance(report, dict) or report.get("format") != "cx-build-artifacts/1" or not report.get("ok"):
        raise RuntimeError("Actual tool did not emit a successful artifactReport; installation pending")
    if Path(report["workspace"]).resolve() != workspace:
        raise RuntimeError("Build report workspace differs from explicitly selected producer workspace")
    if report.get("configuration") != "dev":
        raise RuntimeError("Only actual Debug build artifacts are selected by this focused mapping")
    return report

reports = []
if args.reuse_build_output:
    reports = [native_report(saved_response(path.resolve())) for path in args.reuse_build_output]
else:
    for package in ("cx-core", "cx-model"):
        built = run("build-" + package, workspace, "build", "--locked", "-p", package, "-j2", "--offline")
        reports.append(native_report(built))
required_artifacts = {}
for report in reports:
    for item in report.get("artifacts", []):
        name = item.get("package")
        if name not in names or item.get("role") != "target":
            continue
        if item.get("configuration") != "dev" or item.get("state") not in ("produced", "reused"):
            continue
        path = Path(item["path"])
        if path.is_file():
            required_artifacts[name] = item
if set(required_artifacts) != names:
    raise RuntimeError("Actual Core/Model producer files are missing; no installed consumer claim")
print(f"Observed reused_actual_reports={len(reports) if args.reuse_build_output else 0} "
      f"required_existing_artifacts={len(required_artifacts)}", flush=True)
report_path = out / "actual-build-reports.json"
report_path.write_text(json.dumps({"format": "cx-build-artifact-reports/1", "reports": reports}, indent=2))
exported = run("export", workspace, "interop", "cps", "export-workspace", "--from", workspace,
               "--installation", mapping_path, "--artifacts", report_path, "--destination", prefix)
if "nativeLayout" not in exported:
    raise RuntimeError("Export did not deliver a nativeLayout")
installed = run("install", workspace, "interop", "cps", "install-package", "--installation", out / "export.json",
                "--artifacts", report_path, "--destination", prefix)
if not installed.get("ok") or not installed.get("materialized"):
    raise RuntimeError("Actual installation did not materialize")
# The independent consumer declares only the installed CPS descriptors, no producer include path.
run("consumer-lock", consumer, "lock", "--offline")
result = run("consumer-run", consumer, "run", "--locked", "--offline", "-j2")
if not result.get("ok") or result.get("exitCode") != 0:
    raise RuntimeError("Installed C++23 consumer did not pass")
if "list_values=2 owning_after_release=1" not in result.get("stdout", ""):
    raise RuntimeError("Actual owning list instrumentation missing")
print(result["stdout"], end="")
