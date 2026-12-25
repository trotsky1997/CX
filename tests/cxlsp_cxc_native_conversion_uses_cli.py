#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Future fresh dual-client explicit native conversion destination reverse uses."""
import argparse
from collections import defaultdict
from copy import deepcopy
import json
from pathlib import Path

from editor_call_context_occurrences_cli import InstrumentedClient
from cxlsp_cxc_native_conversion_evidence_cli import FIXTURE, produce
from cxlsp_cxc_native_shape_uses_cli import matches


def exact_report(compiler, source, text, arg, evidence):
    raw, _ = produce(compiler, source, text, arg, evidence)
    ids = {row["id"] for row in raw["types"]}
    assert Path(raw["unit"]).resolve() == source.resolve()
    destinations = []
    for index, row in enumerate(raw["observations"]):
        if "conversion" not in row:
            continue
        conversion = row["conversion"]
        assert type(conversion["destination"]) is int and conversion["destination"] in ids
        assert conversion["destination"] > 0 and "source" not in conversion
        assert row["extent"] == "byte-range" and Path(row["file"]).resolve() == source.resolve()
        extent = row["range"]
        assert Path(extent["file"]).resolve() == source.resolve()
        begin = extent["beginByte"]
        assert text.encode("utf-8")[begin:extent["endByte"]] == b"value"
        lines = text.splitlines(keepends=True)
        assert sum(len(line.encode("utf-8")) for line in lines[:row["line"]-1]) + row["column"]-1 == begin
        destinations.append((index, conversion["destination"]))
    assert len(destinations) == len({ident for _, ident in destinations}) == 3
    return raw


def exercise(compiler, binary, root, source, text, original):
    root.mkdir(parents=True, exist_ok=True)
    source.write_bytes(text.encode("utf-8"))
    uri = source.as_uri()
    client = InstrumentedClient(binary, source.parent, root / "rpc.jsonl")
    traces = defaultdict(list)

    def request(method, params, error=None):
        answer = client.request(method, params, expected_error=error)
        traces[method].append((params, error if error is not None else answer))
        return answer

    def unit(raw, content):
        return {"status": "collected", "source": str(source), "directory": str(source.parent),
                "sourceText": content, "report": raw}

    def material(raw, content, version, units=None, error=None):
        before = client.request("typeServer/getSnapshot")
        result = request("cx/updateCxcFacts", {"snapshot": before, "directory": str(source.parent),
                   "documents": {uri: {"text": content, "version": version}},
                   "report": raw if units is None else {"format": "cx-compile-facts/1", "units": units}}, error)
        if error is None:
            assert result["accepted"] and result["snapshot"] > before
            return result["snapshot"]

    def params(snapshot, ident, index=None):
        p = {"snapshot": snapshot, "compilerMaterial": 0, "typeId": ident}
        if index is not None:
            p["compileUnit"] = index
        return p

    def check(snapshot, raw, index=None):
        # Query every actual integer root, including types with no destination.
        for ident in sorted(row["id"] for row in raw["types"]):
            p = params(snapshot, ident, index)
            expected = matches(raw, ident)
            plain = request("cx/nativeTypeUses", p)
            assert plain["matches"] == expected and plain["total"] == len(expected)
            assert request("cx/nativeTypeUses", {**p, "includeConversionDestinations": False}) == plain
            destinations = []
            for ordinal, row in enumerate(raw["observations"]):
                conversion = row.get("conversion")
                if not isinstance(conversion, dict):
                    continue
                value = conversion.get("destination")
                if (type(value) is int and value == ident and value > 0
                        and isinstance(conversion.get("kind"), str) and conversion["kind"]):
                    destinations.append({"table": "observations", "rowIndex": ordinal, "record": row,
                                         "field": "conversion.destination", "typeId": ident})
            enabled = request("cx/nativeTypeUses", {**p, "includeConversionDestinations": True})
            assert enabled["matches"] == expected + destinations and enabled["total"] == len(expected+destinations)
            assert not enabled["truncated"]
            if index is not None:
                assert enabled["compileUnit"] == index and enabled["primaryUri"] == uri
                assert Path(enabled["reportUnit"]).resolve() == source.resolve()
            count = request("cx/nativeTypeUses", {**p, "includeConversionDestinations": True, "maxResults": 0})
            assert count["matches"] == [] and count["total"] == enabled["total"]
            assert count["truncated"] == bool(count["total"])
            request("cx/nativeTypeUses", {**p, "includeConversionDestinations": 1}, -32602)

    a, b = original
    try:
        request("initialize", {"rootUri": source.parent.as_uri(), "capabilities": {}})
        client.send("initialized", {})
        client.send("textDocument/didOpen", {"textDocument": {"uri": uri, "languageId": "cpp",
                                                               "version": 7, "text": text}})
        for raw in original:
            check(material(raw, text, 7), raw)
        for contexts in ((a,b),(b,a),(a,a)):
            snap = material(a, text, 7, units=[unit(raw,text) for raw in contexts])
            for index, raw in enumerate(contexts):
                check(snap, raw, index)
        snap = material(a, text, 7, units=[unit(a,text),unit(b,"obsolete")])
        check(snap, a, 0)
        ident = b["types"][0]["id"]
        request("cx/nativeTypeUses", {**params(snap,ident,1), "includeConversionDestinations": True}, -32802)
        material(a,"contradictory binding",7,error=-32802)
        check(snap,a,0)
        # Controlled (not producer-origin) invalid destination/kind variants.
        for label, value in (("string","1"),("float",1.0),("zero",0),("missing",None),("unknown",9999)):
            raw = deepcopy(a)
            row = next(row for row in raw["observations"] if "conversion" in row)
            row["conversion"]["destination"] = value
            if label == "missing":
                row["conversion"].pop("destination")
            (root/("controlled-"+label+".json")).write_text(json.dumps(raw),encoding="utf-8")
            check(material(raw,text,7),raw)
        snap = material(a,text,7)
        changed = "// new revision\n" + text
        client.send("textDocument/didChange", {"textDocument": {"uri": uri, "version": 8},
                                               "contentChanges": [{"text": changed}]})
        request("cx/nativeTypeUses", {**params(snap,a["types"][0]["id"]), "includeConversionDestinations": True}, -32802)
        material(a,text,7,error=-32802)
        fresh = exact_report(compiler,source,changed,"1",root/"native-edited.json")
        check(material(fresh,changed,8),fresh)
        for method,pairs in traces.items():
            client.assert_trace(pairs,method)
    finally:
        client.close()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("compiler","cxlsp","cxtsp","directory"):
        parser.add_argument("--"+key,type=Path,required=True)
    args=parser.parse_args()
    root=args.directory.resolve()
    root.mkdir(parents=True,exist_ok=True)
    source=root/"conversion.cpp"
    text=FIXTURE.read_bytes().decode("utf-8")
    compiler=args.compiler.resolve()
    a=exact_report(compiler,source,text,"1",root/"native-int.json")
    b=exact_report(compiler,source,text,"2.5",root/"native-double.json")
    for label,binary in (("cxlsp",args.cxlsp),("cxtsp",args.cxtsp)):
        exercise(compiler,binary.resolve(),root/label,source,text,(a,b))
    print("Actual native conversion destination reverse use dual RPC traces PASS")


if __name__=="__main__":
    main()
