#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Summarize ordinary Native observations without executing archived programs.

The baseline is one disjoint census. Trials measure progress on failed packages.
A union of observations never qualifies as a passing run of a single candidate.
Replay traces only for command-bound observations. An unbound trial report
does not certify a launch, a clean environment or any sidecar beside it.
The archived receipts are inputs, not independently authenticated signatures.
"""
import argparse
from collections import Counter
import hashlib
import json
import math
from pathlib import Path, PurePosixPath
import re
import tomllib

if __package__:
    from .native_bootstrap_evidence import option, traced_processes
else:
    import sys
    sys.path.insert(0, str(Path(__file__).resolve().parent))
    from native_bootstrap_evidence import option, traced_processes


def require(condition, message):
    if not condition:
        raise ValueError(message)


def sha(data):
    return hashlib.sha256(data).hexdigest()


def unique(pairs):
    out = dict(pairs)
    require(len(pairs) == len(out), "duplicate field")
    return out


def read(path):
    require(path.is_file() and not path.is_symlink(), f"expected regular file {path}")
    return path.read_bytes()


def parse(data):
    def finite(text):
        value = float(text)
        require(math.isfinite(value), "nonfinite number")
        return value
    return json.loads(data, object_pairs_hook=unique, parse_float=finite,
                      parse_constant=lambda _: require(False, "nonfinite number"))


def package_list(workspace):
    members = tomllib.loads(read(workspace / "cx.toml").decode())["workspace"]["members"]
    result = {}
    for name, member in members.items():
        manifest = workspace / member / "cx.toml"
        require(not Path(member).is_absolute() and ".." not in Path(member).parts
                and manifest.resolve(strict=True).is_relative_to(workspace.resolve()), "manifest outside workspace")
        item = tomllib.loads(read(manifest).decode())
        if item.get("native", {}).get("kind") == "test":
            require(name == item["package"]["name"] and re.fullmatch(r"[\w.-]+", name)
                    and name not in (".", ".."), f"invalid test package {name}")
            sources = item["native"]["sources"]
            require(isinstance(sources, list) and sources and all(isinstance(s, str) and s
                    and not Path(s).is_absolute() and ".." not in Path(s).parts and str(Path(s)) == s
                    and (workspace / s).is_file() and (workspace / s).resolve().is_relative_to(workspace.resolve())
                    for s in sources) and len(set(sources)) == len(sources), f"{name} invalid authored sources")
            result[name] = sources
    return result


def nonnegative(n):
    return type(n) is int and n >= 0


def check_sha(value):
    return isinstance(value, str) and re.fullmatch(r"[0-9a-f]{64}", value)


def count(value, expected):
    return nonnegative(value) and value == expected


def absolute(value):
    return (isinstance(value, str) and value.startswith("/") and not value.startswith("//")
            and "\0" not in value and str(PurePosixPath(value)) == value
            and ".." not in PurePosixPath(value).parts)


def encoded(value):
    # JSON equality in Python confuses True with 1 and False with 0.
    return json.dumps(value, sort_keys=True, allow_nan=False, separators=(",", ":"))


def validate_cases(report, name, totals, output, image):
    cases = report["cases"]
    require(isinstance(cases, dict) and cases and isinstance(report["selection"], dict)
            and set(cases) == set(report["selection"])
            and len(cases) == sum(totals), f"{name} case selection or total")
    tally, repetitions = Counter(), []
    registered = "unitRunners" in report
    for key, case in cases.items():
        status = case["status"]
        require(nonnegative(status) and case["programId"] == image and key.startswith(name + "/")
                and key != name + "/", f"{name} wrong case program or status")
        label = "passed" if status == 0 else "failed"
        if registered and case.get("kind") != "runner-error":
            label = case["outcome"]
            tests = case["repetitions"]
            require(key == name + "/unit/" + case["unitId"] and case["unitId"] == case["info"]["id"]
                    and label in ("passed", "failed", "skipped") and (label == "failed") == (status != 0)
                    and isinstance(tests, list) and tests, f"{name} invalid registered case")
            repetitions.extend(tests)
            if label == "passed":
                require(all(t["status"] == "passed" and t["body_started"] is True
                            and t["body_completed"] is True for t in tests), f"{name} unexecuted case")
        elif not registered:
            require(key == name + "/" + case["contract"].get("label", name)
                    and check_sha(case["identity"]) and check_sha(case["contractId"]),
                    f"{name} invalid direct test")
        tally[label] += 1
    require([tally[k] for k in ("passed", "failed", "skipped")] == totals, f"{name} case results disagree")
    if not registered:
        require("registeredInvocations" not in report, f"{name} missing unit runner")
        return
    runners = report["unitRunners"]
    require(list(runners) == [name + "/unit"], f"{name} unit runner target")
    runner = runners[name + "/unit"]
    require(runner["program"] == output and runner["programId"] == image
            and nonnegative(runner["exitCode"]) and (runner["exitCode"] == 0) == (totals[1] == 0),
            f"{name} unit runner result")
    raw = runner["report"]
    if raw is None:
        require(totals == [0, 1, 0] and cases[name + "/unit"]["kind"] == "runner-error",
                f"{name} missing unit results")
        return
    require(raw["ok"] is (totals[1] == 0) and count(raw["exit_code"], runner["exitCode"])
            and raw["cancelled"] is False and raw["registration_issues"] == []
            and Counter(map(encoded, raw["tests"])) == Counter(map(encoded, repetitions)),
            f"{name} contradictory unit results")
    by_status = Counter(t["status"] for t in repetitions)
    for key in ("passed", "failed", "skipped"):
        require(all(count(source[key], by_status[key])
                    for source in (raw, runner["invocations"], report["registeredInvocations"])),
                f"{name} invalid registered count")


def validate_product(build, name, sdk, sources):
    output = build["outputs"][name]
    require(absolute(output), f"{name} invalid output")
    product = PurePosixPath(output)
    require(len(product.parents) >= 4 and product.parents[1].name == "native-dag"
            and product.parents[2].name == ".cx", f"{name} unexpected output directory")
    root = product.parents[3]
    stage = product.parent.with_name(".pending-" + product.parent.name)
    link, detail = build["links"][name], build["linkDetails"][name]
    proof = detail["nativeLink"]["proof"]
    sysroot = sdk["root"] + "/sysroot"
    require(isinstance(link, list) and sdk["sysroot"] == sysroot and detail["status"] == "linked"
            and check_sha(detail["outputSha256"]) and proof["accepted"] is True
            and proof["validatedInputs"] is True and proof["validatedImage"] is True
            and proof["linker"] == "cxclinker" and proof["target"] == "linux-x86_64"
            and proof["sdkSysroot"] == sysroot and nonnegative(proof["executableBytes"])
            and proof["executableBytes"] and option(link, "-o") == str(stage / (product.name + ".pending"))
            and option(link, "--sysroot") == sysroot and option(link, "--linker") == "cxclinker"
            and option(link, "--backend") == "native" and option(link, "--compile-device") == "cpu"
            and option(link, "--target") == "linux" and "-ffreestanding" in link
            and option(link, "--sdk-component") == "freestanding-runtime", f"{name} invalid Native link")
    abi = build["abiInputs"]
    require(isinstance(abi, list) and abi and len({a["path"] for a in abi}) == len(abi)
            and all(check_sha(a["digest"]) and absolute(a["path"]) and nonnegative(a["bytes"])
                    and a["bytes"] > 0 for a in abi)
            and sorted(a["path"] for a in abi[1:]) ==
            sorted(arg.split("=", 1)[1] for arg in link if arg.startswith("--native-shared-library=")),
            f"{name} invalid ABI binding")
    graph = build["packageActionGraph"]
    actions = graph["actions"]
    ids = [a["id"] for a in actions]
    packages = [a["package"] for a in actions]
    require(graph["schema"] == "cx-package-action-graph/1" and graph["target"] == "linux-x64"
            and graph["status"] == "resolved" and graph["roots"] == ["product/" + name]
            and ids == graph["order"] and len(ids) == len(set(ids)) and name in packages
            and packages == build["plan"]["order"] and not build["plan"]["blockers"]
            and set(packages) == set(build["packageObjects"]), f"{name} invalid action graph")
    seen, edges = set(), []
    for action in actions:
        needs = action["needs"]
        require(action["id"] == "product/" + action["package"] and action["role"] == "target"
                and action["target"] == "linux-x64" and len(needs) == len(set(needs))
                and set(needs) <= seen, f"{name} invalid dependency order")
        seen.add(action["id"])
        edges.extend((action["id"], dep) for dep in needs)
    require(sorted(edges) == sorted((e["from"], e["to"]) for e in graph["edges"]),
            f"{name} inconsistent dependency edges")
    listed = sorted((pkg, path) for pkg, paths in build["packageObjects"].items() for path in paths)
    units = build["units"]
    require(len({u["object"] for u in units}) == len(units)
            and sorted((u["package"], u["object"]) for u in units) == listed
            and all(PurePosixPath(u["object"]).parent == product.parent
                    and u["stagedObject"] == str(stage / PurePosixPath(u["object"]).name)
                    and absolute(u["source"]) and PurePosixPath(u["source"]).is_relative_to(root) for u in units),
            f"{name} invalid package objects")
    require(sorted(u["source"] for u in units if u["package"] == name) == sorted(str(root / s) for s in sources),
            f"{name} root sources differ")
    archives = build["packageArchives"]
    require(set(archives) == set(packages) - {name}
            and sorted(arg for arg in link if arg.endswith((".o", ".a"))) ==
            sorted(str(stage / PurePosixPath(a).name) for a in [*build["packageObjects"][name], *archives.values()]),
            f"{name} link inputs differ")
    return output, detail["outputSha256"]


def validate_trace(raw, record, name, report, expected_driver):
    # Resolve no recorded pathname against the replay machine. In particular
    # macOS /tmp is a symlink, while the captured commands ran on Linux.
    text = raw.decode("utf-8")
    require(not re.search(r"(?:connect\(|<\.\.\. connect resumed>).*AF_INET", text),
            f"{name} network activity in trace")
    rows = traced_processes(text)
    first = rows[0]
    require(first["argv"] == record["argv"] and first["exe"] == record["argv"][0]
            and first.get("exitCode") == record["exitCode"], f"{name} trace command differs")
    build = report.get("build")
    if build:
        driver = build["compiler"]["nativeSdk"]["driver"]
    else:
        driver = record["driverQueries"][0]["exe"] if record["driverQueries"] else None
    if expected_driver and driver:
        require(driver == expected_driver, f"{name} changed selected driver")
    compiles, links, children, queries, scans = [], [], [], [], []
    for row in rows[1:]:
        args = row["argv"]
        require(row["exe"] == args[0] and absolute(args[0]), f"{name} invalid executable")
        if row["exe"] != driver:
            children.append(row)
        elif "-c" in args:
            compiles.append(row)
        elif "--linker=cxclinker" in args:
            links.append(row)
        elif "-E" in args:
            scans.append(row)
        else:
            require(args[1:] in (["--version"], ["--version", "--json"], ["--backend=native", "--version", "--json"],
                                ["sdk", "inspect", "--root", str(PurePosixPath(driver).parents[1]), "--target",
                                 "linux-x64", "--json", "--component", "freestanding-runtime"])
                    and row.get("exitCode") == 0, f"{name} unexpected driver command")
            queries.append(row)
    require(record["nativeCompiles"] == len(compiles) and record["nativeLinks"] == len(links)
            and not record["catalogProbes"] and encoded(record["unexpectedProcesses"]) == encoded(children)
            and encoded(record["moduleScans"]) == encoded(scans) and encoded(record["driverQueries"]) == encoded(queries),
            f"{name} trace inventory differs")
    if not build:
        require(not children, f"{name} unexpected product process")
        return
    product = PurePosixPath(build["outputs"][name])
    require(record["cwd"] == str(product.parents[3]) and children and
            all(row["exe"] == str(product) for row in children), f"{name} wrong executed product")

    case = next(iter(report.get("unitRunners", report["cases"]).values()))
    require(children[0]["argv"] == [str(product), *case["arguments"]]
            and (record["exitCode"] != 0 or children[0].get("exitCode") == 0)
            and children[0].get("cwd") == case.get("directory", case.get("workingDirectory")),
            f"{name} test command differs")
    objects = {option(r["argv"], "-o"): r for r in compiles}
    require(len(objects) == len(compiles), f"{name} repeated object output")
    sdk = build["compiler"]["nativeSdk"]
    for unit in build["units"]:
        action = objects.get(unit["stagedObject"])
        require(action and action.get("exitCode") == 0 and option(action["argv"], "-c") == unit["source"]
                and option(action["argv"], "--sysroot") == sdk["sysroot"]
                and option(action["argv"], "--backend") == "native"
                and option(action["argv"], "--compile-device") == "cpu"
                and option(action["argv"], "--target") == "linux"
                and option(action["argv"], "--sdk-component") == "freestanding-runtime"
                and "-ffreestanding" in action["argv"] and "--strict" not in action["argv"], f"{name} missing or changed Native compile")
    args = build["links"][name]
    facts = PurePosixPath(option(args, "-o")).with_name(product.name + ".native-link-facts.json")
    require(sum(row["argv"] == [driver, *args, "--link-facts", str(facts)] and row.get("exitCode") == 0
                for row in links) == 1, f"{name} missing or changed Native link")


def outcome(report, name, sources):
    """Check that the test report describes a fresh, linked Native product."""
    require(count(report.get("schema"), 1) and report.get("command") == "test"
            and "error" not in report and "ok" not in report and report.get("target") == "linux-x64"
            and report.get("execution") == "native", f"{name} invalid test command")
    totals = [report[key] for key in ("passed", "failed", "skipped")]
    require(all(map(nonnegative, totals)), f"{name} invalid case counts")
    build = report["build"]
    compiler = build["compiler"]
    sdk = compiler["nativeSdk"]
    units = build["units"]
    require(count(build["schema"], 1) and build["status"] == "linked" and build["bootstrapStage"] == "S40"
            and build["nativePackageMode"] == "ordinary-native"
            and build["plan"]["roots"] == [name] and build["plan"]["target"] == "linux-x64"
            and name in build["links"] and "--linker=cxclinker" in build["links"][name],
            f"{name} invalid build or root")
    require(compiler["engine"] == "native" and compiler["family"] == "cxc"
            and compiler["compileDevice"]["selected"] == "cpu"
            and compiler["frontend"] == "CXCfronted" and compiler["frontendSha256"] == compiler["driverSha256"]
            and check_sha(compiler["driverSha256"]) and sdk["accepted"] is True
            and sdk["target"] == "linux-x64" and sdk["backend"] == "native"
            and sdk["profile"] == "native-freestanding-runtime" and
            sdk["driver"] == sdk["root"] + "/bin/cxc" and absolute(sdk["root"]),
            f"{name} invalid compiler or SDK")
    require(isinstance(units, list) and len(units) > 0 and nonnegative(build["compiled"]) and build["compiled"] == len(units)
            and nonnegative(build["cached"]) and build["cached"] == 0, f"{name} not a cold build")
    for unit in units:
        require(unit["mode"] == "ordinary-native" and unit["state"] == "compiled"
                and check_sha(unit["objectSha256"]) and nonnegative(unit["objectBytes"])
                and unit["objectBytes"] > 0,
                f"{name} missing object evidence")
    output, image = validate_product(build, name, sdk, sources)
    validate_cases(report, name, totals, output, image)
    graph = build["packageActionGraph"]
    passed = totals[0] > 0 and totals[1:] == [0, 0]
    return {"passed": passed, "cases": totals, "translationUnits": len(units),
            "packages": len(graph["actions"]), "driverSha256": compiler["driverSha256"],
            "sdkRoot": sdk["root"], "abi": [i["digest"] for i in build["abiInputs"]]}


def observe(directory, name, sources, baseline, *, expected_driver=None):
    data = read(directory / (name + ".stdout"))
    rec = directory / (name + ".json")
    result = {"reportSha256": sha(data), "evidence": "report"}
    report = parse(data)
    require(isinstance(report, dict) and not rec.is_symlink(), f"{name} invalid report or receipt")
    record = None
    if rec.exists():
        receipt = read(rec)
        record = parse(receipt)
        trace = read(directory / (name + ".trace"))
        stderr = read(directory / (name + ".stderr"))
        for channel, content in (("stdout", data), ("stderr", stderr), ("trace", trace)):

            require(sha(content) == record[channel + "Sha256"], f"{name} changed {channel}")
        args = record["argv"]
        require(isinstance(args, list) and len(args) == 17 and all(isinstance(a, str) for a in args)
                and absolute(args[0]) and absolute(record["cwd"]) and args[1:7] == ["test", "--package", name, "--offline", "--json", "-j"]
                and re.fullmatch(r"[1-9][0-9]*", args[7]) and args[8:] ==
                ["--mode", "ordinary-native", "--bootstrap-stage", "S40", "--compiler",
                 "cxc", "--compile-device", "cpu", "--rebuild"], f"{name} unexpected command")
        require(record.get("package",name) == name and nonnegative(record["elapsedNs"]) and
                nonnegative(record["nativeCompiles"]) and nonnegative(record["nativeLinks"]) and
                record["timedOut"] is False and type(record["exitCode"]) is int and
                type(record["tracedExitCode"]) is int and
                record["exitCode"] == record["tracedExitCode"] and record["externalConnectAttempts"] == [],
                f"{name} trace or exit mismatch")
        result.update(evidence="command+report", elapsedNs=record["elapsedNs"],
                      exitCode=record["exitCode"], cx=args[0], jobs=int(args[7]),
                      receiptSha256=sha(receipt), traceSha256=record["traceSha256"])
        validate_trace(trace, record, name, report, expected_driver)
        if record["exitCode"] != 0:
            require(record.get("succeeded", False) is False, f"{name} contradictory command result")
            if "build" in report:
                require(outcome(report, name, sources)["cases"][1] > 0,
                        f"{name} no failing test for failed command")
            else:
                require(report.get("command") == "test" and report.get("format") == "cx-error/1"
                        and report.get("ok") is False and report.get("status") == "failed"
                        and count(report.get("exitCode"), record["exitCode"]), f"{name} invalid failed command")
            result.update(passed=False, failure="command", nativeCompiles=record["nativeCompiles"])
            return result
        require(record["nativeLinks"] >= 1 and record["nativeCompiles"] >= 1,
                f"{name} missing Native work")
    else:
        require(not baseline, f"{name} baseline requires full command evidence")
    result.update(outcome(report, name, sources))
    if record is not None:
        # A toolchain test may itself ask CXC to compile a second product.
        # Preserve those nested invocations separately from package actions.
        require(result["cases"][1] == 0 and record["nativeCompiles"] >= result["translationUnits"] and
                record.get("succeeded", result["passed"]) is result["passed"] and
                encoded(record.get("cases", result["cases"])) == encoded(result["cases"]),
                f"{name} command disagrees with test report")
        result["tracedCompiles"] = record["nativeCompiles"]
        result["tracedLinks"] = record["nativeLinks"]
    return result


def release_inputs(evidence, projects, joint):
    products = read(evidence / "products.json")
    bound = joint["inputs"]["cx_products"]
    require(sha(products) == bound["sha256"] and count(bound["bytes"], len(products)), "unbound release drivers")
    drivers = parse(products)
    require(joint["schema"] == "cx.s40-native-joint.v1" and drivers["schema"] == "cx.s40-g6-products.v1"
            and drivers["accepted"] is True and drivers["stage"] == joint["stage"] == "S40"
            and drivers["device"] == joint["device"] == "cpu" and drivers["mode"] == joint["mode"]
            and drivers["target"] == joint["target"] and drivers["x1"] == joint["x1"]
            and drivers["n2"] == joint["driver"] == joint["compilerGenerations"][-1]
            and drivers["cxReceipt"] == joint["inputs"]["cx_receipt"]["path"]
            and drivers["cxcReceipt"] == joint["inputs"]["cxc_receipt"]["path"]
            and check_sha(drivers["n2Sha256"]) and check_sha(drivers["x1Sha256"]), "wrong release pair")
    selected = joint["cxSelectedProjects"]
    selection, tests = drivers["selection"], drivers["tests"]
    require(selection.keys() == projects.keys() and set(tests) < set(selected)
            and len(selected) == len(tests) + 1, "release selection differs")
    for name, sources in projects.items():
        row = selection[name]
        role = "additional" if name in tests else "self-use" if name in selected else "not selected"
        require(row["selection"] == role and row["sources"] == sources
                and row["manifest"] == f"packages/{name}/cx.toml", f"{name} release package differs")
        if role == "additional":
            record = parse(read(evidence / "baseline" / (name + ".json")))
            require(encoded(tests[name]) == encoded(record), f"{name} changed release receipt")
        elif role == "self-use":
            step = joint["selfUse"]
            build = parse(read(evidence / "baseline" / (name + ".stdout")))["build"]
            require(step["status"] == "accepted" and step["x1"] == joint["x1"]
                    and step["productTest"] == build["outputs"][name]
                    and step["productTestSha256"] == build["linkDetails"][name]["outputSha256"],
                    f"{name} changed self-use product")
    return drivers


def inventory(folder):
    require(folder.is_dir() and not folder.is_symlink(), f"invalid evidence directory {folder}")
    names = {p.stem for p in folder.glob("*.stdout")}
    for path in folder.iterdir():
        if path.suffix in (".stdout", ".stderr", ".trace", ".json"):
            require(path.stem in names and not path.is_symlink() and path.is_file(),
                    f"orphan or indirect evidence {path}")
    return names


def summarize(evidence, original, current):
    projects = package_list(original)
    latest = package_list(current)
    require(projects.keys() == latest.keys(), "current project set differs from baseline")
    joint_data = read(evidence / "joint.json")
    joint = parse(joint_data)
    selected, unselected = joint["cxSelectedProjects"], joint["cxUnselectedProjects"]
    require(isinstance(selected, list) and isinstance(unselected, list) and joint["accepted"] is True and joint["status"] == "accepted" and
            joint["mode"] == "ordinary-native" and joint["target"] == "linux-x64" and
            len(selected) + len(unselected) == len(projects) and
            set(selected + unselected) == projects.keys(), "invalid joint partition")
    drivers = release_inputs(evidence, projects, joint)
    base = evidence / "baseline"
    require(inventory(base) == projects.keys(), "incomplete baseline")
    rows = {}
    for name in sorted(projects):
        result = observe(base, name, projects[name], True, expected_driver=joint["driver"])
        require(result["cx"] == joint["x1"], f"{name} changed CX driver")
        if result["exitCode"] == 0:
            require(result["driverSha256"] == drivers["n2Sha256"], f"{name} changed CXC driver")
        if name in selected:
            require(result["passed"], f"{name} inconsistent release observation")
        rows[name] = {"baseline": result, "trials": []}
    trials = evidence / "trials"
    require(trials.is_dir() and not trials.is_symlink(), "invalid trials directory")
    for cycle in sorted(trials.iterdir()):
        for name in sorted(inventory(cycle)):
            require(name in latest and name in rows, f"unknown test {name}")
            observation = observe(cycle, name, latest[name], False)
            rows[name]["trials"].append({"cycle": cycle.name, **observation})
    successes = {name for name, row in rows.items() if row["baseline"]["passed"]}
    recovered, outstanding = {}, []
    for name in sorted(rows.keys() - successes):
        observations = [x for x in rows[name]["trials"] if x["passed"]]
        if observations:
            recovered[name] = observations[-1]
        else:
            outstanding.append(name)
    return {"schema": "cx.s40blood-census.v1", "jointSha256": sha(joint_data),
            "baseline": {"x1Sha256": drivers["x1Sha256"], "n2Sha256": drivers["n2Sha256"],
                         "selected": len(projects), "passed": len(successes),
                         "previouslySelected": len(selected), "failedOrSkipped": len(projects) - len(successes)},
            "development": {"individualRecoveries": len(recovered), "unresolved": outstanding,
                            "evidence": dict(Counter(x["evidence"] for x in recovered.values())),
                            "combinedCandidateVerified": False},
            "projects": rows}


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("evidence", type=Path)
    p.add_argument("--release", type=Path, required=True, help="S40 CX source tree")
    p.add_argument("--current", type=Path, default=Path(__file__).resolve().parents[1])
    args = p.parse_args()
    print(json.dumps(summarize(args.evidence, args.release, args.current), indent=2, sort_keys=True))


if __name__ == "__main__":
    main()
