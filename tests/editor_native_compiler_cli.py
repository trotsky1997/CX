# SPDX-License-Identifier: Apache-2.0
"""Consume actual native CXC type observations through the owned editor tools."""
import argparse
import json
from pathlib import Path
import subprocess
import queue
import threading
import time

SOURCE = "int item = 7;\nint twice(int x) { return 2*x; }\nint main() { return twice(item); }\n"

class Client:
    def __init__(self, executable, root):
        self.process = subprocess.Popen([str(executable), "--stdio", "--root", str(root)],
                                        cwd=root, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                        stderr=subprocess.DEVNULL)
        self.sequence = 0
        self.root = root
        self.messages = queue.Queue()
        self.reader = threading.Thread(target=self.read_messages, daemon=True)
        self.reader.start()

    def send(self, method, params=None, identifier=None):
        message = {"jsonrpc": "2.0", "method": method}
        if params is not None:
            message["params"] = params
        if identifier is not None:
            message["id"] = identifier
        payload = json.dumps(message, ensure_ascii=False).encode("utf8")
        self.process.stdin.write(f"Content-Length: {len(payload)}\r\n\r\n".encode("ascii") + payload)
        self.process.stdin.flush()

    def read_messages(self):
        try:
            while True:
                length = None
                while True:
                    line = self.process.stdout.readline()
                    if not line:
                        self.messages.put(None)
                        return
                    if line == b"\r\n":
                        break
                    key, value = line.split(b":", 1)
                    if key.lower() == b"content-length":
                        length = int(value.strip())
                assert length is not None
                self.messages.put(json.loads(self.process.stdout.read(length).decode("utf8")))
        except Exception as error:
            self.messages.put(error)

    def request(self, method, params=None, expected_error=None):
        self.sequence += 1
        self.send(method, params, self.sequence)
        deadline = time.monotonic() + 25
        while True:
            try:
                body = self.messages.get(timeout=max(0, deadline - time.monotonic()))
            except queue.Empty as error:
                raise AssertionError("Timed out waiting for " + method) from error
            if body is None:
                raise AssertionError("Unexpected EOF while waiting for " + method)
            if isinstance(body, Exception):
                raise body
            if body.get("id") != self.sequence:
                continue
            if expected_error is not None:
                assert body["error"]["code"] == expected_error, body
                return None
            assert "result" in body and "error" not in body, body
            return body["result"]

    def close(self):
        try:
            self.request("shutdown")
            self.send("exit")
            self.process.stdin.close()
            assert self.process.wait(timeout=10) == 0
        finally:
            if self.process.poll() is None:
                self.process.kill()
                self.process.wait()

def position(row):
    line = row["line"] - 1
    prefix = SOURCE.splitlines()[line].encode("utf8")[:row["column"] - 1]
    return {"line": line, "character": len(prefix.decode("utf8").encode("utf-16-le")) // 2}

def open_and_import(client, file, report):
    uri = file.as_uri()
    initialized = client.request("initialize", {"rootUri": client.root.as_uri(), "capabilities": {}})
    assert "capabilities" in initialized
    client.send("initialized", {})
    client.send("textDocument/didOpen", {"textDocument": {"uri": uri, "languageId": "cpp", "version": 1, "text": SOURCE}})
    initial = client.request("typeServer/getSnapshot")
    imported = client.request("cx/updateCxcFacts", {"snapshot": initial, "directory": str(client.root),
                                                   "documents": {uri: {"text": SOURCE, "version": 1}},
                                                   "report": report})
    assert imported["accepted"] and imported["snapshot"] > initial
    return uri, imported["snapshot"]

def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--compiler", required=True, type=Path)
    parser.add_argument("--compile-device", choices=("cpu", "gpu"), default="cpu")
    parser.add_argument("--cxtsp", required=True, type=Path)
    parser.add_argument("--cxlsp", required=True, type=Path)
    parser.add_argument("--directory", required=True, type=Path)
    options = parser.parse_args()
    root = options.directory.resolve()
    root.mkdir(parents=True, exist_ok=True)
    file = root / "types.cpp"
    file.write_bytes(SOURCE.encode("utf8"))
    run = subprocess.run([str(options.compiler.resolve()), "emit", "editor-facts", "--backend=native", f"--compile-device={options.compile_device}",
                          "-std=c++29", str(file)],
                         cwd=root, stdout=subprocess.PIPE, stderr=subprocess.PIPE, check=True)
    report = json.loads(run.stdout)
    if options.compile_device == "gpu":
        lookup = report["scopeLookups"]
        assert lookup["device"] == "gpu" and lookup["status"] == "computed", lookup
        assert lookup["rows"], lookup
    types = {str(row["id"]): row for row in report["types"]}
    entities = {str(row["id"]): row.get("name") for row in report["entities"]}
    declaration = next(row for row in report["observations"]
                       if row.get("kind") == "declaration" and row.get("declared") is not None
                       and (row.get("name") == "item" or entities.get(str(row.get("entity"))) == "item"))
    type_row = types[str(declaration["declared"])]
    assert type_row["spelling"] == "int"
    point = position(declaration)
    location = {"start": point, "end": point}
    tsp = Client(options.cxtsp.resolve(), root)
    try:
        uri, snapshot = open_and_import(tsp, file, report)
        query = {"snapshot": snapshot, "arg": {"uri": uri, "range": location}}
        actual = tsp.request("typeServer/getDeclaredType", query)
        assert actual["kind"] == "cx.native-type/1" and actual["spelling"] == "int"
        tsp.send("textDocument/didChange", {"textDocument": {"uri": uri, "version": 2},
                                            "contentChanges": [{"text": SOURCE + "\n"}]})
        newer = tsp.request("typeServer/getSnapshot")
        assert newer > snapshot
        tsp.request("typeServer/getDeclaredType", query, expected_error=-32802)
        assert tsp.request("typeServer/getDeclaredType", {**query, "snapshot": newer}) is None
    finally:
        tsp.close()
    lsp = Client(options.cxlsp.resolve(), root)
    try:
        uri, _ = open_and_import(lsp, file, report)
        hover = lsp.request("textDocument/hover", {"textDocument": {"uri": uri}, "position": point})
        assert hover and "int" in json.dumps(hover)
    finally:
        lsp.close()

if __name__ == "__main__":
    main()
