#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Standalone CXLSP normalized typed hover content-format contract.

Usage: cxlsp_typed_hover_format_cli.py CXLSP_EXECUTABLE FIXTURE_DIRECTORY
"""
import json
from pathlib import Path
import queue
import subprocess
import sys
import threading
import time

from cxlsp_semantic_parity_cli import read_frame


def exercise(executable, directory, formats, expected_kind, expected_value):
    directory.mkdir(parents=True, exist_ok=True)
    process = subprocess.Popen(
        [executable, "--root", str(directory), "--stdio"], cwd=directory,
        stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)
    responses = queue.Queue()

    def reader():
        try:
            while True:
                responses.put(read_frame(process.stdout))
        except BaseException as error:
            responses.put(error)

    threading.Thread(target=reader, daemon=True).start()
    next_id = 0

    def send(method, params=None, identity=None):
        message = {"jsonrpc": "2.0", "method": method}
        if params is not None:
            message["params"] = params
        if identity is not None:
            message["id"] = identity
        body = json.dumps(message, ensure_ascii=False).encode("utf-8")
        process.stdin.write(b"Content-Length: " + str(len(body)).encode("ascii") +
                            b"\r\n\r\n" + body)
        process.stdin.flush()

    def request(method, params=None):
        nonlocal next_id
        next_id += 1
        send(method, params, next_id)
        deadline = time.monotonic() + 15
        while True:
            message = responses.get(timeout=max(0, deadline - time.monotonic()))
            if isinstance(message, BaseException):
                raise message
            if message.get("id") == next_id and "method" not in message:
                assert "error" not in message, message
                return message["result"]
            if time.monotonic() >= deadline:
                raise TimeoutError("waiting for typed hover response")

    try:
        capabilities = {}
        if formats is not None:
            capabilities = {"textDocument": {"hover": {"contentFormat": formats}}}
        initialized = request("initialize", {"rootUri": directory.as_uri(),
                                             "capabilities": capabilities})
        assert initialized["capabilities"]["hoverProvider"] is True
        send("initialized", {})
        uri = (directory / "typed-hover.cpp").as_uri()
        text = "int fixture_value;\n"
        start = text.index("fixture_value")
        position = {"line": 0, "character": start + 1}
        extent = {"start": {"line": 0, "character": start},
                  "end": {"line": 0, "character": start + len("fixture_value")}}
        send("textDocument/didOpen", {"textDocument": {
            "uri": uri, "languageId": "cpp", "version": 7, "text": text}})
        data = {"format": "cx-editor-facts/1", "provider": "typed-hover-fixture",
                "language": "cpp", "documents": {uri: {
                    "version": 7, "sourceText": text, "language": "cpp",
                    "types": [{
                        "range": extent,
                        "declared": {"kind": "cx.native-type/1", "spelling": "Widget*"},
                        "computed": {"kind": "cx.native-type/1", "cppSpelling": "Widget const*",
                                     "spelling": "legacy"},
                        "cx": {"moduleOrigin": "fixture.module",
                               "sourceLocation": "fixture.cpp:1:5"}
                    }]
                }}}
        accepted = request("cx/updateFacts", {"facts": data})
        assert accepted["accepted"] is True and accepted["provider"] == "typed-hover-fixture"
        params = {"textDocument": {"uri": uri}, "position": position}
        result = request("textDocument/hover", params)
        assert result == {"contents": {"kind": expected_kind, "value": expected_value},
                          "range": extent}, result
        # Outside exact supplied range cannot return the same typed hover.
        outside = request("textDocument/hover", {"textDocument": {"uri": uri},
                                                   "position": {"line": 0, "character": 0}})
        assert outside != result, outside
        send("textDocument/didChange", {"textDocument": {"uri": uri, "version": 8},
            "contentChanges": [{"text": "int changed_value;\n"}]})
        stale = request("textDocument/hover", params)
        assert stale != result, stale
        assert "fixture.module" not in json.dumps(stale), stale
        assert request("shutdown") is None
        send("exit")
        assert process.wait(timeout=15) == 0
    finally:
        if process.poll() is None:
            process.kill()
            process.wait(timeout=15)
        process.stdin.close()
        process.stdout.close()


def main():
    if len(sys.argv) != 3:
        raise SystemExit(__doc__)
    executable = str(Path(sys.argv[1]).resolve())
    directory = Path(sys.argv[2]).resolve()
    plain = ("Declared type: Widget*\n\nInferred type: Widget const*"
             "\n\nSource: fixture.cpp:1:5\n\nModule: fixture.module")
    markdown = ("**Declared type:** Widget\\*\n\n**Inferred type:** Widget const\\*"
                "\n\n**Source:** fixture\\.cpp:1:5\n\n**Module:** fixture\\.module")
    for name, formats, kind, value in [
        ("plain-first", ["plaintext", "markdown"], "plaintext", plain),
        ("markdown-first", ["markdown", "plaintext"], "markdown", markdown),
        ("default", None, "markdown", markdown),
    ]:
        exercise(executable, directory / name, formats, kind, value)
    print("CXLSP typed hover content-format PASS")


if __name__ == "__main__":
    main()
