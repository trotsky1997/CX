#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Public CXLSP lazy workspace symbol binding contract.

Usage: cxlsp_workspace_symbol_binding_cli.py CXLSP_EXECUTABLE FIXTURE_DIRECTORY
"""
import json
from pathlib import Path
import queue
import subprocess
import sys
import threading
import time

from cxlsp_semantic_parity_cli import read_frame


def main():
    if len(sys.argv) != 3:
        raise SystemExit(__doc__)
    executable = str(Path(sys.argv[1]).resolve())
    directory = Path(sys.argv[2]).resolve()
    directory.mkdir(parents=True, exist_ok=True)
    proc = subprocess.Popen([executable, "--root", str(directory), "--stdio"],
                            cwd=directory, stdin=subprocess.PIPE,
                            stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)
    received = queue.Queue()
    def reader():
        try:
            while True:
                received.put(read_frame(proc.stdout))
        except BaseException as error:
            received.put(error)
    threading.Thread(target=reader, daemon=True).start()
    next_id = 0
    def send(method, params=None, id=None):
        msg = {"jsonrpc": "2.0", "method": method}
        if params is not None:
            msg["params"] = params
        if id is not None:
            msg["id"] = id
        data = json.dumps(msg).encode("utf-8")
        proc.stdin.write(b"Content-Length: " + str(len(data)).encode("ascii") + b"\r\n\r\n" + data)
        proc.stdin.flush()
    def request(method, params=None, error=None):
        nonlocal next_id
        next_id += 1
        identity = next_id
        send(method, params, identity)
        deadline = time.monotonic() + 15
        while True:
            msg = received.get(timeout=max(0, deadline - time.monotonic()))
            if isinstance(msg, BaseException):
                raise msg
            if msg.get("id") == identity and "method" not in msg:
                if error is None:
                    assert "error" not in msg, msg
                    return msg["result"]
                assert msg.get("error", {}).get("code") == error, msg
                return msg["error"]
            if time.monotonic() >= deadline:
                raise TimeoutError("waiting for workspace symbol response")
    try:
        capabilities = request("initialize", {"rootUri": directory.as_uri(), "capabilities": {
            "workspace": {"symbol": {"resolveSupport": {"properties": ["location.range"]}}}
        }})["capabilities"]
        assert capabilities["workspaceSymbolProvider"]["resolveProvider"] is True
        send("initialized", {})
        uri = (directory / "workspace-bindings.cpp").as_uri()
        other_uri = (directory / "other.cpp").as_uri()
        lines = ["int run_valid();", "int run_legacy();", "int run_wrong_uri();",
                 "int run_old_version();", "namespace scope {", "int run_nested();", "}"]
        text = "\n".join(lines) + "\n"
        def pos(line, character):
            return {"line": line, "character": character}
        def extent(line):
            return {"start": pos(line, 0), "end": pos(line, len(lines[line]))}
        def symbol(name, line, **binding):
            start = lines[line].index(name)
            return {"name": name, "kind": 12,
                    "identity": {"provider": "typed-fixture", "id": name},
                    "range": extent(line),
                    "selectionRange": {"start": pos(line, start), "end": pos(line, start+len(name))},
                    **binding}
        send("textDocument/didOpen", {"textDocument": {
            "uri": uri, "languageId": "cpp", "version": 7, "text": text}})
        parent = {"name": "scope", "kind": 3, "symbolId": "scope",
                  "uri": uri, "version": 6,
                  "range": {"start": pos(4, 0), "end": pos(6, 1)},
                  "selectionRange": {"start": pos(4, 10), "end": pos(4, 15)},
                  "children": [symbol("run_nested", 5)]}
        facts = {"format": "cx-editor-facts/1", "provider": "typed-fixture", "language": "cpp",
                 "documents": {uri: {"version": 7, "sourceText": text,
                    "symbols": [symbol("run_valid", 0, uri=uri, version=7),
                                symbol("run_legacy", 1),
                                symbol("run_wrong_uri", 2, uri=other_uri, version=7),
                                symbol("run_old_version", 3, uri=uri, version=6), parent]}}}
        accepted = request("cx/updateFacts", {"facts": facts})
        assert accepted["accepted"] is True and accepted["provider"] == "typed-fixture"
        results = request("workspace/symbol", {"query": "run_"})
        for name, line in (("run_valid", 0), ("run_legacy", 1)):
            candidates = [r for r in results if r["name"] == name and "data" in r]
            assert len(candidates) == 1, results
            item = candidates[0]
            assert item["location"]["uri"] == uri and "range" not in item["location"]
            resolved = request("workspaceSymbol/resolve", item)
            assert resolved["location"] == {"uri": uri, "range": extent(line)}, resolved
            assert resolved["data"] == item["data"]
        # Invalid optional binding cannot receive lazy current-provider data;
        # legacy eager/local search rows are a separate scope.
        for name in ("run_wrong_uri", "run_old_version", "run_nested"):
            assert all("data" not in row for row in results if row["name"] == name), results
        previous = next(row for row in results if row["name"] == "run_valid" and "data" in row)
        send("textDocument/didChange", {"textDocument": {"uri": uri, "version": 8},
                                      "contentChanges": [{"text": text}]})
        request("workspaceSymbol/resolve", previous, error=-32802)
        assert request("shutdown") is None
        send("exit")
        assert proc.wait(timeout=15) == 0
    finally:
        if proc.poll() is None:
            proc.kill()
            proc.wait(timeout=15)
        proc.stdin.close()
        proc.stdout.close()


if __name__ == "__main__":
    main()
