#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Exercise record_call in a real CX object closure without extending Native CLI scope."""
import argparse
import hashlib
import json
import os
import re
from pathlib import Path
import shutil
import subprocess
import sys
import time

sys.path.insert(0, str(Path(__file__).resolve().parents[1]/"tools"))
from native_bootstrap_evidence import physical_elf, traced_processes


def require(condition, message):
    if not condition:
        raise ValueError(message)


def sha(data):
    return hashlib.sha256(data).hexdigest()


def digest(path):
    return sha(path.read_bytes())


def load(path):
    return json.loads(path.read_bytes())


def save(path, value):
    with path.open("x") as stream:
        json.dump(value, stream, sort_keys=True, indent=2)
        stream.write("\n")


def run(a, directory, label, argv, *, cwd=None, child_error=False, trace=False):
    argv = list(map(str, argv))
    prefix = [str(a.runner)] if a.runner else []
    if trace:
        prefix.extend([str(a.strace), "--seccomp-bpf", "-f", "-s", "65536",
                       "-e", "trace=execve,execveat,chdir", "-o", str(directory/(label+".trace"))])
    env = dict(os.environ, CX_CXC=str(a.cxc), CX_PRODUCT=str(a.cx),
               CX_NATIVE_ABI_FILE=str(a.abi), CX_INPUT_ROOT=str(a.workspace), CX_RECORD_OUTPUT=str(a.output),
               CX_ABI_ROOT=str(Path(load(a.abi)["includeDirectories"][0]).parent), LC_ALL="C", NO_COLOR="1")
    env.pop("CX_RECORD_CHILD_FAIL", None)
    if not a.runner:
        env["PATH"] = str(a.cxc.parent)
    if child_error:
        env["CX_RECORD_CHILD_FAIL"] = "1"
    start = time.time_ns()
    proc = subprocess.run(prefix+argv, capture_output=True, cwd=cwd or directory, env=env, timeout=240)
    stop = time.time_ns()
    outputs = {}
    for name, data in (("stdout", proc.stdout), ("stderr", proc.stderr)):
        path = directory/(label+"."+name)
        path.write_bytes(data)
        outputs[name+"Sha256"] = sha(data)
    if trace:
        outputs["traceSha256"] = digest(directory/(label+".trace"))
    save(directory/(label+".json"), dict(argv=argv, cwd=str(cwd or directory), exitCode=proc.returncode,
         childError=child_error, startNs=start, stopNs=stop, **outputs))
    return proc


def succeeded(proc):
    require(proc.returncode == 0, (proc.returncode, proc.stderr[:1200], proc.stdout[:600]))


def prepare(a):
    a.output.mkdir(parents=False, exist_ok=False)
    base = a.output
    shutil.copyfile(a.abi, base/"abi.json")
    a.abi = base/"abi.json"
    require(set(load(a.abi)["libraries"]) == {"c"}, "supply the local libc-only ABI for the child")
    receipt = load(a.build)
    cache = load(a.receipt)
    main = a.workspace/"src/main.cpp"
    scenario = a.workspace/"src/scenario.cpp"
    product = Path(receipt["outputs"]["cx"])
    require(receipt["status"] == "linked" and receipt["nativePackageMode"] == "ordinary-native"
            and receipt["bootstrapStage"] == "S40" and receipt["cached"] == 0
            and receipt["compiler"]["nativeSdk"]["driver"] == str(a.cxc)
            and receipt["compiler"]["driverSha256"] == digest(a.cxc) == cache["context"]["driverDigest"]
            and receipt["linkDetails"]["cx"]["outputSha256"] == digest(a.cx) == digest(product),
            "unbound cold build, installed compiler or CX product")
    actions = cache["actions"]
    entry = actions["tu/cx/src/main.cpp"]["action"]
    flags = entry["arguments"]
    require(entry["directory"] == str(a.workspace) and flags[-2:] == ["-c", str(main)]
            and "--backend=native" in flags and "--compile-device=cpu" in flags
            and "--strict" not in flags, "wrong main translation unit")
    units = {Path(u["source"]): u for u in receipt["units"]}
    for path in (main, scenario):
        row = units[path]
        sidecar = Path(row["dependencyReport"])
        require(digest(sidecar) == row["dependencySha256"]
                and {i["path"]: i["sha256"] for i in load(sidecar)["inputs"]}[str(path)] == digest(path),
                f"production input changed {path}")
    original = [Path(f) for f in receipt["packageObjects"]["cx"]]
    libraries = [Path(receipt["packageArchives"][key]) for key in receipt["orderedLibraries"]]
    original += libraries
    link = receipt["links"]["cx"]
    pending = product.parent.with_name(".pending-"+product.parent.name)
    require(link[:len(original)] == [str(pending / p.name) for p in original]
            and link[-2:] == ["-o", str(pending/"cx.pending")] and "--linker=cxclinker" in link,
            "different link order or transaction")
    saved = actions["link"]["action"]["objects"]
    require(len(saved) == len(original) == len(set(original)), "different link inventory")
    for p, metadata in zip(original, saved):
        require(p.parent == product.parent and p.is_file() and not p.is_symlink()
                and p.stat().st_size == metadata["bytes"] and digest(p) == metadata["digest"],
                f"production object changed {p.name}")
    replacement = base/"probe.o"
    driver = base/"s40blood_record_call.cpp"
    shutil.copyfile(Path(__file__).with_name(driver.name), driver)
    succeeded(run(a, base, "compile", [a.cxc, *flags[:-2], "-c", driver, "-o", replacement,
                  "--dependency-facts="+str(base/"probe.deps.json"),
                  "--diagnostic-facts="+str(base/"probe.diag.json")]))
    diag, deps = load(base/"probe.diag.json"), load(base/"probe.deps.json")
    require(diag["accepted"] and diag["complete"] and deps["accepted"] and deps["complete"]
            and deps["source"] == str(driver) and deps["objectBytes"] == physical_elf(replacement, 1),
            "test main compilation rejected")
    selected = list(original)
    selected[selected.index(Path(units[main]["object"]))] = replacement
    require(Path(units[scenario]["object"]) in selected, "missing production scenario implementation")
    succeeded(run(a, base, "link", [a.cxc, *selected, *link[len(original):-2], "-o", base/"probe",
                  "--link-facts", base/"probe.link.json"]))
    proof = load(base/"probe.link.json")["proof"]
    require(proof["accepted"] and proof["validatedImage"] and
            proof["executableBytes"] == physical_elf(base/"probe", 2), "test image was not validated")
    save(base/"binding.json", dict(cx=digest(a.cx), cxc=digest(a.cxc), testMain=digest(driver),
         build=digest(a.build), receipt=digest(a.receipt), probe=digest(base/"probe"),
         scenario=units[scenario]["objectSha256"], objects=len(original)-1-len(libraries), libraries=len(libraries)))


MANIFEST = """[package]
name = "record-call"
version = "0.1.0"
cpp = 29

[toolchain]
channel = "preview"
compiler = "cxc"

[native]
kind = "app"
modules = true
output = "record-call"
sources = ["sample.cppm", "main.cpp"]

[native.module-interfaces]
"sample.cppm" = "PUBLIC"
"""
SAMPLE = """module;
#include <cstdlib>
export module recordsample;

export extern "C++" {
inline int sample_answer() {
    if (std::getenv("CX_RECORD_CHILD_FAIL"))
        std::exit(17);
    return 6 * 7;
}
}
"""


def build_child(a):
    base = a.output
    cwd = base/"workspace"
    cwd.mkdir()
    (cwd/"cx.toml").write_text(MANIFEST)
    (cwd/"sample.cppm").write_text(SAMPLE)
    generated = run(a, base, "generate", [base/"probe", "generate"], cwd=cwd)
    succeeded(generated)
    require(b"import recordsample;" in generated.stdout and b"sample_answer()" in generated.stdout,
            "missing real compact expression")
    (cwd/"main.cpp").write_bytes(generated.stdout)
    unsupported = run(a, base, "boundary", [a.cx, "evidence", "call", "sample_answer()", "--import",
                          "recordsample", "--save", "recorded-call", "--expect", "42",
                          "--compiler", "cxc", "--offline", "--json"], cwd=cwd)
    require(unsupported.returncode == 1 and
            b"native CXC currently supports selected local source-only project targets" in
            unsupported.stdout + unsupported.stderr and not (cwd/".cx/scenarios").exists(),
            ("unexpected Native call scope", unsupported.stdout[:300], unsupported.stderr[:300]))
    built = run(a, base, "child", [a.cx, "build", "--offline", "--json", "-j", "1", "--mode",
                "ordinary-native", "--bootstrap-stage", "S40", "--compiler", "cxc", "--compile-device", "cpu"],
                cwd=cwd, trace=True)
    succeeded(built)
    (cwd/"child-build.json").write_bytes(built.stdout)


def observe(a):
    base, cwd = a.output, a.output/"workspace"
    folder = cwd/".cx/scenarios/recorded-call"
    history = folder/"history"
    command = [base/"probe", "observe"]
    succeeded(run(a, base, "success", command, cwd=cwd, trace=True))
    require(len(list(history.glob("*.json"))) == 1, "no first publication")
    failed = run(a, base, "failed", command, cwd=cwd, child_error=True, trace=True)
    require(failed.returncode == 1 and len(list(history.glob("*.json"))) == 2, "missing failed call")
    old = folder/"kept"
    history.rename(old)
    obstacle = b"not a writable directory"
    try:
        history.write_bytes(obstacle)
        blocked = run(a, base, "blocked", command, cwd=cwd, trace=True)
        require(blocked.returncode == 73 and not blocked.stdout and history.read_bytes() == obstacle,
                "failed publication reported success or altered blocker")
    finally:
        history.unlink(missing_ok=True)
        old.rename(history)
    succeeded(run(a, base, "history", [a.cx, "evidence", "scenario", "history", "recorded-call", "--json"],
                  cwd=cwd, trace=True))


def publication_error(raw, using_runner):
    # Keep the original stream hash. A container supervisor can emit a line
    # after the program exits. This may never replace a diagnostic or exit code.
    first, _, tail = raw.partition(b"\n")
    message = json.loads(first, object_pairs_hook=lambda pairs: pairs)
    require(isinstance(message, list) and len(message) == 2
            and all(type(item) is tuple for item in message)
            and {key for key, value in message} == {"code", "message"}
            and dict(message)["code"] == "write" and type(dict(message)["message"]) is str
            and dict(message)["message"], "wrong publication error")
    if tail:
        require(using_runner and re.fullmatch(
            rb'time="[0-9]{4}-[0-9]{2}-[0-9]{2}T[0-9]{2}:[0-9]{2}:[0-9]{2}(?:Z|[+-][0-9]{2}:[0-9]{2})" '
            rb'level=error msg="forward signal child exited" error="ttrpc: closed"\n', tail),
            "unexpected output after the write error")
    return tail.decode("ascii").rstrip("\n")


def verify(a):
    base, cwd = a.output, a.output/"workspace"
    binding = load(base/"binding.json")
    require(binding["cx"] == digest(a.cx) and binding["cxc"] == digest(a.cxc)
            and binding["build"] == digest(a.build) and binding["receipt"] == digest(a.receipt)
            and binding["probe"] == digest(base/"probe")
            and digest(a.abi) == digest(base/"abi.json")
            and binding["testMain"] == digest(base/"s40blood_record_call.cpp")
            == digest(Path(__file__).with_name("s40blood_record_call.cpp")),
            "different product, compiler, receipts or test driver")
    events = {}
    for label, expected in (("compile", 0), ("link", 0), ("generate", 0), ("boundary", 1),
                            ("child", 0), ("success", 0), ("failed", 1), ("blocked", 73), ("history", 0)):
        event = events[label] = load(base/(label+".json"))
        require(event["exitCode"] == expected and event["childError"] is (label == "failed")
                and all(event[k+"Sha256"] == digest(base/(label+"."+k)) for k in ("stdout", "stderr")),
                "incorrect "+label+" execution")

    def launches(label):
        path = base/(label+".trace")
        event = events[label]
        rows = traced_processes(path.read_text())
        require(event["traceSha256"] == digest(path) and event["cwd"] == str(cwd)
                and rows[0]["argv"] == event["argv"] and rows[0]["exitCode"] == event["exitCode"]
                and all(row["exe"] == row["argv"][0] for row in rows), "trace mismatch "+label)
        return rows

    original = load(a.build)
    linked = original["packageObjects"]["cx"]
    libraries = [original["packageArchives"][name] for name in original["orderedLibraries"]]
    table = {u["source"]: u for u in original["units"]}
    main = table[str(a.workspace/"src/main.cpp")]["object"]
    scenario = table[str(a.workspace/"src/scenario.cpp")]["object"]
    inputs = [str(base/"probe.o") if p == main else p for p in linked] + libraries
    flags = original["links"]["cx"][len(inputs):-2]
    require(events["link"]["argv"] == [str(a.cxc), *inputs, *flags, "-o", str(base/"probe"),
                                       "--link-facts", str(base/"probe.link.json")]
            and binding["objects"] == len(linked)-1 and binding["libraries"] == len(libraries)
            and scenario in inputs and digest(Path(scenario)) == binding["scenario"]
            and load(base/"probe.link.json")["proof"]["validatedImage"] is True,
            "different production link")
    require(events["boundary"]["argv"][0:3] == [str(a.cx), "evidence", "call"]
            and load(base/"boundary.stdout")["error"]["code"] == "compiler"
            and b"native CXC currently supports selected local source-only project targets"
                in (base/"boundary.stdout").read_bytes(), "Native call boundary changed")
    require((cwd/"cx.toml").read_text() == MANIFEST and (cwd/"sample.cppm").read_text() == SAMPLE
            and digest(cwd/"main.cpp") == events["generate"]["stdoutSha256"]
            and digest(cwd/"child-build.json") == events["child"]["stdoutSha256"],
            "different module or generated source")
    build = load(cwd/"child-build.json")
    image = Path(build["outputs"]["record-call"])
    child = launches("child")
    require(child[0]["exe"] == str(a.cx) and all(q["exe"] == str(a.cxc) and q["exitCode"] == 0
            for q in child[1:]) and sum("-c" in q["argv"] for q in child) == 2
            and sum("--linker=cxclinker" in q["argv"] for q in child) == 1
            and build["nativePackageMode"] == "ordinary-native" and build["bootstrapStage"] == "S40"
            and build["status"] == "linked" and build["compiled"] == 2 and build["cached"] == 0
            and build["compiler"]["driverSha256"] == binding["cxc"]
            and [u.get("module") for u in build["units"]] == ["recordsample", None]
            and all(digest(Path(u["object"])) == u["objectSha256"] for u in build["units"])
            and build["linkDetails"]["record-call"]["outputSha256"] == digest(image)
            and physical_elf(image, 2) > 0, "not the real module child build")
    folder = cwd/".cx/scenarios/recorded-call"
    spec = load(folder/"scenario.json")
    require(spec == {"schema": 1, "cpp": 29, "compiler": "cxc", "target": "linux-x64",
                     "package": "record-call", "modules": ["recordsample"], "name": "recorded-call",
                     "expected": 42, "expression": "sample_answer()"}, "incorrect contract")
    compact = lambda value: sha(json.dumps(value, sort_keys=True, separators=(",", ":")).encode())
    program = compact([u["objectSha256"] for u in build["units"]])
    sources = {name: digest(cwd/name) for name in ("sample.cppm", "main.cpp")}
    observations = []
    runner_notice = ""
    for label, status in (("success", 0), ("failed", 17), ("blocked", 0)):
        event = events[label]
        rows = launches(label)
        require(rows[0]["argv"] == [str(base/"probe"), "observe"] and len(rows) == 4
                and all(r["exe"] == str(a.cxc) and r["exitCode"] == 0 for r in rows[1:3])
                and rows[-1]["argv"] == [str(image)] and rows[-1]["cwd"] == str(cwd)
                and rows[-1]["exitCode"] == status, "wrong child for " + label)
        if label == "blocked":
            runner_notice = publication_error((base/"blocked.stderr").read_bytes(), bool(a.runner))
            require(not (base/"blocked.stdout").read_bytes(),
                    "write failure was hidden")
            continue
        row = load(base/(label+".stdout"))
        require(row["scenario"] == spec and row["contractId"] == compact(spec)
                and row["program"] == program and row["binary"] == digest(image)
                and row["sources"] == sources and row["serializer"] == "compact"
                and row["compiler"]["driverSha256"] == binding["cxc"]
                and row["bindingStatus"] == "not-collected" and row["completeApplicationChecked"] is False
                and row["exitCode"] == status and row["status"] == ("failed" if status else "passed")
                and (("actual" not in row) if status else row["actual"] == 42)
                and event["startNs"] // 1000000 <= row["unixMs"] <= event["stopNs"] // 1000000
                and 0 < row["elapsedMs"] <= (event["stopNs"] - event["startNs"]) / 1e6,
                "incorrect measured or published observation")
        observations.append(row)
    history = sorted((folder/"history").iterdir())
    require(observations[0]["unixMs"] < observations[1]["unixMs"] and len(history) == 2
            and all(not p.is_symlink() and p.name.startswith(str(row["unixMs"])+"-") and p.suffix == ".json"
                    and p.read_bytes() == (base/(label+".stdout")).read_bytes()
                    for p, row, label in zip(history, observations, ("success", "failed")))
            and len(launches("history")) == 1 and events["history"]["argv"] ==
                [str(a.cx), "evidence", "scenario", "history", "recorded-call", "--json"]
            and load(base/"history.stdout") == observations, "history differs from original observations")
    return {"schema": "cx.s40blood-record-call.v1", "binding": binding,
            "testMainOnly": True, "nativeEvidenceCallAccepted": False, "child": digest(image),
            "childExits": [0, 17, 0], "publicationError": "write",
            **({"blockedRunnerNotice": runner_notice} if runner_notice else {}),
            "history": [{k: row[k] for k in ("status", "exitCode", "unixMs", "elapsedMs")}
                        for row in observations]}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("cx", "cxc", "build", "workspace", "abi", "output"):
        parser.add_argument("--"+name, required=True, type=Path)
    parser.add_argument("--runner", type=Path)
    parser.add_argument("--strace", type=Path, default=Path("/usr/bin/strace"))
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--verify", action="store_true", help="only inspect an existing capture")
    mode.add_argument("--summarize", action="store_true",
                      help="verify a completed capture missing its summary without running commands")
    a = parser.parse_args()
    for key, value in vars(a).items():
        if isinstance(value, Path):
            setattr(a, key, value.resolve())
    a.receipt, = (a.workspace/".cx/native-incremental").glob("*.json")
    require(not a.output.is_relative_to(a.workspace), "use a dedicated output outside the production DAG")
    if not a.verify and not a.summarize:
        prepare(a)
        build_child(a)
        observe(a)
    result = verify(a)
    if a.verify:
        require(result == load(a.output/"summary.json"), "changed recorded result")
    else:
        save(a.output/"summary.json", result)
    print(json.dumps(result, indent=2))


if __name__ == "__main__":
    main()
