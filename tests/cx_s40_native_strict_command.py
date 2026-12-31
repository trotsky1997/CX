#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Verify the focused Native command build and its fresh Linux task captures."""
import argparse
import json
import struct
from pathlib import Path


def read(path):
    return json.loads(path.read_bytes())


def check(condition, where):
    if not condition:
        raise AssertionError(where)


def elf(path, kind, size):
    with path.open("rb") as stream:
        header = stream.read(64)
    check(path.stat().st_size == size >= 64 and header[:6] == b"\x7fELF\x02\x01"
          and struct.unpack_from("<HH", header, 16) == (kind, 62), path)


def build_contract(build):
    for unit in ("arguments", "command", "evidence", "report_json", "historical_receipt",
                 "view", "inventory", "main"):
        stem = "formal_" + unit
        deps = read(build / (stem + ".deps.json"))
        diag = read(build / (stem + ".diag.json"))
        check(all(d["target"] == "linux-x64" and d["accepted"] and d["complete"]
                  and Path(d["source"]).parts[-2:] == ("src", stem + ".cpp") for d in (deps, diag))
              and deps["safety"] == "ordinary-native" and deps["cxxEdition"] == 29
              and deps["object"] == stem + ".o" and diag["frontend"] == "CXCfronted"
              and diag["diagnosticCount"] == diag["omittedDiagnostics"] == 0, stem)
        elf(build / (stem + ".o"), 1, deps["objectBytes"])
    link = read(build / "link.json")
    proof = link["proof"]
    check(link["requested"] == "cpu" and proof["linker"] == "cxclinker" and proof["accepted"]
          and proof["validatedInputs"] and proof["validatedImage"]
          and proof["target"] == "linux-x86_64" and proof["sdkScope"] == "native-sdk-installed-v1",
          "link proof")
    elf(build / "strict-command", 2, proof["executableBytes"])
    help_doc = read(build / "help.json")
    check(help_doc == read(build / "grouped-help.json") and help_doc["schema"] == "cx.strict.help.v2"
          and "--no-exceptions" in help_doc["usage"], "grouped check help")
    check(int((build / "formal_command_contract.rc").read_text()) == 42, "argument contract")


def capture(results, name, status, code):
    record = read(results / (name + ".json"))
    check(not (results / (name + ".err")).read_bytes()
          and int((results / (name + ".rc")).read_text()) == record["exitCode"] == code
          and record["status"] == status and record["fullStrict"] is False
          and record["finalAdmission"] is False, name)
    return record


def task(results, name, status, code, sources):
    directory = results / name
    rec = capture(results, name, status, code)
    observe = name in ("observe", "unguarded")
    grouped = len(sources) > 1 and not observe
    accepted = status == "verified-scoped"
    compiler_exit = 0 if observe or accepted else 1
    check((directory / "receipt.json").read_bytes() == (results / (name + ".json")).read_bytes()
          and rec["schema"] == ("cx.strict.group-task.v1" if grouped else "cx.strict.task.v2")
          and rec["operation"] == ("observe" if observe else "check")
          and rec["scopedStrictAccepted"] is accepted
          and [Path(p).name for p in rec["sources"]] == sources, name)
    version = read(directory / "version.stdout")
    sdk = read(directory / "sdk.stdout")
    check(version["backend"] == sdk["backend"] == "native" and version["gnuDriver"] is None
          and sdk["accepted"] and sdk["root"] == rec["sdkRoot"] == rec["selectedSdk"]
          and version["executable"] == rec["compiler"] == sdk["driver"], name)
    actions = rec["discovery"] + [rec["compilerAction"]]
    check(rec["discoveryActions"] == 2 and rec["compilerActions"] == 1
          and [a["role"] for a in actions] == ["version", "sdk", "compiler"]
          and [a["exitCode"] for a in actions] == [0, 0, compiler_exit]
          and rec["compilerExit"] == compiler_exit and all(
              a["launchResult"] == 0 and a["argv"][0] == rec["compiler"] for a in actions), name)
    args = rec["argv"]
    check(args == actions[-1]["argv"] and {"--backend=native", "--compile-device=cpu", "-ffreestanding",
          "-nostdinc", "-nostdinc++", "--sysroot=" + rec["sysroot"]}.issubset(args)
          and ("--strict" in args) == (not observe) and ("--strict-program" in args) == grouped
          and args[args.index("-c") + 1:] == rec["sources"] + ["-o", rec["raw"]["object"]], name)
    obj = directory / ("program.o" if observe else "combined.obj" if grouped else "source.obj")
    check(Path(rec["raw"]["object"]) == Path(rec["directory"]) / obj.name, name)
    if compiler_exit:
        check(not obj.exists() and len(rec["diagnostics"]) == 1, name)
    else:
        check(not rec["diagnostics"], name)
        elf(obj, 1, obj.stat().st_size)
    if observe:
        proof = rec["formalProof"]
        check(proof == read(directory / "program.json")["formalProof"]
              and proof["status"] == ("observed" if name == "observe" else "not-applicable")
              and proof["finalAdmission"] is False and rec["programComplete"] is False
              and proof["obligations"][-1]["state"] == "pending", name)
        return
    if name == "semantic":
        diag = read(directory / "diagnostics.json")["diagnostics"][0]
        check("safety" not in rec and diag["stage"] == "semantic" and all(
              rec["diagnostics"][0][key] == diag[key] for key in ("severity", "stage", "message", "range")), name)
        return
    rows = [json.loads(row) for row in (directory / "safety.jsonl").read_bytes().splitlines()]
    safety = rec["safety"]
    summary = safety["summary"]
    check(rows[0] == safety["policy"] and rows[-1] == summary and summary["accepted"] is accepted
          and rows[1:-1] == safety.get("discharged", safety["diagnostics"])
          and summary["objectBytes"] == (obj.stat().st_size if accepted else 0), name)
    if not accepted:
        diag = rec["diagnostics"][0]
        check(diag["code"] == ("CXN0001" if code == 3 else "CXN1003")
              and diag["unsupported"] is (code == 3), name)
    if grouped and accepted:
        own = read(directory / "ownership.json")
        check(own == rec["ownership"] and own["sources"] == rec["sources"]
              and own["objectBytes"] == obj.stat().st_size and own["accepted"], name)
        if name == "profiled":
            check(rec["exceptionProfile"] == "no-language-eh" and args.count("-fno-exceptions") == 1
                  and rec["groupScope"] == "grouped-expected-closed-program-v1"
                  and summary["groupedExpectedFinalAdmission"] is True
                  and own["work"]["pendingRowsDischarged"] == len(safety["discharged"]) == 7, name)
        else:
            check("-fno-exceptions" not in args and own["cxxEdition"] == 26, name)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("build", type=Path)
    parser.add_argument("results", type=Path)
    options = parser.parse_args()
    build_contract(options.build)
    results = options.results
    for name, status, code, sources in (
        ("safe", "verified-scoped", 0, ["safe-addition.cpp"]),
        ("refused", "refused", 1, ["cfg-zero-uninit.cpp"]),
        ("pending", "pending", 3, ["abi-unknown-extern.cpp"]),
        ("semantic", "refused", 1, ["template-deduced-mismatch.cpp"]),
        ("accepted-group", "verified-scoped", 0, ["provider.cpp", "main.cpp"]),
        ("unsafe-group", "refused", 1, ["unsafe-provider.cpp", "main.cpp"]),
        ("profiled", "verified-scoped", 0, ["provider.cpp", "consumer.cpp"]),
        ("observe", "pending", 3, ["provider.cpp", "consumer.cpp"]),
        ("unguarded", "pending", 3, ["provider.cpp", "unguarded-caller.cpp"]),
    ):
        task(results, name, status, code, sources)
    check(int((results / "formal_evidence_contract.rc").read_text()) == 42, "evidence contract")
    for name, reason in (("duplicate", "duplicate --cxc"),
                         ("single-profile", "--no-exceptions requires a grouped check")):
        rec = capture(results, name, "invalid", 2)
        check(not (results / name).exists() and rec["compilerActions"] == rec["discoveryActions"] == 0
              and rec["reason"] == reason, name)
    for name, status, code in (("inspect", "historical", 3), ("same", "historical", 3),
                                ("different", "incomparable", 2), ("rules", "historical", 3),
                                ("wrong-schema", "invalid", 2), ("altered-view", "invalid", 2)):
        rec = capture(results, name, status, code)
        schema = "cx.strict.inventory.v1" if name == "wrong-schema" else "cx.strict.view.v2"
        check(rec["schema"] == schema and rec["historical"] and rec["currentProof"] is False
              and rec["compilerActions"] == rec["discoveryActions"] == rec["targetActions"] == 0, name)
    check(read(results / "inspect.json")["receipt"]["scopedStrictAcceptedHistorical"]
          and read(results / "same.json")["comparable"] and not read(results / "different.json")["comparable"]
          and read(results / "rules.json")["ruleGraph"] == read(results / "observe.json")["formalProof"]["ruleGraph"]
          and read(results / "altered.json")["finalAdmission"] is True, "historical projection")
    print("Native strict command passed: 8 units, 2 contracts, 9 tasks, 2 invalid requests, 6 historical views")


if __name__ == "__main__":
    main()
