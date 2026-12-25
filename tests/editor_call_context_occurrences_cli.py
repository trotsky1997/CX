#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual native CXC call-context observations through CXTSP/CXLSP.

Source-ready until the editor binaries include the call-context occurrence
roles. The JSONL instrument records actual transmitted/received protocol
messages; no synthesized responses are used.
"""
import argparse
import json
from pathlib import Path
import subprocess
import threading

from editor_native_compiler_cli import Client
from cxlsp_semantic_parity_cli import read_frame

SOURCE = ("long transform(int lhs, double rhs) { return lhs; }\n"
          "long caller() { return transform(1, 2.0); }\n"
          "// no call here\n")


class InstrumentedClient(Client):
    def __init__(self, executable, root, trace_file):
        self.events = []
        self.event_lock = threading.Lock()
        self.trace_file = trace_file
        super().__init__(executable, root)

    def record(self, direction, message):
        with self.event_lock:
            self.events.append({"direction": direction, "message": message})

    def send(self, method, params=None, identifier=None):
        message = {"jsonrpc": "2.0", "method": method}
        if params is not None:
            message["params"] = params
        if identifier is not None:
            message["id"] = identifier
        self.record("sent", message)
        super().send(method, params, identifier)

    def read_messages(self):
        try:
            while True:
                message = read_frame(self.process.stdout)
                self.record("received", message)
                self.messages.put(message)
        except EOFError:
            self.messages.put(None)
        except Exception as error:
            self.messages.put(error)

    def close(self):
        try:
            super().close()
        finally:
            self.reader.join(timeout=2)
            self.trace_file.write_text("".join(json.dumps(event) + "\n"
                                             for event in self.events), encoding="utf-8")

    def assert_trace(self, expected, method="cx/typeOccurrences"):
        with self.event_lock:
            events = list(self.events)
        requests = [event["message"] for event in events
                    if event["direction"] == "sent" and
                    event["message"].get("method") == method]
        assert len(requests) == len(expected), requests
        for request, (params, reply) in zip(requests, expected):
            assert request["params"] == params, request
            responses = [event["message"] for event in events
                         if event["direction"] == "received" and
                         event["message"].get("id") == request["id"] and
                         "method" not in event["message"]]
            assert len(responses) == 1, responses
            if isinstance(reply, int):
                assert responses[0]["error"]["code"] == reply, responses
            else:
                assert responses[0]["result"] == reply, responses


def byte_position(offset):
    prefix = SOURCE.encode("utf-8")[:offset].decode("utf-8")
    return {"line": prefix.count("\n"),
            "character": len(prefix.rsplit("\n", 1)[-1].encode("utf-16-le")) // 2}


def observation_range(row):
    if row.get("extent") == "byte-range":
        physical = row["range"]
        return {"start": byte_position(physical["beginByte"]),
                "end": byte_position(physical["endByte"])}
    # Report is checked to be byte-column based; point-only stays a point.
    line = row["line"] - 1
    offset = sum(len(part.encode("utf-8")) for part in
                 SOURCE.splitlines(keepends=True)[:line]) + row["column"] - 1
    point = byte_position(offset)
    return {"start": point, "end": point}


def exercise(executable, root, source, report, row):
    root.mkdir(parents=True, exist_ok=True)
    uri = source.as_uri()
    trace = root / "protocol.jsonl"
    client = InstrumentedClient(executable, source.parent, trace)
    expected_trace = []
    context_trace = []
    try:
        initialized = client.request("initialize", {"rootUri": source.parent.as_uri(),
                                                   "capabilities": {}})
        assert "capabilities" in initialized
        client.send("initialized", {})
        client.send("textDocument/didOpen", {"textDocument": {
            "uri": uri, "languageId": "cpp", "version": 1, "text": SOURCE}})
        initial = client.request("typeServer/getSnapshot")
        imported = client.request("cx/updateCxcFacts", {
            "snapshot": initial, "directory": str(source.parent),
            "documents": {uri: {"text": SOURCE, "version": 1}},
            "report": report})
        assert imported["accepted"] and imported["snapshot"] > initial, imported
        snapshot = imported["snapshot"]
        unit = report["unit"]
        context = row["callContext"]
        extent = observation_range(row)
        types = {item["id"]: item["spelling"] for item in report["types"]}

        # Select the exact imported call observation independently of the
        # query output. Native return/parameter IDs are report-local.
        def same_call(item):
            seen = item.get("callContext", {})
            returned = seen.get("returnType") or {}
            return (item.get("range") == extent and
                    seen.get("arityKnown") is True and
                    returned.get("reportTypeId") == context["returnType"] and
                    [(param["position"], (param.get("type") or {}).get("reportTypeId"))
                     for param in seen.get("parameters", [])] ==
                    [(param["position"], param["type"]) for param in context["parameters"]])

        def context_query(params):
            response = client.request("cx/nativeConstraints", params)
            context_trace.append((params, response))
            assert response["satisfiability"] == "unavailable", response
            return response

        point = {"textDocument": {"uri": uri}, "position": extent["start"],
                 "snapshot": snapshot, "reportUnit": unit}
        preferred = next((row.get(role) for role in ("computed", "declared", "expected")
                          if row.get(role) in types), None)
        assert preferred is not None, row
        legacy_context = context_query(point)
        assert legacy_context["status"] == "ok", legacy_context
        assert any(same_call(item) and item["typeId"] == preferred and "typeRole" not in item
                   for item in legacy_context["contexts"]), legacy_context
        observed_roles = 0
        for role in ("computed", "declared", "expected"):
            value = row.get(role)
            request = {**point, "typeRole": role}
            if value in types:
                request["typeId"] = str(value)
                response = context_query(request)
                matches = [item for item in response["contexts"] if same_call(item)]
                meaning = "compiler-identifier-byte-range" if row.get("extent") == "byte-range" else "compiler-source-point"
                assert response["status"] == "ok" and matches, response
                assert all(item["typeId"] == value and item["typeRole"] == role and
                           item["reportUnit"] == unit and item["rangeMeaning"] == meaning
                           for item in matches), response
                observed_roles += 1
            else:
                response = context_query(request)
                assert not any(same_call(item) for item in response["contexts"]), response
        assert observed_roles >= 1

        def query(type_id, role=None, **extra):
            params = {"snapshot": snapshot, "reportUnit": unit, "reportTypeId": type_id,
                      "uri": uri, **extra}
            if role is not None:
                params["role"] = role
            result = client.request("cx/typeOccurrences", params)
            expected_trace.append((params, result))
            return result

        rtn = context["returnType"]
        role = "callContext.returnType"
        result = query(rtn, role, limit=1)
        assert result["scope"] == {"kind": "cxc-report-local", "reportUnit": unit,
                                   "reportTypeId": rtn}, result
        assert result["occurrences"] == [{"uri": uri, "range": extent, "role": role,
                                           "spelling": types[rtn]}], result
        assert result["total"] == result["returned"] == 1 and not result["truncated"], result
        for parameter in context["parameters"]:
            type_id = parameter["type"]
            role = "callContext.parameters.type"
            result = query(type_id, role)
            assert result["occurrences"] == [{"uri": uri, "range": extent,
                "role": role, "spelling": types[type_id],
                "parameterPosition": parameter["position"]}], result
            assert result["total"] == result["returned"] == 1, result
        original = query(rtn)
        assert all(item["role"] in ("computed", "declared", "expected")
                   for item in original["occurrences"]), original
        foreign = query(rtn, "callContext.returnType", reportUnit=unit + "-absent")
        assert foreign["total"] == 0 and not foreign["occurrences"], foreign

        # Source-range scope is tested against the actual producer's range
        # (point or byte extent), not assumed argument coordinates.
        role = "callContext.returnType"
        matching = query(rtn, role, sourceRange=extent, limit=1)
        assert matching["scope"] == {"kind": "cxc-report-local", "reportUnit": unit,
                                      "reportTypeId": rtn, "sourceUri": uri,
                                      "sourceRange": extent}, matching
        assert matching["occurrences"] == [{"uri": uri, "range": extent, "role": role,
                                              "spelling": types[rtn]}], matching
        assert matching["total"] == matching["returned"] == 1, matching
        start_point = {"start": extent["start"], "end": extent["start"]}
        inside = query(rtn, role, sourceRange=start_point)
        assert inside["total"] == 1 and inside["occurrences"] == matching["occurrences"], inside
        # Half-open end when an extent is available, otherwise the adjacent
        # point, is not the reported occurrence.
        outside_point = dict(extent["end"])
        if extent["start"] == extent["end"]:
            outside_point["character"] += 1
        outside = query(rtn, role, sourceRange={"start": outside_point, "end": outside_point})
        assert outside["total"] == 0 and not outside["occurrences"], outside
        disjoint = {"start": {"line": 2, "character": 0}, "end": {"line": 2, "character": 4}}
        outside = query(rtn, role, sourceRange=disjoint)
        assert outside["total"] == 0 and not outside["occurrences"], outside
        # A range without the source identity is an invalid query.
        invalid = {"snapshot": snapshot, "reportUnit": unit, "reportTypeId": rtn,
                   "role": role, "sourceRange": extent}
        client.request("cx/typeOccurrences", invalid, expected_error=-32602)
        expected_trace.append((invalid, -32602))
        client.send("textDocument/didChange", {"textDocument": {"uri": uri, "version": 2},
                                               "contentChanges": [{"text": SOURCE + "\n"}]})
        stale = {"snapshot": snapshot, "reportUnit": unit, "reportTypeId": rtn, "uri": uri,
                 "role": "callContext.returnType"}
        client.request("cx/typeOccurrences", stale, expected_error=-32802)
        expected_trace.append((stale, -32802))
        newer = client.request("typeServer/getSnapshot")
        assert newer > snapshot
        current = {**stale, "snapshot": newer}
        result = client.request("cx/typeOccurrences", current)
        expected_trace.append((current, result))
        assert result["total"] == 0 and not result["occurrences"], result
        client.assert_trace(expected_trace)
        stale_context = context_query({**point, "typeRole": "computed"})
        assert stale_context["status"] == "stale" and not stale_context["contexts"], stale_context
        current_context = context_query({**point, "typeRole": "computed", "snapshot": newer})
        assert current_context["status"] == "unavailable" and not current_context["contexts"], current_context
        client.assert_trace(context_trace, "cx/nativeConstraints")
    finally:
        client.close()


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--compiler", required=True, type=Path)
    parser.add_argument("--cxtsp", required=True, type=Path)
    parser.add_argument("--cxlsp", required=True, type=Path)
    parser.add_argument("--directory", required=True, type=Path)
    args = parser.parse_args()
    root = args.directory.resolve()
    root.mkdir(parents=True, exist_ok=True)
    source = root / "call.cpp"
    source.write_text(SOURCE, encoding="utf-8")
    produced = subprocess.run([str(args.compiler.resolve()), "emit", "editor-facts", "--backend=native",
                               "--compile-device=cpu", "-std=c++29",
                               str(source)], cwd=root,
                              capture_output=True, check=True, timeout=30)
    (root / "editor-facts.json").write_bytes(produced.stdout)
    report = json.loads(produced.stdout)
    assert report["format"] == "cxc.editor-facts.v1" and report["columnUnit"] == "byte", report
    rows = [row for row in report["observations"] if row.get("line") == 2 and
            row.get("callContext", {}).get("arityKnown") is True and
            len(row["callContext"]["parameters"]) == 2]
    assert len(rows) == 1, rows
    row = rows[0]
    assert [parameter["position"] for parameter in row["callContext"]["parameters"]] == [0, 1]
    for name, executable in (("cxtsp", args.cxtsp), ("cxlsp", args.cxlsp)):
        exercise(executable.resolve(), root / name, source, report, row)
    print("CXC call-context type occurrences, source ranges and context roles, actual protocol traces PASS")


if __name__ == "__main__":
    main()
