#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Run ordinary Native Linux compile probes for CX's selected workspace packages.

This is a diagnostic action inventory. It never promotes individual objects to
a successful build, link, installed product or self-host claim.
"""
import argparse
from collections import Counter
import json
import os
from pathlib import Path
import re
import shlex
import struct
import subprocess
import tomllib

from s40_native_manifest_loader import ROOT, require, digest, verify_inputs
from s40_native_cx_bootstrap_attempt import project_include_arguments, source_rows
from native_bootstrap_evidence import ordinary_language_arguments


MODULE = re.compile(r"^\s*(?:export\s+)?(module|import)\s+([A-Za-z_][\w.]*)\s*;\s*(?://.*)?$", re.MULTILINE)


def packages(source, project, run, out):
    """Resolve selected package declarations with the actual CXC-built project reader."""
    workspace = tomllib.loads((source / "cx.toml").read_text())["workspace"]
    pending = ["cx"]
    models = {}
    while pending:
        folders = [source / workspace["members"][name] for name in pending]
        p = run([project, "--target", "linux-x64", *folders])
        require(p.returncode == 0 and not p.stderr, (p.returncode, p.stderr[:300], p.stdout[:300]))
        rows = [json.loads(line) for line in p.stdout.splitlines()]
        require([r["path"] for r in rows] == list(map(str, folders)), "package selector mismatch")
        children = set()
        for name, row in zip(pending, rows):
            result = row["result"]
            require(result["current"] == result["member"] == name and result["members"] == workspace["members"],
                    f"wrong workspace for {name}")
            cfg = result["configuration"]
            require(not any(cfg.get(key) for key in ("buildDependencies", "generate", "privateDependencies")),
                    f"{name} requires an expanded build plan")
            for child, declaration in cfg["dependencies"].items():
                require(declaration == "workspace" and child in workspace["members"], (name, child))
                children.add(child)
            models[name] = cfg
        pending = sorted(children.difference(models))
    (out / "packages.json").write_text(json.dumps(models, indent=2) + "\n")
    return models


def inventory(source, models, extra=()):
    actions = []
    providers = {}
    for name, cfg in models.items():
        native = cfg["native"]
        common = native["common"]
        target = native.get("target", {}).get("linux-x64", {})
        require(not target.keys() - {"link"}, f"unhandled Linux override for {name}")
        require(not common.keys() - {"includes", "defines", "flags"}, f"unhandled common flags for {name}")
        require(set(common.get("flags", [])) <= {"-Wall", "-Wextra", "-Wpedantic"}, f"inspect flags for {name}")
        options = [*common.get("flags", []), *("-D" + define for define in common.get("defines", [])),
                   *map(str, project_include_arguments(source, common)), *("-I" + str(path) for path in extra)]
        public = native.get("moduleInterfaces", {})
        seen = set()
        for row in source_rows(source, name, cfg):
            path = Path(row["source"])
            require(row["present"] and path.suffix in (".cpp", ".cppm"), row["id"])
            relative = path.relative_to(source).as_posix()
            declarations = MODULE.findall(path.read_text())
            own = [module for kind, module in declarations if kind == "module"]
            imports = [module for kind, module in declarations if kind == "import"]
            require(len(own) == int(relative in public) and (path.suffix == ".cppm") == bool(own), row["id"])
            row.update(index=len(actions), relative=relative, sha256=digest(path), edition=cfg["cpp"],
                       options=list(options), requirements=cfg.get("requires", {}), provides=own, imports=imports)
            actions.append(row)
            if own:
                require(public[relative] == "PUBLIC" and own[0] not in providers, row["id"])
                providers[own[0]] = row
                seen.add(own[0])
        require(set(cfg.get("exports", [])) == seen and len(public) == len(seen)
                and (not public or native.get("modules")), name)
    for row in actions:
        allowed = {row["target"], *models[row["target"]]["dependencies"]}
        for imported in row["imports"]:
            require(imported in providers and providers[imported]["target"] in allowed, (row["id"], imported))
    # Only literal source declarations seed the order. A successful P1689
    # scan must agree before a provider can be used by another action.
    ordered = []
    active = set()
    emitted = set()

    def visit(module):
        if module in emitted:
            return
        require(module not in active, f"module cycle at {module}")
        active.add(module)
        for child in providers[module]["imports"]:
            visit(child)
        active.remove(module)
        emitted.add(module)
        ordered.append(providers[module])

    for module in providers:
        visit(module)
    return ordered + [row for row in actions if not row["provides"]]


def module_arguments(row, folder, bmi):
    if not row["provides"] and not row["imports"]:
        return []
    flags = ["--module-ordinary"]
    if row["provides"]:
        flags += ["--module-provider=" + row["provides"][0], "--module-bmi=" + str(folder / "module.bmi"),
                  "--module-facts=" + str(folder / "provider.json")]
    else:
        flags.append("--module-import-facts=" + str(folder / "imports.json"))
    flags += ["--module-import=" + name + "=" + str(bmi[name]["path"]) for name in row["imports"]]
    return flags


def check_module(row, folder, bmi):
    provider = bool(row["provides"])
    facts = json.loads((folder / ("provider.json" if provider else "imports.json")).read_bytes())
    require(facts["schema"] == "cxc.native-ordinary-module.v1" and facts["accepted"] is True
            and facts["validatedBmi"] is True and facts["target"] == "linux-x64"
            and facts["kind"] == ("provider" if provider else "importer")
            and facts["source"] == row["source"] and facts["cxxEdition"] == row["edition"]
            and facts["object"] == str(folder / "unit.o")
            and facts["objectBytes"] == (folder / "unit.o").stat().st_size, row["id"])
    imports = facts["imports"]
    require(sorted(item["name"] for item in imports) == sorted(row["imports"]), row["id"])
    for item in imports:
        original = bmi[item["name"]]
        path = original["path"]
        require(item["bmi"] == str(path) and not path.is_symlink() and item["bmiBytes"] == path.stat().st_size
                and digest(path) == original["sha256"], "module import identity differs for " + item["name"])
    if provider:
        path = folder / "module.bmi"
        require(facts["module"] == row["provides"][0] and facts["bmi"] == str(path) and not path.is_symlink()
                and path.stat().st_size == facts["bmiBytes"] > 0, row["id"])
        record = {"path": str(path), "sha256": digest(path)}
        (folder / "bmi-identity.json").write_text(json.dumps(record) + "\n")
        return {"path": path, "sha256": record["sha256"]}


def outcomes(previous):
    states = {}
    for line in previous.read_bytes().splitlines():
        record = json.loads(line)
        name = record["id"]
        require(name not in states, f"duplicate prior outcome {name}")
        states[name] = record["status"]
    return states


def select_actions(rows, wanted, modules_only, completed):
    """Include all transitive module providers even on a targeted retry."""
    require(wanted <= {row["relative"] for row in rows}, "unselected unit")
    selected = [r for r in rows if (not wanted or r["relative"] in wanted)
                and (not modules_only or r["provides"]) and r["id"] not in completed]
    require(selected, "no selected actions")
    needed = {module for r in selected for module in r["imports"]}
    for row in reversed(rows):
        if needed.intersection(row["provides"]):
            needed.update(row["imports"])
    selected_ids = {r["id"] for r in selected}
    return [r for r in rows if r["id"] in selected_ids or needed.intersection(r["provides"])]


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--sdk", required=True, type=Path)
    ap.add_argument("--build", required=True, type=Path, help="s40_native_manifest_loader.py --project output")
    ap.add_argument("--source", type=Path, default=ROOT)
    ap.add_argument("--output", required=True, type=Path, help="fresh directory outside the source tree")
    ap.add_argument("--runner", type=Path, help="optional cross-host launcher with shared absolute paths")
    ap.add_argument("--external-include", type=Path, action="append", default=[],
                    help="extra C library header root for scanning and compilation, repeatable")
    ap.add_argument("--native-system-abi", action="store_true",
                    help="apply production S40 ABI and language flags in all scans and compiles")
    ap.add_argument("--phase", choices=("inventory", "modules", "all"), default="all")
    ap.add_argument("--unit", action="append", help="specific source-relative path, repeatable")
    ap.add_argument("--prior-outcomes", type=Path,
                    help="schedule previous failures first using an earlier outcomes.jsonl")
    ap.add_argument("--retry-only", action="store_true",
                    help="select failed, incomplete and new actions plus their module providers")
    ap.add_argument("--batch", type=int, default=12, help="maximum commands per shell invocation")
    ap.add_argument("--jobs", type=int, choices=(1, 2), default=2, help="maximum simultaneous compiler processes")
    args = ap.parse_args()
    if args.retry_only and (not args.prior_outcomes or args.phase == "inventory"):
        ap.error("--retry-only requires --prior-outcomes and a compile phase")
    source = args.source.resolve(strict=True)
    sdk = args.sdk.resolve(strict=True)
    extra = [path.resolve(strict=True) for path in args.external_include]
    require(all(path.is_dir() for path in extra), "invalid external header directory")
    build = args.build.resolve(strict=True)
    out = args.output.resolve()
    require(not out.is_relative_to(source) and 1 <= args.batch <= 48, "output location or batch size")
    out.mkdir()
    runner = [args.runner.resolve(strict=True)] if args.runner else []
    environment = dict(os.environ)
    for key in ("CX_CXX", "CX_SCANNER", "GCC_EXEC_PREFIX", "COMPILER_PATH", "CPATH",
                "C_INCLUDE_PATH", "CPLUS_INCLUDE_PATH", "LIBRARY_PATH", "LD_LIBRARY_PATH"):
        environment.pop(key, None)
    environment.update(LC_ALL="C", NO_COLOR="1")

    def run(command, timeout=300):
        return subprocess.run([*runner, *command], cwd=source, capture_output=True,
                              env=environment, timeout=timeout)

    driver = sdk / "bin/cxc"
    project = build / "project_package_cli"
    loader = json.loads((build / "loader-build.json").read_bytes())
    require(loader["schema"] == digest(source / "schema/cx.schema.json")
            and loader["images"][project.name]["sha256"] == digest(project)
            and loader["sdkDriver"] == digest(driver), "project loader or SDK identity mismatch")
    models = packages(source, project, run, out)
    rows = inventory(source, models, extra)
    if args.native_system_abi:
        for row in rows:
            row["options"][:0] = ordinary_language_arguments(row["requirements"])
    manifest = {"kind": "ordinary-native-diagnostic-actions", "fullProductAccepted": False,
                "sdkDriver": digest(driver), "projectReader": digest(project),
                "packages": len(models), "actions": rows, "jobs": args.jobs, "batch": args.batch}
    if extra:
        manifest["externalIncludes"] = list(map(str, extra))
    if args.native_system_abi:
        manifest["nativeSystemAbi"] = True
    (out / "inventory.json").write_text(json.dumps(manifest, indent=2) + "\n")
    print("packages", len(models), "actions", len(rows), "providers", sum(bool(r["provides"]) for r in rows),
          "imports", sum(len(r["imports"]) for r in rows), flush=True)
    if args.phase == "inventory":
        return 0
    states = outcomes(args.prior_outcomes) if args.prior_outcomes else {}
    completed = {name for name, status in states.items() if status == "compiled"}
    selected = select_actions(rows, set(args.unit or []), args.phase == "modules",
                              completed if args.retry_only else set())
    work = out / "actions"
    work.mkdir()
    bmi = {}
    summary = Counter()

    def folder(row):
        return work / (str(row["index"]).zfill(4) + "-" + Path(row["relative"]).name)

    def common(row):
        return [str(driver), "--backend=native", "--target=linux", "--compile-device=cpu",
                "-std=c++" + str(row["edition"]), "--sysroot=" + str(sdk / "sysroot"),
                "--sdk-component=freestanding-runtime", "-ffreestanding", "-nostdinc", "-nostdinc++",
                "-O0", *row["options"]]

    def export(row, status, detail=""):
        summary[status] += 1
        with (out / "outcomes.jsonl").open("a") as f:
            f.write(json.dumps({"id": row["id"], "index": row["index"], "status": status, "detail": detail}) + "\n")

    def scan(row):
        d = folder(row)
        d.mkdir()
        dep = d / "p1689.json"
        command = [*common(row), "-E", "-fdeps-format=p1689r5", "-fdeps-file=" + str(dep),
                   "-fdeps-target=" + str(d / "unit.o"), row["source"]]
        (d / "scan.json").write_text(json.dumps(command) + "\n")
        p = run(command)
        (d / "scan.stderr").write_bytes(p.stderr)
        (d / "scan.status").write_text(str(p.returncode) + "\n")
        if p.returncode:
            return False
        rule, = json.loads(dep.read_bytes())["rules"]
        return rule["primary-output"] == str(d / "unit.o") and all(
                   sorted(v["logical-name"] for v in rule.get(key, [])) == sorted(expected)
                   for key, expected in (("provides", row["provides"]), ("requires", row["imports"])))

    def compile_batch(batch):
        script = ["set -u", "cd " + shlex.quote(str(source))]
        invoked = []
        for row in batch:
            d = folder(row)
            d.mkdir(exist_ok=True)
            missing = [m for m in row["imports"] if m not in bmi]
            if missing:
                export(row, "blocked-import", ", ".join(missing))
                continue
            command = [*common(row), "--dependency-facts=" + str(d / "dependencies.json"),
                       "--diagnostic-facts=" + str(d / "diagnostics.json"), *module_arguments(row, d, bmi)]
            command += ["-c", row["source"], "-o", str(d / "unit.o")]
            (d / "compile.json").write_text(json.dumps(command) + "\n")
            script += ["(", shlex.join(command) + " >" + shlex.quote(str(d / "stdout")) +
                       " 2>" + shlex.quote(str(d / "stderr")),
                       'echo "$?" >' + shlex.quote(str(d / "status")), ") &"]
            invoked.append(row)
            if len(invoked) % args.jobs == 0:
                script.append("wait")
        if len(invoked) % args.jobs:
            script.append("wait")
        if not invoked:
            return
        commands = out / ("batch-" + str(invoked[0]["index"]) + ".sh")
        commands.write_text("\n".join(script) + "\n")
        p = run(["/bin/sh", commands], timeout=180 * len(invoked))
        require(p.returncode == 0 and not p.stderr, ("launcher", p.returncode, p.stderr[:400]))
        for row in invoked:
            d = folder(row)
            rc = int((d / "status").read_text())
            if rc:
                require(not (d / "unit.o").exists() and not (d / "module.bmi").exists(),
                        "failed action published an object or BMI: " + row["id"])
                lines = (d / "stderr").read_text(errors="replace").splitlines()
                export(row, "compile-error", lines[0] if lines else f"status {rc}")
                continue
            dep = json.loads((d / "dependencies.json").read_bytes())
            obj = d / "unit.o"
            with obj.open("rb") as stream:
                header = stream.read(20)
            require(header[:6] == b"\x7fELF\x02\x01" and struct.unpack_from("<HH", header, 16) == (1, 62)
                    and dep["accepted"] and dep["source"] == row["source"] and dep["target"] == "linux-x64"
                    and Path(dep["object"]) == obj
                    and dep["safety"] == "ordinary-native" and dep["cxxEdition"] == row["edition"]
                    and dep["objectBytes"] == obj.stat().st_size > 0
                    and digest(Path(row["source"])) == row["sha256"], row["id"])
            schema = source / "schema/cx.schema.json" if (
                row["relative"] == "src/manifest.cpp" and "-DCX_EMBED_SCHEMA" in row["options"]) else None
            verify_inputs(dep, schema)
            diag = json.loads((d / "diagnostics.json").read_bytes())
            require(diag["accepted"] and diag["source"] == row["source"] and diag["complete"], row["id"])
            if row["provides"] or row["imports"]:
                identity = check_module(row, d, bmi)
                if not row["scanMatched"]:
                    export(row, "unverified-provider" if row["provides"] else "unverified-imports", "P1689 mismatch")
                    continue
                if row["provides"] and dep["complete"]:
                    bmi[row["provides"][0]] = identity
            export(row, "compiled" if dep["complete"] else "compiled-incomplete-dependencies")

    regular = []
    for row in selected:
        if row["provides"] or row["imports"]:
            row["scanMatched"] = scan(row)
            compile_batch([row])
        else:
            regular.append(row)
    print("module actions", dict(summary), flush=True)
    if args.prior_outcomes:
        regular.sort(key=lambda row: row["id"] in completed)
    for i in range(0, len(regular), args.batch):
        compile_batch(regular[i:i + args.batch])
        print(sum(summary.values()), dict(summary), flush=True)
    report = {"selectedActions": len(selected), "results": summary, "fullProductAccepted": False}
    (out / "summary.json").write_text(json.dumps(report, indent=2) + "\n")
    return int(summary["compiled"] != len(selected))


if __name__ == "__main__":
    raise SystemExit(main())
