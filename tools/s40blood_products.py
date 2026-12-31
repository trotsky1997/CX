#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Replay a single archived ordinary Native census without executing any artifact."""
import argparse
from collections import Counter
import io
import json
from pathlib import Path, PurePosixPath as Posix
import posixpath
import re
import sys
import tarfile
import tomllib

if __package__:
    from . import s40blood_baseline as base
    from .s40blood_graph import lowered, primary_sample
    from .native_bootstrap_evidence import option, traced_processes
    from .native_schedule_evidence import verify_schedule
else:
    sys.path.insert(0, str(Path(__file__).resolve().parent))
    import s40blood_baseline as base
    from s40blood_graph import lowered, primary_sample
    from native_bootstrap_evidence import option, traced_processes
    from native_schedule_evidence import verify_schedule

require, parse, read, sha = base.require, base.parse, base.read, base.sha
absolute, count, valid_sha, encoded = base.absolute, base.count, base.check_sha, base.encoded
GUI = {"cx-native-gpui-scene-tests", "cx-native-gpui-state-tests", "cx-tensor-gpui-workbench-tests"}
TOOLCHAIN = "cx-native-cxc-toolchain-tests"
FIXTURE = "examples/cx-native-tests/cxc_toolchain.cpp"
FREESTANDING = ["-ffreestanding", "-nostdinc"]
FILES = {"command.json", "material.json", "proofs.tar.gz", "stdout", "stderr", "exec.trace"}
ERRORS = (OSError, KeyError, IndexError, TypeError, ValueError, AttributeError, OverflowError,
          RecursionError, EOFError, tarfile.TarError)


def same(value, expected, message):
    require(encoded(value) == encoded(expected), message)


def fingerprint(data):
    return sha(encoded(data).encode())


def directory(path):
    require(path.is_dir() and not path.is_symlink(), f"missing or indirect directory {path.name}")


def command(cx, name):
    return [cx, "test", "--package", name, "--offline", "--json", "-j", "1", "--mode",
            "ordinary-native", "--bootstrap-stage", "S40", "--compiler", "cxc", "--compile-device",
            "cpu", "--rebuild", "--impact"]


class Inputs:
    """Check project bytes and cross-product consistency of external observations."""

    def __init__(self, source, inventory):
        self.source = source.resolve(strict=True)
        self.inventory = inventory
        require(isinstance(inventory, dict) and all(absolute("/" + path) and valid_sha(digest)
                for path, digest in inventory.items()), "bad workspace fingerprint")
        self.local, self.external = {}, {}
        self.projects = base.package_list(source)
        self.members = tomllib.loads(self.file("cx.toml").decode())["workspace"]["members"]
        self.native = {}
        for name, path in self.members.items():
            manifest = tomllib.loads(self.file(str(Posix(path) / "cx.toml")).decode())
            native = manifest.get("native", {})
            linux = manifest.get("target", {}).get("linux", {}).get("native", {})
            self.native[name] = {**native, **linux}

    def file(self, name):
        path = self.source / name
        require(name in self.inventory and path.is_relative_to(self.source) and
                path.resolve(strict=True) == path,
                f"unexpected source {name}")
        data = read(path)
        require(sha(data) == self.inventory[name], f"workspace input changed {name}")
        self.local[name] = (len(data), self.inventory[name])
        return data

    def check(self, item, root, sdk, includes, stage):
        path = item["path"]
        require(isinstance(path, str) and path.startswith("/") and "\0" not in path, "invalid input path")
        # C++ includes may use ../. Never resolve a guest path on the replay host.
        p = Posix(posixpath.normpath(path))
        observed = (item["bytes"], item["sha256"])
        require(base.nonnegative(observed[0]) and valid_sha(observed[1]), "invalid compiler input")
        if p.parent == stage and p.suffix == ".bmi":
            return
        if p.is_relative_to(root):
            name = str(p.relative_to(root))
            if name not in self.local:
                self.file(name)
            require(self.local[name] == observed, f"compiler read another revision of {name}")
        else:
            require(p.is_relative_to(sdk) or any(p.is_relative_to(d) for d in includes),
                    f"unselected input {path}")
            require(self.external.setdefault(str(p), observed) == observed, "SDK or external input changed")

    def sdk_evidence(self, installation, meta):
        """Bind guest SDK names to files under a separately supplied installation."""
        directory(installation)
        root = installation.resolve(strict=True)
        guest = Posix(meta["cxc"]).parents[1]

        def exact(rel):
            path = root.joinpath(*rel.parts)
            require(not rel.is_absolute() and ".." not in rel.parts and
                    path.resolve(strict=True) == path, "indirect SDK input")
            return read(path)

        driver = sha(exact(Posix("bin/cxc")))
        require(driver == meta["cxcSha256"], "different installed compiler")
        raw = exact(Posix("share/cxc/sdk.json"))
        manifest = parse(raw)
        require(manifest["schema"] == "cxc.sdk.v1" and manifest["frontend"] == "bin/cxc" and
                manifest["sysroot"] == "sysroot" and manifest["profile"] == "native-freestanding-runtime"
                and manifest["triple"] == "x86_64-pc-linux-gnu" and "bin/cxc" in manifest["files"],
                "unsupported installed SDK")
        checked = {}
        for name, identity in self.external.items():
            path = Posix(name)
            if not path.is_relative_to(guest / "sysroot"):
                continue
            rel = path.relative_to(guest)
            require(str(rel) in manifest["files"], f"unlisted SDK file {rel}")
            data = exact(rel)
            require((len(data), sha(data)) == identity, f"different SDK file {rel}")
            checked[str(rel)] = identity
        return {"driverSha256": driver, "manifestSha256": sha(raw), "checked": len(checked),
                "inputsSha256": fingerprint(checked), "externalOnly": len(self.external) - len(checked)}

    def external_evidence(self, installation, meta, run, providers):
        """Match selected OS headers and link inputs without loading any library."""
        directory(installation)
        root = installation.resolve(strict=True)
        standard, = parse(read(run / "standard.json"))["includeDirectories"]
        base_dir, graphical = parse(read(run / "gui.json"))["includeDirectories"]
        require(base_dir == standard and standard != graphical and
                absolute(standard) and absolute(graphical), "ambiguous include roots")
        roots = {Posix(standard): "include", Posix(graphical): "gui"}
        sysroot = Posix(meta["cxc"]).parents[1] / "sysroot"

        def match(rel, expected):
            require(not rel.is_absolute() and ".." not in rel.parts and "\\" not in str(rel),
                    "invalid external input")
            path = root.joinpath(*rel.parts)
            require(path.resolve(strict=True) == path, "indirect external input")
            data = read(path)
            require(sha(data) == expected, f"different external file {rel}")
            return len(data)

        headers = {}
        for name, (size, digest) in self.external.items():
            path = Posix(name)
            if path.is_relative_to(sysroot):
                continue
            parent, = [p for p in roots if path.is_relative_to(p)]
            rel = Posix(roots[parent]) / path.relative_to(parent)
            require(match(rel, digest) == size, f"external input length {rel}")
            headers[str(rel)] = (size, digest)
        require(set(providers) <= {"c", "X11", "m"}, "unknown external provider")
        for key, digest in providers.items():
            match(Posix("abi") / key, digest)
        return {"headers": len(headers), "headersSha256": fingerprint(headers),
                "providers": sorted(providers)}


def inventory(run, projects, jobs, only):
    lanes = {f"lane{i}" for i in range(jobs)}
    require({p.name for p in run.glob("lane*")} == lanes, "lane set differs")
    folders = {}
    for lane in sorted(lanes):
        directory(run / lane)
        for profile in ("gui.json", "standard.json"):
            require(read(run / lane / profile) == read(run / profile), "changed lane ABI")
        for folder in (run / lane).iterdir():
            name = folder.name
            if name in ("gui.json", "standard.json"):
                continue
            if re.fullmatch(r"fixture-[A-Za-z0-9]+", name):
                directory(folder)
                require(not any((folder / f).exists() for f in FILES), "hidden product record")
                continue
            if name == "workspace" and only:
                continue
            directory(folder)
            require(name in projects and name not in folders, f"extra or duplicate product {name}")
            folders[name] = folder
    requested = set(only) if only else set(projects)
    require(requested and requested <= folders.keys() and (only or requested == folders.keys()),
            "missing project evidence")
    return {k: folders[k] for k in sorted(requested)}


def validate_abi(build, name, lane, data, providers):
    abi = parse(data)
    profile = "gui" if name in GUI else "standard"
    libs = abi["libraries"]
    require(abi["schema"] == "cx.native-linux-abi.v1" and abi["target"] == "linux-x64"
            and set(libs) == ({"c", "X11", "m"} if name in GUI else {"c"})
            and all(absolute(p) for p in libs.values()) and absolute(abi["runtimeDirectory"])
            and len(set(libs.values())) == len(libs) and isinstance(abi["includeDirectories"], list)
            and all(absolute(p) for p in abi["includeDirectories"]), "invalid ABI descriptor")
    descriptors = build["abiInputs"]
    first = descriptors[0]
    require(first["path"] == str(lane / (profile + ".json")) and first["digest"] == sha(data)
            and count(first["bytes"], len(data)), "unbound ABI input")
    proof = build["linkDetails"][name]["nativeLink"]["proof"]
    link = build["links"][name]
    shared = proof["sharedLibraries"]
    paths = [arg.partition("=")[2] for arg in link if arg.startswith("--native-shared-library=")]
    require(proof["sharedReadback"] is True and proof["sharedRuntimePath"] ==
            option(link, "--native-library-path") == abi["runtimeDirectory"]
            and [s["path"] for s in shared] == paths == [s["path"] for s in descriptors[1:]]
            and sorted(paths) == sorted(libs.values()), "unbound shared provider")
    sonames = {"c": "libc.so.6", "m": "libm.so.6", "X11": "libX11.so.6"}
    for lib, row in zip(shared, descriptors[1:]):
        key, = [key for key in libs if libs[key] == lib["path"]]
        require(lib["soname"] == sonames[key] and count(lib["bytes"], row["bytes"])
                and lib["sha256"] == row["digest"] and base.nonnegative(lib["exports"]) and lib["exports"]
                and providers.setdefault(key, lib["sha256"]) == lib["sha256"], "ABI provider changed")
    for item in proof["sharedImports"]:
        require(base.nonnegative(item["provider"]) and item["provider"] < len(shared)
                and isinstance(item["name"], str) and item["name"] and isinstance(item["version"], str),
                "unknown imported symbol provider")
    return abi["includeDirectories"]


def verify_plan(doc, name, root, native, *, failed=False):
    build = doc["build"]
    verify_schedule(build, 1)
    units = build["units"]
    plan = build["impact"]
    names = [f"tu/{u['package']}/{Posix(u['source']).relative_to(root)}" for u in units]
    checks = plan["checkPlan"]
    require(plan["schema"] == "cx.native-impact.v1" and plan["executionGranularity"] == "translation-unit"
            and len(names) == len(set(names)) and plan["compiledUnits"] == names == [r["unit"] for r in checks]
            and count(plan["reusedUnits"], 0) and plan["reusedUnitIds"] == []
            and plan["unitReuse"] == "verified-action-inputs-and-outputs"
            and plan["linkReason"] == "explicit-rebuild" and plan["linkedTargets"] == [name]
            and plan["requestedTests"] == [name] and plan["testSelection"] == "requested-root"
            and plan["testReuse"] == "unbounded-native-inputs", "not a cold impact plan")
    work = build["incremental"]
    require(count(work["compilerActions"], len(units)) and count(work["compiledUnits"], len(units))
            and count(work["linkActions"], 1) and count(work["archiveActions"], len(build["packageArchives"]))
            and count(work["reusedUnits"], 0) and work["reusedLink"] is False
            and count(work["cacheWork"]["matchHits"], 0), "build work differs")
    registered = "unitRunners" in doc
    require(registered == ("test-runner" in native or "testRunner" in native), "wrong test runner")
    require(set(doc["cases"]) == set(doc["selection"]), "case inventory differs")
    if not registered:
        require(list(doc["cases"]) == [name + "/" + native.get("label", name)], "different test label")
    expected = []
    for key, case in sorted(doc["cases"].items()):
        reason = "selected by cx-test runner" if registered else "full selection"
        status = case["status"]
        require(doc["selection"][key] == reason and base.nonnegative(status) and (failed or status == 0),
                "wrong case selection")
        if not registered:
            require(case["arguments"] == native.get("arguments", []) and valid_sha(case["stdoutSha256"])
                    and valid_sha(case["stderrSha256"]), "wrong arguments or output fingerprint")
        expected.append({"case": key, "selection": reason, "observed": True, "status": status,
                         "programId": case["programId"], "outcome": "failed" if status else "passed"})
    same(plan["testPlan"], expected, "testPlan differs from executed cases")
    if registered:
        contract = native.get("test-runner", native.get("testRunner"))
        repeat = contract.get("repeat", 1)
        args = ["--format", "json", "--repeat", str(repeat)]
        if "name" in contract:
            args += ["--name", contract["name"]]
        runner = doc["unitRunners"][name + "/unit"]
        require(contract["kind"] == runner["runner"] == "cx-test" and runner["arguments"] == args
                and all(c["arguments"] == args and len(c["repetitions"]) == repeat
                        and ("name" not in contract or contract["name"] in c["info"]["name"])
                        for c in doc["cases"].values()), "wrong registered test invocation")
        totals = doc["registeredInvocations"]
        require(count(totals["completed"], totals["planned"]) and count(totals["notRun"], 0)
                and count(totals["runnerErrors"], 0) and count(totals["validatedRunnerTargets"], 1)
                and count(totals["invalidRunnerTargets"], 0), "unexecuted registered test")
    return checks


def trace_rows(raw, rec, doc, name, driver, folder, replay_cancellation=None):
    text = raw.decode("utf-8")
    require(not re.search(r"(?:connect\(|<\.\.\. connect resumed>).*AF_INET", text), "network attempt")
    error = rec.get("traceError")
    if error is None:
        require("traceError" not in rec, "spurious trace error")
        summary = rec["processes"]
        require(summary["traceSha256"] == rec["traceSha256"] and summary["trace"] == str(folder / "exec.trace")
                and count(summary["tracedExitCode"], 0) and summary["externalConnectAttempts"] == []
                and base.nonnegative(summary["nativeCompiles"]) and base.nonnegative(summary["nativeLinks"])
                and not (summary.keys() & rec.keys()) - {"traceSha256"}, "trace receipt differs")
        base.validate_trace(raw, {**rec, **summary}, name, doc, driver)
        return traced_processes(text), None
    # Only diagnose the observable prefix. The complete raw trace must still
    # fail the existing admission check, and this product cannot be accepted.
    require("processes" not in rec and error == "unexpected, failed or truncated execve", "unknown trace failure")
    try:
        traced_processes(text)
    except ValueError as exc:
        require(str(exc) == error, "different decoder failure")
    else:
        raise ValueError("spurious trace failure")
    image = re.escape(doc["build"]["outputs"][name])
    killed = re.search(r'^\s*(\d+)\s+execve\("' + image + r'", \["' + image +
                       r'", "--child", "sleep"\], [^\n]*\)\s+= \?\n\1\s+\+\+\+ killed by SIGKILL \+\+\+$',
                       text, re.MULTILINE)
    require(killed is not None, "unclassified incomplete process evidence")
    rows = traced_processes(text[:killed.start()])
    require(rows[0]["argv"] == rec["argv"] and rows[0]["exe"] == rec["argv"][0],
            "partial trace belongs to another command")
    diagnosis = {"error": error, "pid": int(killed[1]), "evidence": killed[0].strip(),
                 "validated": False, "interruptedExecs": []}
    if replay_cancellation is not None:
        if __package__:
            from .s40blood_cancellation_trace import verified_trace
        else:
            from s40blood_cancellation_trace import verified_trace
        product = doc["build"]["outputs"][name]
        details, compiles, links = verified_trace(replay_cancellation, rec["argv"], Path(rec["cwd"]),
                                                  Path(driver), Path(product))
        require(details["traceSha256"] == sha(raw) and count(details["tracedExitCode"], 0)
                and details["externalConnectAttempts"] == [] and not details["catalogProbes"]
                and details["interruptedExecs"] and details["unexpectedProcesses"],
                "incomplete cancellation validation")
        rows = details["completedLaunches"]
        same(compiles, [r for r in rows if r["exe"] == driver and "-c" in r["argv"]],
             "different cancellation compile evidence")
        same(links, [r for r in rows if r["exe"] == driver and "--linker=cxclinker" in r["argv"]],
             "different cancellation link evidence")
        diagnosis.update(validated=True, interruptedExecs=details["interruptedExecs"])
    return rows, diagnosis


def action_map(rows, doc, name, driver, root, gap):
    build = doc["build"]
    image = build["outputs"][name]
    boundary = next((i for i, event in enumerate(rows) if event["exe"] == image), None)
    require(boundary is not None and boundary > 1, "no product process")
    app = rows[boundary]
    case = next(iter(doc.get("unitRunners", doc["cases"]).values()))
    require(app.get("cwd") == str(root / build["plan"]["packages"][name]["path"]) and
            app["argv"] == [image, *case["arguments"]] and app.get("cwd") ==
            case.get("directory", case.get("workingDirectory")) and ((gap and not gap["validated"]) or count(app.get("exitCode"), 0)),
            "product process differs")
    jobs, scans = {}, {}
    sdk = build["compiler"]["nativeSdk"]
    queries, links = [], []
    for event in rows[1:boundary]:
        argv = event["argv"]
        cwd = Posix(option(argv, "-o")).parent if "--linker=cxclinker" in argv else root
        require(argv[0] == event["exe"] == driver and count(event.get("exitCode"), 0)
                and event.get("cwd") == str(cwd) and "--strict" not in argv, "changed build process")
        if "-c" in argv:
            key = option(argv, "-o")
            require(key not in jobs, "duplicate object action")
            jobs[key] = argv
        elif "-E" in argv:
            key = option(argv, "-fdeps-target")
            require(key not in scans and option(argv, "-fdeps-format") == "cxc-p1689r5", "invalid module scan")
            scans[key] = argv
        elif "--linker=cxclinker" in argv:
            links.append(argv)
        else:
            queries.append(argv[1:])
    expected = [[driver, *build["links"][name], "--link-facts",
                 str(Posix(option(build["links"][name], "-o")).with_name(Posix(image).name + ".native-link-facts.json"))]]
    require(links == expected and links[0] == rows[boundary - 1]["argv"]
            and queries == [["--backend=native", "--version", "--json"],
                            ["sdk", "inspect", "--root", sdk["root"], "--target", "linux-x64",
                             "--json", "--component", "freestanding-runtime"]], "different driver or link")
    require(set(jobs) == {u["stagedObject"] for u in build["units"]}, "missing or extra compilation")
    extra = rows[boundary + 1:]
    verify_nested(name, image, driver, extra, gap)
    return jobs, scans, extra


def nested_compiler(children, driver, status):
    require(len(children) == 2 and all(item["exe"] == driver and absolute(item["cwd"])
                                       for item in children), "wrong nested compiler actions")
    compile_job, = [item for item in children if "-c" in item["argv"]]
    query, = [item for item in children if item["argv"] == [driver, "--version"]]
    directory = Posix(compile_job["cwd"])
    flags = [] if status else FREESTANDING
    require(count(query.get("exitCode"), 0) and count(compile_job.get("exitCode"), status)
            and compile_job["argv"] == [driver, *flags, "-c", str(directory / "fixture.cpp"), "-o",
                                        str(directory / "fixture.obj")], "wrong nested compiler invocation")
    return compile_job


def verify_nested(name, image, driver, children, gap):
    # These product tests explicitly launch children. Never confuse a
    # compiler invocation under test with the build of the test executable.
    if name == TOOLCHAIN:
        nested_compiler(children, driver, 0)
    elif name == "cx-native-test-process-module-test":
        child, = children
        require(child["argv"] == [image, "--fixture-child"] and count(child.get("exitCode"), 7),
                "wrong fixture child")
    elif name == "cx-native-test-process-adapter-test":
        expected = [("cwd", 7), ("ready-sleep", None), ("ready-sleep", None)] + [("output", 7)] * 4
        if gap and not gap["validated"]:
            require(len(children) >= len(expected), "missing pre-cancellation children")
            expected.extend([("sleep", None)] * (len(children) - len(expected)))
        else:
            interruptions = gap["interruptedExecs"] if gap else []
            require(len(interruptions) <= 2 and all(
                row["exe"] == image and row["argv"] == [image, "--child", "sleep"]
                and row["execResult"] == "unresolved" and row["termination"] == "SIGKILL"
                for row in interruptions), "unrecognized interrupted child")
            expected.extend([("sleep", None)] * (2 - len(interruptions)))
        same([(row["argv"], row.get("exitCode")) for row in children],
             [([image, "--child", mode], status) for mode, status in expected], "wrong process adapter children")
    else:
        require(not children, "unexpected commands run by test")


def read_proof(tar, index, key, supplied):
    member = tar.next()
    require(member is not None and member.name == f"{index}/{key}" and member.isfile()
            and not member.issparse() and 0 < member.size <= 64 * 1024**2,
            f"missing, duplicate or unexpected proof {index}/{key}")
    data = tar.extractfile(member).read()
    require(sha(data) == supplied, f"changed proof {index}/{key}")
    return parse(data)


def validate_module(unit, facts, deps, plan, argv, providers):
    provider = "module" in unit
    source = unit["source"]
    require(facts["schema"] == "cxc.native-ordinary-module.v1" and facts["validatedBmi"] is True
            and facts["kind"] == ("provider" if provider else "importer")
            and facts["object"] == unit["stagedObject"] and count(facts["objectBytes"], unit["objectBytes"])
            and count(facts["exportedNames"], len(facts["exports"]))
            and plan["reason"] == "separate-frontend-or-module" and argv.count("--module-ordinary") == 1,
            f"invalid module report for {source}")
    rule, = unit["moduleScan"]["rules"]
    imports = facts["imports"]
    same(rule.get("x-cxc-imports", []), [{"logical-name": x["name"], "reexport": x["reexport"]} for x in imports],
         "changed scanned imports")
    require(sorted(x["logical-name"] for x in rule.get("requires", [])) == sorted(x["name"] for x in imports),
            "different P1689 requirements")
    bindings = [s.partition("=")[2] for s in argv if s.startswith("--module-import=")]
    expected = [x["name"] + "=" + x["bmi"] for x in imports]
    require(sorted(bindings) == sorted(expected) and len(set(expected)) == len(expected), "changed import flags")
    observed = {d["path"]: d for d in deps["inputs"] if d["path"].endswith(".bmi")}
    edges = []
    for item in imports:
        name, bmi = item["name"], item["bmi"]
        require(type(item["reexport"]) is bool and
                providers.get(name) == (bmi, item["bmiBytes"], item["exportedNames"])
                and count(observed[bmi]["bytes"], item["bmiBytes"]), "missing module provider")
        edges.append({"name": name, "reexport": item["reexport"], "sha256": observed[bmi]["sha256"]})
    same(plan.get("moduleInputs", []), edges, "unbound module input hashes")
    if provider:
        name = facts["module"]
        bmi = facts["bmi"]
        require(name and name not in providers and name == unit["module"] == plan["providedModule"]
                == option(argv, "--module-provider") and option(argv, "--module-bmi") == bmi
                == str(Posix(unit["stagedObject"]).with_suffix(".bmi")) and unit["bmi"] ==
                str(Posix(unit["object"]).with_suffix(".bmi")) and base.nonnegative(facts["bmiBytes"])
                and facts["bmiBytes"] > 0, "invalid provider binding")
        same(rule["provides"], [{"is-interface": True, "logical-name": name}], "different P1689 provider")
        providers[name] = (bmi, facts["bmiBytes"], facts["exportedNames"])
    else:
        require(not rule.get("provides") and not facts["module"] and not facts["bmi"] and imports
                and count(facts["bmiBytes"], 0) and "providedModule" not in plan, "invalid module consumer")


def validate_dependencies(unit, dep, inputs, root, sdk, includes, objects):
    source = unit["source"]
    stage = Posix(unit["stagedObject"]).parent
    require(dep["schema"] == "cxc.native-tu-dependencies.v1" and dep["complete"] is True
            and dep["object"] == unit["stagedObject"] and count(dep["objectBytes"], unit["objectBytes"])
            and dep["safety"] == "ordinary-native" and dep["cacheable"] is unit["cacheable"]
            and type(unit["cacheable"]) is bool and base.nonnegative(dep["probeAttempts"])
            and dep["probeAttempts"] >= len(dep["includeProbes"]), "invalid TU dependencies")
    identities, paths = {}, set()
    for entry in dep["inputs"]:
        item = entry["path"]
        require(item not in paths, "duplicate dependency path")
        paths.add(item)
        inputs.check(entry, root, sdk, includes, stage)
        pair = (entry["device"], entry["inode"])
        stamp = (entry["bytes"], entry["sha256"])
        require(all(base.nonnegative(k) for k in pair) and objects.setdefault(pair, stamp) == stamp,
                "input identity reused for different bytes")
        identities[pair] = entry["bytes"]
    require(source in paths and count(dep["inputIdentities"], len(identities))
            and count(dep["inputBytes"], sum(identities.values())), "dependency identity or size mismatch")
    resources = dep.get("resourceInputs", [])
    require(len(resources) == len(set(resources)) and all(base.nonnegative(j) and j < len(paths)
            for j in resources), "wrong resource inputs")


def validate_lowered(facts, plan, require_lowered, *, module=False):
    # The operator selects one profile for the entire run. Never infer a
    # release from the first unit or accept one side of a facts/plan pair.
    require("loweredChanges" not in facts and "loweredDefinitions" not in plan,
            "misplaced lowering evidence")
    recorded = "loweredDefinitions" in facts
    planned = "loweredChanges" in plan
    if module:
        primary_sample(facts, plan, module=True)
        require(not recorded and not planned and "work" not in plan and "observedChanges" not in plan,
                "ordinary module has a TU impact plan")
        return {"moduleUnits": 1}
    require(recorded == planned, "unpaired loweredDefinitions and loweredChanges")
    require(recorded is require_lowered, "wrong lowering profile (use --require-lowered only for new captures)")
    if not recorded:
        return {"impactUnits": 1}
    block = facts["loweredDefinitions"]
    metrics = lowered(block, plan["loweredChanges"])
    return {"impactUnits": 1, "loweredUnits": 1, "loweredCompleteUnits": int(block["complete"]),
            "loweredFallbackUnits": int(not block["complete"]), **metrics}


def validate_impact(facts, plan, require_lowered=False, require_primary=False):
    require(facts["schema"] == "cxc.native-impact-facts.v1" and facts["scope"] == "ordinary-tu-v1"
            and facts["safety"] == "ordinary-native" and facts["frontend"] == "CXCfronted", "wrong impact facts")
    work = facts["work"]
    same(work, plan["work"], "impact work differs")
    require(type(work["truncated"]) is bool and all(base.nonnegative(work[key]) for key in
            ("dependencies", "directCalls", "entityRows", "walkNodes")), "wrong observation counts")
    definitions = facts["definitionFacts"]
    reasons = definitions["fallbackReasons"]
    require(definitions["complete"] is (not reasons)
            and (plan["reason"] == "no-compatible-history" if not reasons else plan["reason"] in reasons)
            and (not work["truncated"] or "observation-budget" in reasons),
            "invalid cold fallback")
    obs = facts["declarationObservations"]
    truncated = work["truncated"] or obs["truncated"]
    reason = "observation-budget" if truncated else "unknown-observation" if obs["unknown"] else "no-compatible-history"
    expected = dict(scope="main-file", changes=[], reusable=False, truncated=truncated, unknown=obs["unknown"], reason=reason)
    if reason != "no-compatible-history":
        expected["side"] = "current"
    same(plan["observedChanges"], expected, "unexpected declaration comparison")
    primary = primary_sample(facts, plan, require_primary)
    if require_primary:
        primary["frontendTruncated"] = int(work["truncated"])
    return {**validate_lowered(facts, plan, require_lowered or require_primary), **primary}


def primary_totals(metrics):
    # A small product may have no truncated walks. Module-only products
    # do not use this observer at all.
    require(metrics["frontendTruncated"] == metrics["primarySamples"] <= metrics["impactUnits"]
            and metrics["primaryLinkedCalls"] + metrics["primaryUnlinkedCalls"] == metrics["primaryCallSites"],
            "incomplete primary observation coverage")


def verify_material(blob, material, build, name, root, inputs, includes, jobs, scans, checks, require_lowered,
                    require_primary=False):
    metrics, fallbacks = Counter(moduleUnits=0, impactUnits=0), []
    detail = build["linkDetails"][name]
    proof = detail["nativeLink"]["proof"]
    same(material["image"], {"bytes": proof["executableBytes"], "sha256": detail["outputSha256"]},
         "image fingerprint differs")
    sdk = Posix(proof["sdkSysroot"])
    units = build["units"]
    objects = material["objects"]
    require(len(objects) == len(units) and sha(blob) == material["proofsSha256"], "wrong proof archive")
    identities, providers, modules = {}, {}, {}
    with tarfile.open(fileobj=io.BytesIO(blob), mode="r|gz") as tar:
        for j, (unit, product, plan) in enumerate(zip(units, objects, checks)):
            source = unit["source"]
            stage = Posix(unit["stagedObject"])
            argv = jobs[str(stage)]
            edition = build["plan"]["packages"][unit["package"]]["config"]["cpp"]
            require(product["sha256"] == unit["objectSha256"] and count(product["bytes"], unit["objectBytes"])
                    and option(argv, "-c") == source and option(argv, "--sysroot") == str(sdk)
                    and option(argv, "--target") == "linux" and option(argv, "--backend") == "native"
                    and option(argv, "--compile-device") == "cpu" and "-ffreestanding" in argv
                    and option(argv, "--sdk-component") == "freestanding-runtime" and
                    f"-std=c++{edition}" in argv and "-DNDEBUG" not in argv and
                    not any(a.startswith("--typed-facts") for a in argv), "wrong ordinary compilation")
            selected = build["plan"]["packages"][unit["package"]]["config"]["native"]
            flags = [selected.get("common", {}), selected.get("dev", {}),
                     selected.get("target", {}).get("linux-x64", {}).get("common", {})]
            includes_used = [argv[k+1] for k, arg in enumerate(argv) if arg == "-I"]
            require(includes_used == [str(root / path) for opts in flags for path in opts.get("includes", [])] + includes
                    and {"-D__CX_NATIVE_SYSTEM_ABI__=1", "-O0", "-nostdinc", "-nostdinc++",
                         "-fno-strict-aliasing"} <= set(argv) and all("-D" + m in argv for opts in flags
                         for m in opts.get("defines", [])), "different ABI includes or compile profile")
            require(plan["action"] == "explicit-rebuild" and plan["scope"] == "translation-unit"
                    and plan["recheck"] == plan["behavior"] == plan["removed"] == [], "incorrect cold check")
            if unit.get("moduleScan"):
                rule, = unit["moduleScan"]["rules"]
                scan = scans.pop(rule["primary-output"])
                require(scan[-3] == source and scan[:scan.index("-fmodules-ts")] == argv[:argv.index("-c")],
                        "module scan and compilation differ")
            module = "moduleReport" in unit
            specs = [("dependency", "dependencies", "--dependency-facts"), ("diagnostic", "diagnostics", "--diagnostic-facts")]
            if module:
                specs.append(("module", "module", "--module-facts" if "module" in unit else "--module-import-facts"))
            else:
                require(not source.endswith(".cppm") and "--module-ordinary" not in argv, "module evidence missing")
                specs.append(("impact", "impact", "--impact-facts"))
            require(set(product["reports"]) == {key for key in unit if key.endswith("Report")} ==
                    {kind + "Report" for kind, _, _ in specs}, "inconsistent report inventory")
            facts = {}
            for kind, stem, flag in specs:
                key = kind + "Report"
                suffix = "." + stem + ".json"
                digest = product["reports"][key]
                require(unit[key] == str(Posix(unit["object"]).with_suffix(suffix))
                        and option(argv, flag) == str(stage.with_suffix(suffix))
                        and (kind == "module" or digest == unit[kind + "Sha256"]), "unbound report")
                data = facts[kind] = read_proof(tar, j, key, digest)
                require(data["source"] == source and data["target"] == "linux-x64" and data["accepted"] is True
                        and (kind == "diagnostic" or count(data["cxxEdition"], edition)), "different compiler input")
            diag = facts["diagnostic"]
            require(all("primarySample" not in x for x in (unit, diag, facts["dependency"])),
                    "sample outside impact report")
            require(diag["schema"] == "cxc.native-diagnostic-facts.v1" and diag["frontend"] == "CXCfronted"
                    and diag["complete"] is True and count(diag["omittedDiagnostics"], 0)
                    and count(diag["diagnosticCount"], len(diag["diagnostics"]))
                    and all(item["severity"] != "error" for item in diag["diagnostics"]), "bad diagnostics")
            validate_dependencies(unit, facts["dependency"], inputs, root, sdk, includes, identities)
            if module:
                require("impactSha256" not in unit and not any(arg.startswith("--impact-facts") for arg in argv),
                        "module with stray impact digest or invocation")
                metrics.update(validate_lowered(facts["module"], plan, require_lowered, module=True))
                modules[str(stage)] = (unit, facts["module"], facts["dependency"], plan, argv)
            else:
                metrics.update(validate_impact(facts["impact"], plan, require_lowered, require_primary))
                if require_lowered and not facts["impact"]["loweredDefinitions"]["complete"]:
                    fallbacks.append({"unit": plan["unit"], "reason": plan["loweredChanges"]["reason"]})
        require(tar.next() is None and not scans, "unexpected extra proof or scan")
    # A manifest may list a consumer before its provider. Respect the traced compile order.
    for key in jobs:
        if key in modules:
            validate_module(*modules[key], providers)
    require(metrics["impactUnits"] + metrics["moduleUnits"] == len(units)
            and metrics["loweredUnits"] == (metrics["impactUnits"] if require_lowered else 0)
            and metrics["loweredCompleteUnits"] + len(fallbacks) == metrics["loweredUnits"],
            "incomplete lowering coverage")
    if require_primary:
        primary_totals(metrics)
    return len(providers), dict(metrics), fallbacks


def validate_record(raw, meta, name, exit_code):
    rec = parse(raw["command.json"])
    profile = "gui" if name in GUI else "standard"
    require(absolute(rec["cwd"]) and rec["argv"] == command(meta["cx"], name)
            and rec["timedOut"] is False and count(rec["exitCode"], exit_code) and base.nonnegative(rec["elapsedNs"])
            and rec["elapsedNs"] > 0 and rec["cxSha256"] == meta["cxSha256"]
            and rec["cxcSha256"] == meta["cxcSha256"] and rec["abiSha256"] == meta[profile + "Sha256"],
            "command, candidate or ABI changed")
    for label, filename in (("stdout", "stdout"), ("stderr", "stderr"), ("trace", "exec.trace")):
        require(sha(raw[filename]) == rec[label + "Sha256"], "changed " + filename)
    return rec


def failed_product(folder, meta, inputs, providers):
    # A failing test has no saved product archive. Preserve what the
    # collector did capture without conferring admission on that project.
    name = folder.name
    files = {"error", "stdout", "stderr", "command.json", "exec.trace"}
    require({p.name for p in folder.iterdir()} == files, "incomplete failure evidence")
    raw = {key: read(folder / key) for key in files}
    rec = validate_record(raw, meta, name, 1)
    doc = parse(raw["stdout"])
    require(Posix(rec["cwd"]).parent.name == folder.parent.name, "wrong failed lane")
    proof = base.outcome(doc, name, inputs.projects[name])
    require(not proof["passed"] and proof["cases"][1] and proof["driverSha256"] == meta["cxcSha256"],
            "unbound failure report")
    root = Posix(rec["cwd"])
    process = rec["processes"]
    require(process["traceSha256"] == rec["traceSha256"] and process["trace"] == str(root.parent / name / "exec.trace")
            and count(process["tracedExitCode"], 1) and not process["externalConnectAttempts"]
            and doc["build"]["outputs"][name].startswith(str(root / ".cx/native-dag") + "/"),
            "unbound failure trace")
    base.validate_trace(raw["exec.trace"], {**rec, **process}, name, doc, meta["cxc"])
    verify_plan(doc, name, root, inputs.native[name], failed=True)
    validate_abi(doc["build"], name, root.parent, read(folder.parent / ("gui.json" if name in GUI else "standard.json")),
                 providers)
    return {"exit": rec["exitCode"], "cases": proof["cases"], "translationUnits": proof["translationUnits"],
            "caseIds": sorted(doc["cases"]), "sdkSha256": fingerprint(doc["build"]["compiler"]["nativeSdk"]),
            "lane": folder.parent.name, "run": str(root.parent.parent),
            "imageSha256": doc["build"]["linkDetails"][name]["outputSha256"],
            "failedCases": sorted(key for key, c in doc["cases"].items() if c["status"] != 0),
            "failedLaunches": [r for r in traced_processes(raw["exec.trace"].decode()) if r.get("exitCode")],
            "rawSha256": {key: sha(value) for key, value in raw.items()}}


def product(folder, meta, inputs, providers, validate_cancellation, *, require_lowered=False, require_primary=False):
    require_lowered = require_lowered or require_primary
    name = folder.name
    require({p.name for p in folder.iterdir()} == FILES, "extra, missing or failed product records")
    raw = {key: read(folder / key) for key in FILES}
    rec = validate_record(raw, meta, name, 0)
    driver = meta["cxc"]
    profile = "gui" if name in GUI else "standard"
    root = Posix(rec["cwd"])
    lane = root.parent
    require(lane.name == folder.parent.name and root.name == "workspace", "wrong workspace or lane")
    doc = parse(raw["stdout"])
    observed = base.outcome(doc, name, inputs.projects[name])
    build = doc["build"]
    compiler = build["compiler"]
    sdk = compiler["nativeSdk"]
    same(doc["measurement"]["compiler"], compiler, "different test compiler")
    require(observed["passed"] and observed["driverSha256"] == meta["cxcSha256"] and sdk["driver"] == driver
            and sdk["driverIdentity"] == "same-file" and doc["host"] == "linux-x64", "different driver or failed cases")
    sdk_root = Posix(driver).parents[1]
    require(driver == str(sdk_root / "bin/cxc") and sdk["root"] == str(sdk_root) and
            sdk["manifest"] == str(sdk_root / "share/cxc/sdk.json") and
            sdk["sysroot"] == str(sdk_root / "sysroot") ==
            build["linkDetails"][name]["nativeLink"]["proof"]["sdkSysroot"],
            "different compile and link SDK roots")
    image = Posix(build["outputs"][name])
    native = inputs.native[name]
    require(image.parents[3] == root and image.name == native.get("output", name)
            and re.fullmatch("[a-f0-9]{24}", image.parent.name), "unbound generation")
    for pkg, node in build["plan"]["packages"].items():
        sources = node["config"]["native"]["sources"]
        require(node["path"] == inputs.members[pkg] and inputs.native[pkg]["sources"] == sources
                and [str(root / src) for src in sources] ==
                [u["source"] for u in build["units"] if u["package"] == pkg], f"different member {pkg}")
    libraries = build["orderedLibraries"]
    require(sorted(libraries) == sorted(build["packageArchives"]), "wrong archive inventory")
    objects = [*build["packageObjects"][name], *(build["packageArchives"][lib] for lib in libraries)]
    stage = image.parent.with_name(".pending-" + image.parent.name)
    require([item for item in build["links"][name] if item.endswith((".o", ".a"))]
            == [str(stage / Posix(item).name) for item in objects], "wrong link order")
    checks = verify_plan(doc, name, root, native)
    includes = validate_abi(build, name, lane, read(folder.parent / (profile + ".json")), providers)
    rows, interruption = trace_rows(raw["exec.trace"], rec, doc, name, driver, lane / name,
                                    folder / "exec.trace" if validate_cancellation else None)
    jobs, scans, nested = action_map(rows, doc, name, driver, root, interruption)
    material = parse(raw["material.json"])
    modules, observations, fallbacks = verify_material(raw["proofs.tar.gz"], material, build, name, root,
                                                         inputs, includes, jobs, scans, checks, require_lowered,
                                                         require_primary)
    return {"passed": True, "cases": observed["cases"][0], "translationUnits": observed["translationUnits"],
            "observations": observations, "loweredFallbacks": fallbacks,
            "packageCount": observed["packages"], "moduleProviders": modules, "abiProfile": profile,
            "processEvidenceComplete": interruption is None or interruption["validated"],
            "interruption": interruption, "additionalObservedLaunches": len(nested),
            "lane": lane.name, "run": str(lane.parent), "generation": image.parent.name,
            "sdkSha256": fingerprint(sdk), "imageSha256": material["image"]["sha256"],
            "caseIds": sorted(doc["cases"]), "testPlanSha256": fingerprint(build["impact"]["testPlan"]),
            "rawSha256": {key: sha(value) for key, value in raw.items()}}


def settings(run, source, cx_sha256, cxc_sha256, *, targeted=False):
    directory(run)
    settings = read(run / "settings.json")
    meta = parse(settings)
    require(meta["schema"] == "cx.s40blood-products.v1" and absolute(meta["cx"]) and absolute(meta["cxc"])
            and valid_sha(cx_sha256) and meta["cxSha256"] == cx_sha256 and valid_sha(cxc_sha256)
            and meta["cxcSha256"] == cxc_sha256 and base.nonnegative(meta["jobs"]) and 0 < meta["jobs"] <= 64
            and base.nonnegative(meta["timeout"]) and meta["timeout"] > 0, "unbound product candidate")
    metadata = {"settings.json": sha(settings)}
    for key, file in (("gui", "gui.json"), ("standard", "standard.json"),
                      ("source", "source.json"), ("runner", "runner.sh")):
        metadata[file] = sha(read(run / file))
        require(metadata[file] == meta[key + "Sha256"], "changed " + file)
    inputs = Inputs(source, parse(read(run / "source.json")))
    expected = [TOOLCHAIN] if targeted else sorted(inputs.projects)
    require(expected and meta["projects"] == inputs.projects and meta["selected"] == expected,
            "partial, reordered or different census")
    return meta, metadata, inputs


def fixture_delta(original, revised, data):
    require(original.keys() == revised.keys() and
            {name for name in revised if original[name] != revised[name]} == {FIXTURE},
            "supplement must change only the compiler test fixture")
    old = b'    run_compiler(cx_test_context, {"-c", cpp.path.string(), "-o", object.path.string()});'
    new = b'''    run_compiler(cx_test_context, {
#if defined(__STDC_HOSTED__) && !__STDC_HOSTED__
        // The self-built compiler has no host include search. This source uses no headers.
        "-ffreestanding", "-nostdinc",
#endif
        "-c", cpp.path.string(), "-o", object.path.string()});'''
    require(sha(data) == revised[FIXTURE] and data.count(new) == 1 and
            sha(data.replace(new, old)) == original[FIXTURE], "not the isolated freestanding argument change")
    return {"path": FIXTURE, "before": original[FIXTURE], "after": revised[FIXTURE],
            "addedFreestandingArguments": FREESTANDING}


def check_supplement(run, source, meta, inputs, original, old_folder, providers):
    other, metadata, revised = settings(run, source, meta["cxSha256"], meta["cxcSha256"], targeted=True)
    require(all(meta[key] == other[key] for key in ("cx", "cxc", "projects", "standardSha256",
            "guiSha256", "runnerSha256")), "supplement changed tools, runner, ABI or project selection")
    delta = fixture_delta(inputs.inventory, revised.inventory, revised.file(FIXTURE))
    completion = read(run / "collection.json")
    metadata["collection.json"] = sha(completion)
    same(parse(completion), {"selected": 1, "failed": []}, "supplement not complete")
    folder = inventory(run, {TOOLCHAIN}, other["jobs"], None)[TOOLCHAIN]
    result = product(folder, other, revised, dict(providers), False)
    require(result["processEvidenceComplete"] and original["cases"] == [1, 1, 0]
            and original["failedCases"] == [TOOLCHAIN + "/unit/cxc/compile_owned_source"]
            and original["caseIds"] == result["caseIds"] and result["cases"] == 2
            and original["translationUnits"] == result["translationUnits"]
            and original["sdkSha256"] == result["sdkSha256"] and original["run"] != result["run"]
            and original["imageSha256"] != result["imageSha256"], "unrelated or incomplete supplement")
    commands, graph = [], []
    for path, status in ((old_folder, 1), (folder, 0)):
        build = parse(read(path / "stdout"))["build"]
        rows = traced_processes(read(path / "exec.trace").decode("utf-8"))
        image = build["outputs"][TOOLCHAIN]
        index, = [n for n, item in enumerate(rows) if item["exe"] == image]
        require(count(rows[index]["exitCode"], status), "wrong toolchain test return code")
        commands.append(nested_compiler(rows[index + 1:], meta["cxc"], status))
        plan = build["plan"]
        require(base.nonnegative(plan["resolverWork"].pop("elapsedNs")), "bad resolution timing")
        graph.append(plan)
    same(graph[0], graph[1], "supplement package graph differs")
    return {"verified": True, "project": TOOLCHAIN, "changedSource": delta, "original": commands[0],
            "rerun": commands[1], "metaSha256": metadata, "product": result}


def summarize(run, source, cx_sha256, cxc_sha256, *, only=None, validate_cancellation=False,
              supplement=None, supplement_source=None, require_lowered=False, installed_sdk=None,
              external_inputs=None, require_primary=False):
    require_lowered = require_lowered or require_primary
    require(not (require_lowered and supplement is not None), "separate historical supplement in lowered mode")
    meta, metadata, inputs = settings(run, source, cx_sha256, cxc_sha256)
    projects = inputs.projects
    require(only is None or (only and len(only) == len(set(only))), "duplicate diagnostic selection")
    folders = inventory(run, projects, meta["jobs"], only)
    if not only:
        completion = read(run / "collection.json")
        metadata["collection.json"] = sha(completion)
        failed = [name for name, folder in folders.items() if (folder / "error").exists()]
        same(parse(completion), {"selected": len(projects), "failed": failed}, "collection not complete")
    results, errors, providers, failures = {}, {}, {}, {}
    for name, folder in folders.items():
        try:
            if (folder / "error").exists():
                failures[name] = failed_product(folder, meta, inputs, providers)
                errors[name] = "failed test command, no published proofs"
            else:
                results[name] = product(folder, meta, inputs, providers, validate_cancellation,
                                        require_lowered=require_lowered, require_primary=require_primary)
        except ERRORS as exc:
            errors[name] = f"{type(exc).__name__}: {exc}"
    rows = list(results.values())
    observed = [*rows, *failures.values()]
    require(len({r["run"] for r in observed}) <= 1 and len({r["sdkSha256"] for r in observed}) <= 1
            and len({r["generation"] for r in rows}) == len(rows), "mixed runs, SDKs or generations")
    missing = [name for name, row in results.items() if not row["processEvidenceComplete"]]
    metrics = Counter()
    for row in rows:
        metrics.update(row["observations"])
    passed = not errors and len(rows) == len(projects) and not only
    if require_lowered and passed:
        require(metrics["loweredUnits"] > 0, "full census has no lowered observations")
    complete = passed and not missing
    report = {"schema": "cx.s40blood-products-audit.v1", "accepted": complete,
            "scope": "subset" if only else "full", "productsPassed": passed,
            "loweringProfile": "pre-optimization-lowir" if require_lowered else "legacy",
            "processEvidenceComplete": complete, "incompleteProcesses": missing,
            "interruptedExecs": [dict(event, project=k) for k, row in results.items() if row["interruption"]
                                 for event in row["interruption"]["interruptedExecs"]],
            "validateCancellation": validate_cancellation, "cxSha256": cx_sha256, "cxcSha256": cxc_sha256,
            "metaSha256": metadata, "abiProviders": providers, "externalInputsSha256": fingerprint(inputs.external),
            "totals": {**metrics, "projects": len(projects), "inspected": len(folders), "passedProducts": len(rows),
                       "processVerified": len(rows) - len(missing), "cases": sum(r["cases"] for r in rows),
                       "translationUnits": sum(r["translationUnits"] for r in rows),
                       "moduleProviders": sum(r["moduleProviders"] for r in rows),
                       "workspaceInputs": len(inputs.local), "externalInputs": len(inputs.external),
                       "interruptedExecs": sum(len(r["interruption"]["interruptedExecs"])
                                               for r in rows if r["interruption"])},
            "errors": errors, "failedProducts": failures, "products": results}
    if require_primary:
        primary_totals(metrics)
        report["requirePrimary"] = True
    if installed_sdk is not None:
        require(supplement is None, "supply one complete run for installed SDK validation")
        report["installedSdk"] = inputs.sdk_evidence(installed_sdk, meta)
        if passed:
            require(report["installedSdk"]["checked"] > 0, "no installed SDK inputs in full census")
    if external_inputs is not None:
        require(installed_sdk is not None, "external inputs require --sdk")
        info = inputs.external_evidence(external_inputs, meta, run, providers)
        require(info["headers"] == report["installedSdk"]["externalOnly"], "unbound external inputs")
        report["externalFiles"] = info
    if supplement is not None:
        require(TOOLCHAIN in failures, "missing the original compiler test failure")
        extra = check_supplement(supplement, supplement_source or source, meta, inputs,
                                 failures[TOOLCHAIN], folders[TOOLCHAIN], providers)
        report["supplement"] = extra
        report["separateCoverage"] = {"complete": not only and not missing and
            set(errors) == {TOOLCHAIN} and len(rows) + 1 == len(projects),
            "originalPassed": len(rows), "separatelyVerified": [TOOLCHAIN], "singleRunAccepted": False}
    return report


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("run", type=Path)
    p.add_argument("--source", type=Path, required=True)
    p.add_argument("--cx-sha256", required=True)
    p.add_argument("--cxc-sha256", required=True)
    p.add_argument("--sdk", type=Path, help="bind the compiler and SDK inputs to the actual installed files")
    p.add_argument("--external-inputs", type=Path,
                   help="also verify selected system headers and ABI libraries under include/, gui/, abi/")
    p.add_argument("--validate-cancellation", action="store_true")
    p.add_argument("--require-lowered", action="store_true",
                   help="require paired LowIR evidence on every non-module TU (default accepts legacy only)")
    p.add_argument("--require-primary", action="store_true",
                   help="require coupled primary samples on truncated walks and enable --require-lowered")
    p.add_argument("--supplement", type=Path, help="independent toolchain fixture correction only")
    p.add_argument("--supplement-source", type=Path, help="source tree of the corrected test")
    p.add_argument("--only", nargs="+", help="inspect a subset, never a full admission")
    p.add_argument("--output", type=Path)
    a = p.parse_args()
    if a.supplement_source and not a.supplement:
        p.error("--supplement-source requires --supplement")
    if a.output and any(a.output.resolve().is_relative_to(folder.resolve()) for folder in (a.run, a.supplement) if folder):
        p.error("keep reports outside the captured directory")
    try:
        result = summarize(a.run, a.source, a.cx_sha256, a.cxc_sha256,
                           only=a.only, validate_cancellation=a.validate_cancellation,
                           supplement=a.supplement, supplement_source=a.supplement_source,
                           require_lowered=a.require_lowered, installed_sdk=a.sdk, external_inputs=a.external_inputs,
                           require_primary=a.require_primary)
    except ERRORS as exc:
        result = {"schema": "cx.s40blood-products-audit.v1", "accepted": False,
                  "error": f"{type(exc).__name__}: {exc}"}
    text = json.dumps(result, indent=2, sort_keys=True)
    if a.output:
        with a.output.open("x") as output:
            output.write(text + "\n")
        print(json.dumps({k: v for k, v in result.items() if k != "products"}, sort_keys=True))
    else:
        print(text)
    return int(not result["accepted"])


if __name__ == "__main__":
    sys.exit(main())
