#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual native CXC typed signature through fresh standalone CXLSP.

LSP 3.17 SignatureHelp ParameterInformation.label offsets are UTF-16
indices into the signature label, not the document. Independent negotiation
of activeParameterSupport selects the per-signature active parameter.
"""
import argparse
import json
from pathlib import Path
import subprocess

from editor_call_context_occurrences_cli import InstrumentedClient

SOURCE = ("int repeat(int, int) { return 0; }\n"
          "int caller() { return repeat(1, 2); }\n")


def units(value):
    return len(value.encode("utf-16-le")) // 2


def exercise(executable, root, source, report, call, supports_offsets, supports_active_parameter):
    root.mkdir(parents=True, exist_ok=True)
    uri = source.as_uri()
    client = InstrumentedClient(executable, source.parent, root / "protocol.jsonl")
    expected_trace = []
    try:
        caps = {"textDocument": {"signatureHelp": {"signatureInformation": {
            "parameterInformation": {"labelOffsetSupport": supports_offsets},
            "activeParameterSupport": supports_active_parameter}}}}
        initialized = client.request("initialize", {"rootUri": source.parent.as_uri(),
                                                   "capabilities": caps})
        assert "signatureHelpProvider" in initialized["capabilities"]
        client.send("initialized", {})
        client.send("textDocument/didOpen", {"textDocument": {
            "uri": uri, "languageId": "cpp", "version": 1, "text": SOURCE}})
        initial = client.request("typeServer/getSnapshot")
        imported = client.request("cx/updateCxcFacts", {
            "snapshot": initial, "directory": str(source.parent),
            "documents": {uri: {"text": SOURCE, "version": 1}},
            "report": report})
        assert imported["accepted"] and imported["snapshot"] > initial, imported
        types = {item["id"]: item for item in report["types"]}

        def spelling(type_id):
            item = types[type_id]
            return item.get("cppSpelling") or item["spelling"]

        parameter_texts = []
        for parameter in call["parameters"]:
            parameter_text = spelling(parameter["type"])
            if parameter.get("name"):
                parameter_text += " " + parameter["name"]
            parameter_texts.append(parameter_text)
        assert parameter_texts == ["int", "int"], call
        label = spelling(call["returnType"]) + " repeat("
        expected_offsets = []
        for index, parameter_text in enumerate(parameter_texts):
            if index:
                label += ", "
            begin = units(label)
            label += parameter_text
            expected_offsets.append([begin, units(label)])
        label += ")"
        expected_labels = expected_offsets if supports_offsets else parameter_texts
        assert expected_offsets[0] != expected_offsets[1]

        line = SOURCE.splitlines()[1]
        positions = [line.index("1"), line.index("2")]
        first = None
        for active, position in enumerate(positions):
            params = {"textDocument": {"uri": uri},
                      "position": {"line": 1, "character": position}}
            result = client.request("textDocument/signatureHelp", params)
            expected_trace.append((params, result))
            assert result is not None, result
            active_signature = result.get("activeSignature", 0)
            signature = result["signatures"][active_signature]
            if supports_active_parameter:
                assert "activeParameter" not in result, result
                for alternative in result["signatures"]:
                    count = len(alternative.get("parameters", []))
                    if count:
                        assert alternative["activeParameter"] == min(active, count - 1), alternative
                    else:
                        assert "activeParameter" not in alternative, alternative
                assert signature["activeParameter"] == active, signature
            else:
                assert result["activeParameter"] == active, result
                assert all("activeParameter" not in alternative
                           for alternative in result["signatures"]), result
            assert signature["label"] == label, signature
            assert signature["documentation"] in (
                "CXC selected direct call", "CXC compiler function type",
                "CXC compiler overload"), signature
            assert [p["label"] for p in signature["parameters"]] == expected_labels, signature
            # Strip only cursor-dependent fields when comparing identity.
            stable = (active_signature, [
                {key: value for key, value in alternative.items()
                 if key != "activeParameter"}
                for alternative in result["signatures"]])
            if first is None:
                first = stable
            else:
                assert stable == first, result
        client.assert_trace(expected_trace, "textDocument/signatureHelp")
        client.assert_trace([({"rootUri": source.parent.as_uri(), "capabilities": caps},
                              initialized)], "initialize")
        return first
    finally:
        client.close()


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--compiler", type=Path, required=True)
    parser.add_argument("--cxlsp", type=Path, required=True)
    parser.add_argument("--directory", type=Path, required=True)
    args = parser.parse_args()
    root = args.directory.resolve()
    root.mkdir(parents=True, exist_ok=True)
    source = root / "signature.cpp"
    source.write_text(SOURCE, encoding="utf-8")
    emitted = subprocess.run([str(args.compiler.resolve()), "emit", "editor-facts", "--backend=native",
                              "--compile-device=cpu", "-std=c++29",
                              str(source)], cwd=root,
                             capture_output=True, check=True, timeout=30)
    (root / "editor-facts.json").write_bytes(emitted.stdout)
    report = json.loads(emitted.stdout)
    assert report["format"] == "cxc.editor-facts.v1"
    calls = [row["callContext"] for row in report["observations"]
             if row.get("line") == 2 and row.get("callContext", {}).get("arityKnown") is True
             and len(row["callContext"]["parameters"]) == 2]
    assert len(calls) == 1, calls
    call = calls[0]
    assert [p["position"] for p in call["parameters"]] == [0, 1] and not call["variadic"], call
    stable_by_offsets = {}
    for mode, offsets, active in (("legacy", False, False),
                                  ("utf16-offset", True, False),
                                  ("per-signature-active", False, True),
                                  ("combined-capabilities", True, True)):
        stable = exercise(args.cxlsp.resolve(), root / mode, source, report, call,
                          offsets, active)
        if offsets in stable_by_offsets:
            assert stable == stable_by_offsets[offsets], (mode, stable)
        else:
            stable_by_offsets[offsets] = stable
    print("CXLSP native signature negotiated labels and active parameter protocol traces PASS")


if __name__ == "__main__":
    main()
