#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Process-level CXLSP semantic full/range/delta parity source test.

Usage: cxlsp_semantic_parity_cli.py CX_EXECUTABLE FIXTURES
"""
import json
from pathlib import Path
import queue
import subprocess
import sys
import threading
import time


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


def utf16_length(text):
    return len(text.encode("utf-16-le")) // 2


def main():
    if len(sys.argv) != 3:
        raise SystemExit(__doc__)
    executable = str(Path(sys.argv[1]).resolve())
    directory = Path(sys.argv[2]).resolve()
    directory.mkdir(parents=True, exist_ok=True)
    process = subprocess.Popen(
        [executable, "--root", str(directory), "--stdio"], cwd=directory,
        stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    received = queue.Queue()
    stderr_tail = bytearray()

    def reader():
        try:
            while True:
                received.put(read_frame(process.stdout))
        except BaseException as error:
            received.put(error)

    def read_stderr():
        while True:
            chunk = process.stderr.read1(4096)
            if not chunk:
                return
            stderr_tail.extend(chunk)
            if len(stderr_tail) > 65536:
                del stderr_tail[:-65536]

    threading.Thread(target=reader, daemon=True).start()
    stderr_reader = threading.Thread(target=read_stderr, daemon=True)
    stderr_reader.start()

    def send(method, params=None, identity=None):
        message = {"jsonrpc": "2.0", "method": method}
        if params is not None:
            message["params"] = params
        if identity is not None:
            message["id"] = identity
        data = json.dumps(message, ensure_ascii=False).encode("utf-8")
        process.stdin.write(b"Content-Length: " + str(len(data)).encode("ascii") + b"\r\n\r\n" + data)
        process.stdin.flush()

    def response(identity):
        deadline = time.monotonic() + 15
        while True:
            message = received.get(timeout=max(0, deadline - time.monotonic()))
            if isinstance(message, BaseException):
                raise message
            if message.get("id") == identity and "method" not in message:
                if "error" in message:
                    raise AssertionError(message["error"])
                return message["result"]
            if time.monotonic() >= deadline:
                raise TimeoutError("timed out waiting for response")

    try:
        send("initialize", {"rootUri": directory.as_uri(), "capabilities": {
            "general": {"positionEncodings": ["utf-16"]}}}, 1)
        initialized = response(1)
        capabilities = initialized["capabilities"]
        assert capabilities["positionEncoding"] == "utf-16"
        assert capabilities["semanticTokensProvider"]["range"] is True
        send("initialized", {})
        uri = (directory / "semantic-parity.cpp").as_uri()
        text = "// emoji 😀\rint first = 1;\r\nint second = 2;\n"
        send("textDocument/didOpen", {"textDocument": {
            "uri": uri, "languageId": "cpp", "version": 1, "text": text}})
        params = {"textDocument": {"uri": uri}}
        entire = {"start": {"line": 0, "character": 0}, "end": {"line": 3, "character": 0}}
        send("textDocument/semanticTokens/full", params, 2)
        full = response(2)
        send("textDocument/semanticTokens/range", {**params, "range": entire}, 3)
        ranged = response(3)
        assert full["data"] and full["data"] == ranged["data"]
        line = 0
        seen = set()
        for index in range(0, len(full["data"]), 5):
            line += full["data"][index]
            seen.add(line)
        assert {0, 1, 2} <= seen, seen
        send("textDocument/semanticTokens/full/delta", {**params, "previousResultId": full["resultId"]}, 4)
        assert response(4)["edits"] == []
        send("shutdown", None, 5)
        assert response(5) is None
        send("exit")
        assert process.wait(timeout=15) == 0
    finally:
        if process.poll() is None:
            process.kill()
            process.wait(timeout=15)
        stderr_reader.join(timeout=1)
        for stream in (process.stdin, process.stdout, process.stderr):
            stream.close()


if __name__ == "__main__":
    main()
