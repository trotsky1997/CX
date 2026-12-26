#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Independent actual Cpp2 Strict semantic and C++ ABI witness."""
import argparse
import json
import os
from pathlib import Path
import shutil
import tempfile
import time

from s01_native_first_dogfood_cli import absolute, policy_ok, safety_report
from s12_native_abi_elf import inspect_external_pair
from s15_native_sdk_trace import step
from s19_native_typed_facts_observe import typed_tables
from s30_native_scalar_result_cli import elf_kind

NEGATIVES = (
    ("divide-zero", "CX3004", False, 5),
    ("divide-unknown", "CX3005", True, 3),
)


def frontend_observation(report, source, expected_functions, expected_parameters):
    assert report["schema"] == "cxc.native-cpp2.v1" and report["accepted"] is True
    assert absolute(report["source"], source.parent) == source
    assert report["sourceBytes"] == source.stat().st_size
    assert report["functions"] == expected_functions and report["parameters"] == expected_parameters
    for key in ("generatedBytes", "tokens", "statements", "exactMappedTokens", "syntheticTokens"):
        assert type(report[key]) is int and report[key] >= 0, (key, report)
    assert report["generatedBytes"] > 0 and report["tokens"] > 0
    assert report["statements"] > 0 and report["exactMappedTokens"] > 0
    return report


def selected_calls(report, source):
    types, entities = typed_tables(report, source, False)
    choices = [row for row in entities.values() if row["name"] == "choose"]
    assert len(choices) == 1 and choices[0]["defined"] is True
    choice = choices[0]
    assert len(types[choice["typeId"]]["parameterTypeIds"]) == 1
    parameter = types[types[choice["typeId"]]["parameterTypeIds"][0]]
    assert parameter["fundamental"] == "int"
    calls = [row for row in report["expressions"] if row["directCall"] is True and row["entityId"] == choice["id"]]
    assert len(calls) == 2 and {row["line"] for row in calls} == {7, 8}, calls
    assert all(absolute(row["file"], source.parent) == source for row in calls)
    return {"entity": choice, "selectedCalls": calls, "work": report["work"]}


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--cxc", required=True, type=Path)
    p.add_argument("--work", type=Path)
    p.add_argument("--receipts", required=True, type=Path)
    p.add_argument("--strace", default="strace")
    a = p.parse_args()
    driver = a.cxc.resolve()
    sdk = driver.parent.parent
    fixture = Path(__file__).resolve().parent / "fixtures/s39-cpp2-semantics"
    receipts = a.receipts.resolve(); receipts.mkdir(parents=True, exist_ok=True)
    if a.work: a.work.mkdir(parents=True, exist_ok=True)
    env = {**os.environ, "NO_COLOR": "1", "LC_ALL": "C"}
    started = time.monotonic()
    actions = []
    with tempfile.TemporaryDirectory(prefix="s39-cpp2-semantics-", dir=a.work) as tmp:
        root = Path(tmp).resolve()
        source = root / "main.cpp2"
        good_bytes = (fixture/"safe.cpp2").read_bytes()
        base = [driver, "--backend=native", "--compile-device=cpu", "--target=linux",
                f"--sysroot={sdk/'sysroot'}", "-std=c++26", "-O0", "-nostdinc", "-nostdinc++"]

        def invoke(label, argv, code):
            before = time.monotonic()
            result, rows = step(label, a.strace, argv, root, env, receipts)
            assert (result.returncode != 0 if code is None else result.returncode == code), (label, result)
            assert len(rows) == 1 and absolute(rows[0]["exe"], root) == Path(argv[0]), rows
            actual = rows[0]["argv"]
            actions.append({"step":label,"compile":int("-c" in actual),
                            "link":int("--linker=cxclinker" in actual),
                            "target":int(Path(argv[0]) != driver),"rc":result.returncode,
                            "elapsedSeconds":time.monotonic()-before})
            return result

        def copy(*paths):
            for path in paths:
                if path.is_file(): shutil.copyfile(path, receipts/path.name)

        def run_link(label, objects):
            app, facts = root/(label+".app"), root/(label+".link.json")
            invoke(label+"-link", [*base,"--linker=cxclinker","--link-facts",facts,*objects,"-o",app],0)
            data = elf_kind(app,2)
            link = json.loads(facts.read_text())
            proof = link["proof"]
            assert proof["accepted"] and proof["validatedInputs"] and proof["validatedImage"]
            assert proof["linker"] == "cxclinker" and proof["executableBytes"] == len(data)
            invoke(label+"-run",[app],42)
            copy(facts)
            return app, link

        def compile_strict(label, accepted):
            obj = root/(label+".o")
            safety = root/(label+".safety.jsonl")
            typed = root/(label+".typed.json")
            frontend = root/(label+".cpp2.json")
            invoke(label+"-compile",[*base,"--strict",f"--safety-report={safety}",
                    f"--typed-facts={typed}",f"--cpp2-facts={frontend}","-c",source,"-o",obj],
                    0 if accepted else None)
            copy(safety,typed,frontend)
            policy,summary,diagnostics = safety_report(safety)
            assert policy["mode"] == 1 and policy["backend"] == "native"
            assert summary["accepted"] is accepted
            if not accepted:
                assert not obj.exists() and not typed.exists()
                return diagnostics, summary
            assert not diagnostics and policy_ok(policy,summary)
            object_bytes = len(elf_kind(obj,1))
            assert summary["objectBytes"] == object_bytes
            translated = frontend_observation(json.loads(frontend.read_text()),source,2,1)
            typed_work = selected_calls(json.loads(typed.read_text()),source)
            app,link = run_link(label,[obj])
            return obj,app,{"frontend":translated,"typed":typed_work,"policy":policy,
                            "summary":summary,"objectBytes":object_bytes,"link":link}

        source.write_bytes(good_bytes)
        old_obj,old_app,initial = compile_strict("strict",True)
        prior = {path:path.read_bytes() for path in (old_obj,old_app)}
        rejects,restored = {},{}
        for name,code,unsupported,line in NEGATIVES:
            source.write_bytes((fixture/(name+".cpp2")).read_bytes())
            diagnostics,summary = compile_strict(name,False)
            matches = [d for d in diagnostics if d["code"] == code and d["unsupported"] is unsupported
                       and absolute(d["file"],root) == source and d["line"] == line and d["column"] > 0]
            assert matches,(name,diagnostics)
            assert all(path.read_bytes() == data for path,data in prior.items())
            rejects[name] = {"diagnostics":matches,"summary":summary,
                             "newObjectAbsent":True,"priorProductsUnchanged":True,
                             "linkInvoked":False,"staleExecution":False}
            source.write_bytes(good_bytes)
            _,_,restored[name] = compile_strict(name+"-restored",True)

        # Independent actual ordinary Native Cpp2/C++ ABI. No cross-TU
        # unknown-body admission or claim of full Strict interoperability.
        provider,consumer = root/"provider.cpp2",root/"consumer.cpp"
        for path in (provider,consumer): path.write_bytes((fixture/path.name).read_bytes())
        provider_obj,consumer_obj = root/"provider.o",root/"consumer.o"
        provider_facts = root/"provider.cpp2.json"
        invoke("mixed-provider",[*base,f"--cpp2-facts={provider_facts}","-c",provider,"-o",provider_obj],0)
        invoke("mixed-consumer",[*base,"-c",consumer,"-o",consumer_obj],0)
        provider_report = frontend_observation(json.loads(provider_facts.read_text()),provider,1,1)
        copy(provider_facts)
        abi = inspect_external_pair(elf_kind(consumer_obj,1),elf_kind(provider_obj,1),"_Z6choosei")
        assert len(abi["externalCallRelocations"]) == 2
        _,mixed_link = run_link("mixed",[provider_obj,consumer_obj])
        copy(provider_obj,consumer_obj)
        evidence = {"accepted":initial,"rejected":rejects,"restored":restored,
                    "ordinaryMixed":{"safety":"ordinary-native","frontend":provider_report,
                                     "abi":abi,"link":mixed_link},
                    "observedWork":{k:sum(row[k] for row in actions) for k in ("compile","link","target")},
                    "actions":actions,"elapsedSeconds":time.monotonic()-started}
        (receipts/"observation.json").write_text(json.dumps(evidence,indent=2))
        print(json.dumps(evidence))


if __name__ == "__main__":
    main()
