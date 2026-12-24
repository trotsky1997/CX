#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Future process-level source test; this file was not executed for the change.

Usage: cxlsp_stdio.py CX_EXECUTABLE FIXTURES [--standalone]
The default form deliberately omits --provider to exercise cx lsp's own default.
Only the explicitly supplied CX/CXLSP child is started and terminated.
"""
import json
from pathlib import Path
import queue
import subprocess
import sys
import threading


def read_frame(stream):
    size = None
    header_bytes = 0
    while True:
        line = stream.readline(8193)
        if not line:
            raise EOFError("language service closed its protocol stream")
        header_bytes += len(line)
        if header_bytes > 8192 or not line.endswith(b"\r\n"):
            raise AssertionError("invalid protocol header")
        if line == b"\r\n":
            break
        key, separator, value = line.partition(b":")
        if not separator:
            raise AssertionError("stdout contains non-protocol output")
        if key.lower() == b"content-length":
            if size is not None:
                raise AssertionError("duplicate message size")
            size = int(value.strip())
    if size is None or not 0 <= size <= 16 * 1024 * 1024:
        raise AssertionError("missing or excessive message size")
    data = bytearray()
    while len(data) < size:
        chunk = stream.read(size - len(data))
        if not chunk:
            raise EOFError("incomplete message")
        data.extend(chunk)
    return json.loads(data.decode("utf-8"))


def main():
    if len(sys.argv) not in (3, 4) or (len(sys.argv) == 4 and sys.argv[3] != "--standalone"):
        raise SystemExit(__doc__)
    executable = str(Path(sys.argv[1]).resolve())
    fixtures = Path(sys.argv[2]).resolve()
    args = [executable]
    args += ["--stdio"] if len(sys.argv) == 4 else ["lsp"]
    args += ["--root", str(fixtures)]
    process = subprocess.Popen(args, cwd=fixtures, stdin=subprocess.PIPE,
                               stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    received = queue.Queue()

    def reader():
        try:
            while True:
                received.put(read_frame(process.stdout))
        except BaseException as error:
            received.put(error)

    threading.Thread(target=reader, daemon=True).start()

    def send(method, params=None, identity=None):
        message = {"jsonrpc": "2.0", "method": method}
        if params is not None:
            message["params"] = params
        if identity is not None:
            message["id"] = identity
        data = json.dumps(message, ensure_ascii=False).encode("utf-8")
        process.stdin.write(b"Content-Length: " + str(len(data)).encode("ascii") + b"\r\n\r\n" + data)
        process.stdin.flush()

    def take(identity=None, method=None):
        while True:
            message = received.get(timeout=15)
            if isinstance(message, BaseException):
                raise message
            if identity is not None and message.get("id") == identity:
                if "error" in message:
                    raise AssertionError(message["error"])
                return message["result"]
            if method is not None and message.get("method") == method:
                return message["params"]

    try:
        send("initialize", {"rootUri": fixtures.as_uri(), "capabilities": {
            "workspace": {"workspaceEdit": {"documentChanges": True}}}}, 1)
        initialized = take(identity=1)
        assert initialized["serverInfo"]["name"] == "CXLSP"
        assert initialized["capabilities"]["positionEncoding"] == "utf-16"
        assert "renameProvider" not in initialized["capabilities"]
        send("initialized", {})
        uri = "untitled:cxlsp-source.cpp"
        text = "// 😀\nint local_value=1;  \n"
        send("textDocument/didOpen", {"textDocument": {
            "uri": uri, "languageId": "cpp", "version": 1, "text": text}})
        diagnostics = take(method="textDocument/publishDiagnostics")
        assert diagnostics["uri"] == uri and diagnostics["version"] == 1
        send("textDocument/documentSymbol", {"textDocument": {"uri": uri}}, 2)
        symbols = take(identity=2)
        assert any(symbol["name"] == "local_value" for symbol in symbols)
        send("textDocument/semanticTokens/full", {"textDocument": {"uri": uri}}, 3)
        assert len(take(identity=3)["data"]) % 5 == 0
        send("textDocument/formatting", {"textDocument": {"uri": uri, "version": 1},
             "options": {"tabSize": 2, "insertSpaces": True}}, 4)
        assert take(identity=4)
        send("shutdown", None, 5)
        assert take(identity=5) is None
        send("exit")
        assert process.wait(timeout=15) == 0, process.stderr.read().decode("utf-8", "replace")
    finally:
        if process.poll() is None:
            process.kill()
            process.wait(timeout=15)
        for stream in (process.stdin, process.stdout, process.stderr):
            stream.close()


if __name__ == "__main__":
    main()
