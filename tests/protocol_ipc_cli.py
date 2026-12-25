# SPDX-License-Identifier: Apache-2.0
"""CLI test: python protocol_ipc_cli.py /path/to/cx.

Only starts its own local CX server. IPC carries the same Content-Length
JSON-RPC bytes as stdio. Use --stdio-only to test stdio without claiming IPC.
"""
from __future__ import annotations

import argparse
import io
import json
import os
from pathlib import Path
import queue
import socket
import subprocess
import tempfile
import threading
import time


def frame(value: dict) -> bytes:
    body = json.dumps(value, ensure_ascii=False, separators=(",", ":")).encode("utf-8")
    return f"Content-Length: {len(body)}\r\n\r\n".encode("ascii") + body


def exact(stream, size: int) -> bytes:
    result = bytearray()
    while len(result) < size:
        part = stream.read(size - len(result))
        if not part:
            raise AssertionError("IPC ended inside a Content-Length frame")
        result.extend(part)
    return bytes(result)


def message(stream) -> dict:
    header = bytearray()
    while not header.endswith(b"\r\n\r\n"):
        header.extend(exact(stream, 1))
        if len(header) > 8192:
            raise AssertionError("unexpected oversized response header")
    fields = {}
    for line in bytes(header[:-4]).split(b"\r\n"):
        name, value = line.split(b":", 1)
        fields[name.lower()] = value.strip()
    size = int(fields[b"content-length"])
    if size > 16 * 1024 * 1024:
        raise AssertionError("unexpected oversized response body")
    return json.loads(exact(stream, size))


def response(stream, request_id: int):
    # The same stream also contains diagnostics/snapshot notifications.
    result_queue = queue.Queue(maxsize=1)

    def read_response():
        try:
            while True:
                result = message(stream)
                if result.get("id") == request_id:
                    if "error" in result:
                        raise AssertionError(result["error"])
                    result_queue.put((True, result.get("result")))
                    return
        except BaseException as error:
            result_queue.put((False, error))

    reader = threading.Thread(target=read_response, daemon=True)
    reader.start()
    try:
        ok, result = result_queue.get(timeout=5)
    except queue.Empty as error:
        raise AssertionError("own local editor server did not reply before the test deadline") from error
    if not ok:
        raise result
    reader.join()
    return result


def send(stream, value: dict, fragmented: bool = False):
    data = frame(value)
    offset = 0
    while offset < len(data):
        size = min(3 if fragmented else len(data), len(data) - offset)
        written = stream.write(data[offset:offset + size])
        if not written:
            raise AssertionError("local IPC stream accepted no bytes")
        offset += written
    stream.flush()


def connect(endpoint: str, process):
    deadline = time.monotonic() + 5
    last_error = None
    while time.monotonic() < deadline:
        if process.poll() is not None:
            raise AssertionError("own local CX process exited before listening")
        if os.name == "nt":
            try:
                return open(r"\\.\pipe\cx-ipc-" + endpoint, "r+b", buffering=0)
            except OSError as error:
                last_error = error
        else:
            client = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
            client.settimeout(5)
            try:
                client.connect(endpoint)
                # The file owns a reference; closing both releases the socket.
                stream = client.makefile("rwb", buffering=0)
                client.close()
                return stream
            except OSError as error:
                last_error = error
                client.close()
        time.sleep(0.01)
    raise AssertionError(f"own local endpoint was unavailable: {last_error}")


def request(method: str, request_id=None, params=None) -> dict:
    value = {"jsonrpc": "2.0", "method": method}
    if request_id is not None:
        value["id"] = request_id
    if params is not None:
        value["params"] = params
    return value


def ipc_session(binary: Path, root: Path, kind: str, entry=None):
    endpoint = (f"editor-cli-{os.getpid()}-{time.monotonic_ns()}" if os.name == "nt"
                else str(root / f"{kind}.sock"))
    if entry is None:
        entry = ["protocol", "serve", "--kind", kind]
    process = subprocess.Popen([str(binary), *entry,
                                "--transport", "ipc", "--endpoint", endpoint,
                                "--root", str(root)], stdin=subprocess.DEVNULL,
                               stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    stream = None
    try:
        stream = connect(endpoint, process)
        send(stream, request("initialize", 1, {"rootUri": root.as_uri()}), fragmented=True)
        initialized = response(stream, 1)
        assert "capabilities" in initialized
        if kind == "lsp":
            uri = (root / "unsaved.cpp").as_uri()
            send(stream, request("textDocument/didOpen", params={"textDocument": {
                "uri": uri, "version": 4, "languageId": "cpp",
                "text": "// 😀 unsaved\nint ipc_value = 7;\n"}}), fragmented=True)
            send(stream, request("textDocument/documentSymbol", 2, {"textDocument": {"uri": uri}}))
            assert any(symbol["name"] == "ipc_value" for symbol in response(stream, 2))
        send(stream, request("typeServer/getSnapshot", 3, {}))
        assert isinstance(response(stream, 3), int)
        send(stream, request("shutdown", 4))
        assert response(stream, 4) is None
        send(stream, request("exit"))
        assert process.wait(timeout=5) == 0
        output, error = process.communicate(timeout=2)
        assert output == b"", "IPC framing and server notices must not appear on process stdout"
        assert error == b"", error.decode("utf-8", errors="replace")
        if os.name != "nt":
            assert not Path(endpoint).exists(), "the listener must release its own socket path"
    finally:
        if process.poll() is None:
            process.kill()
        if stream is not None:
            stream.close()
        process.communicate(timeout=5)


def stdio_and_errors(binary: Path, root: Path):
    packets = b"".join(frame(value) for value in [
        request("initialize", 1, {"rootUri": root.as_uri()}),
        request("typeServer/getSnapshot", 2, {}), request("shutdown", 3), request("exit")])
    legacy = subprocess.run([str(binary), "protocol", "serve", "--kind", "tsp", "--root", str(root)],
                            input=packets, capture_output=True, timeout=5)
    assert legacy.returncode == 0, legacy.stderr.decode("utf-8", errors="replace")
    reader = io.BytesIO(legacy.stdout)
    results = {}
    while reader.tell() < len(legacy.stdout):
        value = message(reader)
        if "id" in value:
            results[value["id"]] = value
    assert "capabilities" in results[1]["result"] and isinstance(results[2]["result"], int)
    for arguments in [
        ["--transport", "ipc"],
        ["--transport", "stdio", "--endpoint", "explicit"],
        ["--transport", "ipc", "--endpoint", "explicit", "--kind", "dap", "--backend", "gdb"],
    ]:
        rejected = subprocess.run([str(binary), "protocol", "serve", "--root", str(root), *arguments],
                                  stdin=subprocess.DEVNULL, capture_output=True, timeout=5)
        assert rejected.returncode != 0, "unsupported or ambiguous transport must fail explicitly"


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("cx", nargs="?", type=Path, help="explicit already-built CX executable")
    parser.add_argument("--cx", dest="cx_flag", type=Path)
    parser.add_argument("--cxlsp", type=Path, help="optional standalone CXLSP executable")
    parser.add_argument("--stdio-only", action="store_true", help="run stdio and transport rejection cases only")
    args = parser.parse_args()
    if not (args.cx_flag or args.cx):
        parser.error("an explicit CX executable is required")
    binary = (args.cx_flag or args.cx).resolve()
    with tempfile.TemporaryDirectory(prefix="cx-editor-ipc-") as directory:
        root = Path(directory).resolve()
        stdio_and_errors(binary, root)
        print("PASS: stdio TSP lifecycle and explicit transport rejection", flush=True)
        if args.stdio_only:
            print("NOT RUN: local IPC sessions", flush=True)
            return
        ipc_session(binary, root, "lsp")
        ipc_session(binary, root, "tsp")
        ipc_session(binary, root, "lsp", ["lsp"])
        if args.cxlsp:
            ipc_session(args.cxlsp.resolve(), root, "lsp", [])


if __name__ == "__main__":
    main()
