#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Fresh CXC signature projection through actual CXLSP JSON-RPC."""
import argparse
from copy import deepcopy
import json
from pathlib import Path
import subprocess

from editor_call_context_occurrences_cli import InstrumentedClient

FIXTURE = Path(__file__).parent / "fixtures" / "cxc_signature_ordinal.cpp"


def units(text):
    return len(text.encode("utf-16-le")) // 2


def exercise(compiler, executable, root):
    root.mkdir(parents=True, exist_ok=True)
    source = root / "signature.cpp"
    text = FIXTURE.read_bytes().decode("utf-8")
    source.write_bytes(text.encode("utf-8"))
    completed = subprocess.run([str(compiler), "emit", "editor-facts", "--backend=native", "--compile-device=cpu",
                                "-std=c++29", str(source)],
                               cwd=root, stdout=subprocess.PIPE, stderr=subprocess.PIPE, check=True)
    (root / "native-report.json").write_bytes(completed.stdout)
    report = json.loads(completed.stdout)
    indexes = [i for i, row in enumerate(report["observations"]) if "callContext" in row]
    assert len(indexes) == 1, indexes
    index = indexes[0]
    observation = report["observations"][index]
    context = observation["callContext"]
    native_parameters = context["parameters"]
    assert context["arityKnown"] is True and context["variadic"] is False
    assert [(param["position"], param["name"]) for param in native_parameters] == [(0, "lhs"), (1, "rhs")]
    types = {row["id"]: row for row in report["types"]}

    def spelling(identifier):
        row = types[identifier]
        return row.get("cppSpelling") or row["spelling"]

    names = [spelling(param["type"]) + " " + param["name"] for param in native_parameters]
    assert names == ["int lhs", "double rhs"], names
    label = spelling(context["returnType"]) + " transform("
    offsets = []
    for i, name in enumerate(names):
        if i:
            label += ", "
        begin = units(label)
        label += name
        offsets.append([begin, units(label)])
    label += ")"
    uri = source.as_uri()
    line = text.splitlines()[1]
    call_start = line.index("transform")
    assert observation["line"] == 2 and observation["column"] == len(line[:call_start].encode("utf-8")) + 1
    point = {"line": 1, "character": units(line[:call_start])}
    argument_positions = [units(line[:line.index("1", call_start)]),
                          units(line[:line.index("2.0", call_start)])]

    client = InstrumentedClient(executable, root, root / "protocol.jsonl")
    native_imports, normalized_imports, queries = [], [], []
    try:
        init = {"rootUri": root.as_uri(), "capabilities": {"textDocument": {
            "signatureHelp": {"signatureInformation": {
                "parameterInformation": {"labelOffsetSupport": True}, "activeParameterSupport": True}}}}}
        initialized = client.request("initialize", init)
        assert initialized["capabilities"]["signatureHelpProvider"], initialized
        client.send("initialized", {})
        client.send("textDocument/didOpen", {"textDocument": {
            "uri": uri, "languageId": "cpp", "version": 7, "text": text}})

        def import_native(candidate):
            current = client.request("typeServer/getSnapshot")
            params = {"snapshot": current, "directory": str(root), "report": candidate,
                      "documents": {uri: {"text": text, "version": 7}}}
            reply = client.request("cx/updateCxcFacts", params)
            native_imports.append((params, reply))
            assert reply["accepted"] and reply["snapshot"] > current, reply

        def query(expect_named):
            for active, position in enumerate(argument_positions):
                params = {"textDocument": {"uri": uri}, "position": {"line": 1, "character": position}}
                result = client.request("textDocument/signatureHelp", params)
                queries.append((params, result))
                # Invalid selected call context can still yield an
                # independently typed or lexical signature, not a guessed
                # selected-direct-call result with reordered parameter names.
                direct = [] if result is None else [item for item in result["signatures"]
                           if item.get("documentation") == "CXC selected direct call"]
                if not expect_named:
                    assert not direct, result
                    continue
                assert len(direct) == 1, result
                signature = direct[0]
                assert result["signatures"][result.get("activeSignature", 0)] == signature, result
                assert signature["label"] == label, signature
                assert [parameter["label"] for parameter in signature["parameters"]] == offsets, signature
                assert signature["activeParameter"] == active and "activeParameter" not in result, signature

        import_native(report)
        query(True)

        # Explicitly labelled negative/control transformations of actual
        # raw observations. They are not additional compiler results.
        reordered = deepcopy(report)
        reordered["observations"][index]["callContext"]["parameters"].reverse()
        import_native(reordered)
        query(True)
        for mode in ("duplicate", "gap", "mixed", "floating"):
            invalid = deepcopy(report)
            bad = invalid["observations"][index]["callContext"]["parameters"][1]
            if mode == "duplicate":
                bad["position"] = 0
            elif mode == "gap":
                bad["position"] = 2
            elif mode == "mixed":
                bad.pop("position")
            else:
                bad["position"] = 1.0
            import_native(invalid)
            query(False)

        # Legacy all-absent position is supported only by explicitly
        # normalized ordered rows. Native positional reports do not
        # downgrade malformed observations to this compatibility format.
        def native_type(identifier):
            return {"kind": "cx.native-type/1", "provider": "cxc",
                    "spelling": spelling(identifier)}
        ordered_legacy = [{"name": param["name"], "type": native_type(param["type"])}
                          for param in native_parameters]
        normalized_call = {"arityKnown": True, "variadic": False,
                           "returnType": native_type(context["returnType"]),
                           "parameters": ordered_legacy}
        current = client.request("typeServer/getSnapshot")
        params = {"facts": {"format": "cx-editor-facts/1", "provider": "cxc",
                             "snapshot": current, "documents": {uri: {"version": 7, "sourceText": text,
                                "types": [{"range": {"start": point, "end": point},
                                           "cx": {"callContext": normalized_call}}]}}}}
        reply = client.request("cx/updateFacts", params)
        normalized_imports.append((params, reply))
        assert reply["accepted"] and reply["snapshot"] > current, reply
        query(True)
        import_native(report)
        query(True)

        client.assert_trace([(init, initialized)], "initialize")
        client.assert_trace(native_imports, "cx/updateCxcFacts")
        client.assert_trace(normalized_imports, "cx/updateFacts")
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
    print("CXLSP actual native CXC signature ordinal/active index protocol trace PASS")


if __name__ == "__main__":
    main()
