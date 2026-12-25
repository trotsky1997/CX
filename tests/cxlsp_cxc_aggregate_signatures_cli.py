#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Fresh standalone CXLSP actual multiple CXC selected direct call contexts."""
import argparse
import json
from pathlib import Path
import subprocess

from editor_call_context_occurrences_cli import InstrumentedClient
from cxlsp_cxc_semantic_partial_cli import point

FIXTURE = Path(__file__).parent / "cxc_aggregate_signatures_fixture.cpp"


def produce(compiler, source, text, arg, evidence):
    source.write_bytes(text.encode("utf-8"))
    completed = subprocess.run(
        [str(compiler), "emit", "editor-facts", "--backend=native", "--compile-device=cpu", "-std=c++29",
         f"-DARG={arg}", str(source)],
        cwd=source.parent, stdout=subprocess.PIPE, stderr=subprocess.PIPE, check=True)
    evidence.write_bytes(completed.stdout)
    report = json.loads(completed.stdout)
    assert report["format"] == "cxc.editor-facts.v1" and report["columnUnit"] == "byte"
    types = {row["id"]: row for row in report["types"]}
    entities = {row["id"]: row for row in report["entities"]}

    def spelling(identifier):
        row = types[identifier]
        return row.get("cppSpelling") or row["spelling"]

    actual = {}
    expected = {
        "transform": ("int", "int item") if arg == "1" else ("double", "double item"),
        "independent": ("long int", "long int item"),
    }
    for row in report["observations"]:
        if "callContext" not in row:
            continue
        assert row["kind"] == "expression" and row["extent"] == "point", row
        entity = entities[row["entity"]]
        name = entity["name"]
        assert name in expected and name not in actual
        assert (source.parent / row["file"]).resolve() == source.resolve(), row
        offset = text.rindex(name)
        before = text[:offset]
        assert row["line"] == before.count("\n") + 1
        assert row["column"] == len(before.rsplit("\n", 1)[-1].encode("utf-8")) + 1
        context = row["callContext"]
        assert context["arityKnown"] is True and context["variadic"] is False
        assert len(context["parameters"]) == 1
        param = context["parameters"][0]
        assert param["position"] == 0
        ret = spelling(context["returnType"])
        parameter = spelling(param["type"]) + " " + param["name"]
        assert (ret, parameter) == expected[name]
        prefix = ret + " " + name + "("
        begin = len(prefix.encode("utf-16-le")) // 2
        end = len((prefix + parameter).encode("utf-16-le")) // 2
        actual[name] = {"label": prefix + parameter + ")",
                        "parameters": [{"label": [begin, end]}],
                        "documentation": "CXC selected direct call",
                        "activeParameter": 0}
    assert set(actual) == set(expected)
    return report, actual


def exercise(compiler, executable, root):
    root.mkdir(parents=True, exist_ok=True)
    source = root / "aggregate-signatures.cpp"
    text = FIXTURE.read_bytes().decode("utf-8")
    a, expected_a = produce(compiler, source, text, "1", root / "native-a.json")
    b, expected_b = produce(compiler, source, text, "2.5", root / "native-b.json")
    assert expected_a["transform"] != expected_b["transform"]
    assert expected_a["independent"] == expected_b["independent"]
    uri = source.as_uri()
    client = InstrumentedClient(executable, root, root / "protocol.jsonl")
    imports, queries = [], []
    try:
        init = {"rootUri": root.as_uri(), "capabilities": {"textDocument": {
            "signatureHelp": {"signatureInformation": {
                "parameterInformation": {"labelOffsetSupport": True},
                "activeParameterSupport": True}}}}}
        initialized = client.request("initialize", init)
        assert initialized["capabilities"]["signatureHelpProvider"]
        client.send("initialized", {})
        client.send("textDocument/didOpen", {"textDocument": {
            "uri": uri, "languageId": "cpp", "version": 7, "text": text}})

        def unit(report, bytes_text):
            return {"status": "collected", "source": str(source), "directory": str(root),
                    "sourceText": bytes_text, "report": report}

        def material(units, binding_text=text, version=7, error=None):
            snapshot = client.request("typeServer/getSnapshot")
            request = {"snapshot": snapshot, "directory": str(root),
                       "documents": {uri: {"text": binding_text, "version": version}},
                       "report": {"format": "cx-compile-facts/1", "units": units}}
            reply = client.request("cx/updateCxcFacts", request, expected_error=error)
            imports.append((request, error if error is not None else reply))
            if error is None:
                assert reply["accepted"] and reply["snapshot"] > snapshot
                assert reply["documents"] == 1
                assert any(item["code"] == "compile_facts_snapshot" for item in reply["limitations"])

        def query(current, name):
            call = "transform(ARG)" if name == "transform" else "independent(7L)"
            assert current.count(call) == 1
            position = point(current, current.index(call) + len(name) + 1)
            params = {"textDocument": {"uri": uri}, "position": position}
            reply = client.request("textDocument/signatureHelp", params)
            queries.append((params, reply))
            return reply

        def direct(reply):
            return [] if reply is None else [item for item in reply["signatures"]
                    if item.get("documentation") == "CXC selected direct call"]

        def check(current, expected, conflict=False):
            main = query(current, "transform")
            if conflict:
                # Explicit native conflict cannot be replaced by an arbitrary
                # lexical first signature (clients default to index zero).
                assert main is None, main
            else:
                assert direct(main) == [expected["transform"]], main
                assert main["signatures"][main.get("activeSignature", 0)] == expected["transform"]
                assert "activeParameter" not in main
            independent = query(current, "independent")
            assert direct(independent) == [expected["independent"]], independent
            assert independent["signatures"][independent.get("activeSignature", 0)] == expected["independent"]
            assert "activeParameter" not in independent

        lexical = query(text, "transform")
        assert lexical is not None and not direct(lexical)
        ua, ub = unit(a, text), unit(b, text)
        material([ua])
        check(text, expected_a)
        material([ub])
        check(text, expected_b)
        material([ua, ua])
        check(text, expected_a)
        material([ua, ub, ua])
        check(text, expected_a, conflict=True)
        material([ub, ua, ub])
        check(text, expected_b, conflict=True)
        material([ua, unit(b, "obsolete material")])
        check(text, expected_a)
        material([ua], binding_text="obsolete binding", error=-32802)
        check(text, expected_a)

        changed = text + "// new revision\n"
        client.send("textDocument/didChange", {"textDocument": {"uri": uri, "version": 8},
                    "contentChanges": [{"text": changed}]})
        assert not direct(query(changed, "transform"))
        assert not direct(query(changed, "independent"))
        material([ua], error=-32802)
        fresh, expected_new = produce(compiler, source, changed, "2.5", root / "native-edited.json")
        assert expected_new == expected_b
        material([unit(fresh, changed), ua], binding_text=changed, version=8)
        check(changed, expected_new)

        client.assert_trace([(init, initialized)], "initialize")
        client.assert_trace(imports, "cx/updateCxcFacts")
        client.assert_trace(queries, "textDocument/signatureHelp")
    finally:
        client.close()


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--cxlsp", type=Path, required=True)
    parser.add_argument("--directory", type=Path, required=True)
    args = parser.parse_args()
    exercise(args.compiler.resolve(), args.cxlsp.resolve(), args.directory.resolve())
    print("CXLSP actual aggregate native selected signature conflicts and RPC trace PASS")


if __name__ == "__main__":
    main()
