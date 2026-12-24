#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Process-level CXLSP on-type formatting source test.

Usage: cxlsp_on_type_formatting_cli.py CX_EXECUTABLE FIXTURES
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
        provider = capabilities["documentOnTypeFormattingProvider"]
        assert provider["firstTriggerCharacter"] == ";"
        assert provider["moreTriggerCharacter"] == ["}"]
        send("initialized", {})

        uri = (directory / "cxlsp-on-type.cpp").as_uri()
        lines = ["// preceding emoji 😀", "void example() {", "int value=1;",
                 "}  ", "// following line", ""]
        text = "\r\n".join(lines)
        send("textDocument/didOpen", {"textDocument": {
            "uri": uri, "languageId": "cpp", "version": 1, "text": text}})

        def format_at(identity, line, prefix, trigger):
            send("textDocument/onTypeFormatting", {
                "textDocument": {"uri": uri},
                "position": {"line": line, "character": utf16_length(prefix)},
                "ch": trigger, "options": {"tabSize": 2, "insertSpaces": True}}, identity)
            return response(identity)

        def check_edits(edits, line, prefix):
            assert isinstance(edits, list) and edits, "expected formatting edits"
            limit = utf16_length(prefix)
            for edit in edits:
                start = edit["range"]["start"]
                end = edit["range"]["end"]
                assert start["line"] == end["line"] == line, edit
                assert 0 <= start["character"] <= end["character"] <= limit, edit
                assert isinstance(edit["newText"], str)
                assert "\r" not in edit["newText"] and "\n" not in edit["newText"], edit
            # Apply edits to the active line only, using UTF-16 offsets.
            encoded = lines[line].encode("utf-16-le")
            previous_start = len(encoded) // 2
            for edit in sorted(edits, key=lambda e: e["range"]["start"]["character"], reverse=True):
                start = edit["range"]["start"]["character"]
                end = edit["range"]["end"]["character"]
                assert end <= previous_start, "overlapping edits"
                encoded = encoded[:2 * start] + edit["newText"].encode("utf-16-le") + encoded[2 * end:]
                previous_start = start
            formatted = encoded.decode("utf-16-le")
            assert formatted != lines[line], "expected a change to the active line"
            return formatted

        semicolon_prefix = "int value=1;"
        formatted = check_edits(format_at(2, 2, semicolon_prefix, ";"), 2, semicolon_prefix)
        assert "int" in formatted and "value" in formatted and ";" in formatted
        closing_prefix = "}"
        closing_edits = format_at(3, 3, closing_prefix, "}")
        # A correctly positioned closing brace may already be formatted.
        assert isinstance(closing_edits, list)
        for edit in closing_edits:
            start, end = edit["range"]["start"], edit["range"]["end"]
            assert start["line"] == end["line"] == 3, edit
            assert 0 <= start["character"] <= end["character"] <= utf16_length(closing_prefix), edit
            assert "\r" not in edit["newText"] and "\n" not in edit["newText"], edit
        mismatched = format_at(4, 2, semicolon_prefix, "}")
        assert mismatched == [], mismatched
        send("shutdown", None, 5)
        assert response(5) is None
        send("exit")
        assert process.wait(timeout=15) == 0, stderr_tail.decode("utf-8", "replace")
    finally:
        if process.poll() is None:
            process.kill()
            process.wait(timeout=15)
        stderr_reader.join(timeout=1)
        for stream in (process.stdin, process.stdout, process.stderr):
            stream.close()


if __name__ == "__main__":
    main()
