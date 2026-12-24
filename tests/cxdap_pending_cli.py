#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""CXDAP pending-launch stdio cases. The selected fixture is never executed."""
import argparse
import json
from pathlib import Path
import queue
import subprocess
import tempfile
import threading


def frame(stream):
    length = None
    header_bytes = 0
    while True:
        line = stream.readline(8193)
        if not line:
            raise EOFError("adapter stream ended")
        header_bytes += len(line)
        if header_bytes > 8192:
            raise AssertionError("excessive DAP header")
        if line == b"\r\n":
            break
        key, separator, value = line.partition(b":")
        if separator and key.strip().lower() == b"content-length":
            length = int(value.strip())
    if length is None or not 0 <= length <= 16 * 1024 * 1024:
        raise AssertionError("missing or excessive DAP length")
    body = bytearray()
    while len(body) < length:
        data = stream.read(length - len(body))
        if not data:
            raise EOFError("incomplete DAP body")
        body.extend(data)
    return json.loads(body)


def exercise(arguments, root):
    child = root / "never-executed.cpp"
    child.write_text("// pending launch fixture; not an executable\n", encoding="utf-8")
    adapter = subprocess.Popen(arguments, cwd=root, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    incoming = queue.Queue()

    def read():
        try:
            while True:
                incoming.put(frame(adapter.stdout))
        except BaseException as error:
            incoming.put(error)

    threading.Thread(target=read, daemon=True).start()

    def send(identity, command, data=None):
        value = {"seq": identity, "type": "request", "command": command, "arguments": data or {}}
        body = json.dumps(value).encode("utf-8")
        adapter.stdin.write(b"Content-Length: " + str(len(body)).encode("ascii") + b"\r\n\r\n" + body)
        adapter.stdin.flush()

    def responses(*identities):
        pending = set(identities)
        result = {}
        while pending:
            message = incoming.get(timeout=15)
            if isinstance(message, BaseException):
                raise message
            assert "jsonrpc" not in message
            assert message.get("event") not in {"process", "module", "exited"}, "pending launch created a native program"
            if message.get("type") == "response" and message.get("request_seq") in pending:
                result[message["request_seq"]] = message
                pending.remove(message["request_seq"])
        return result

    try:
        send(1, "initialize", {"adapterID": "cxdap"})
        assert responses(1)[1]["body"]["supportsCancelRequest"]
        send(2, "launch", {"program": str(child), "cwd": str(root)})
        send(3, "cancel", {"requestId": 2})
        cancelled = responses(2, 3)
        assert cancelled[2]["success"] is False and cancelled[2]["message"] == "cancelled"
        assert cancelled[3]["success"] and cancelled[3]["body"]["cxdbg"]["cancelledPendingLaunch"]
        send(4, "configurationDone")
        assert responses(4)[4]["success"] is False
        send(5, "launch", {"program": str(child), "cwd": str(root)})
        send(6, "disconnect")
        closed = responses(5, 6)
        assert closed[5]["success"] is False and closed[5]["message"] == "cancelled"
        assert closed[6]["success"]
        assert adapter.wait(timeout=15) == 0, adapter.stderr.read().decode("utf-8", errors="replace")
    finally:
        if adapter.poll() is None:
            adapter.kill()
            adapter.wait(timeout=15)
        adapter.stdin.close()
        adapter.stdout.close()
        adapter.stderr.close()


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--cx", type=Path, required=True)
    parser.add_argument("--cxdap", type=Path)
    selected = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="cx_dap_pending_") as directory:
        root = Path(directory)
        exercise([str(selected.cx.resolve()), "dap", "--root", str(root)], root)
        if selected.cxdap:
            exercise([str(selected.cxdap.resolve()), "--stdio", "--root", str(root)], root)


if __name__ == "__main__":
    main()
