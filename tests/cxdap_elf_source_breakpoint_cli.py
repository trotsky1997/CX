# SPDX-License-Identifier: Apache-2.0
"""Exercise owned ELF source breakpoints through a local DAP session."""
import argparse
import json
from pathlib import Path
import queue
import socket
import subprocess
import tempfile
import threading
import time


CHILD = r'''#include <cstdio>

extern "C" __attribute__((noinline)) int cxdap_elf_source_site(int input) {
    volatile int result = input * 2 + 1; // Source breakpoint
    std::printf("value=%d\n", static_cast<int>(result));
    return result;
}

int main() {
    const int first = cxdap_elf_source_site(2);
    const int second = cxdap_elf_source_site(7);
    return first == 5 && second == 15 ? 0 : 1;
}
'''


def read_frame(stream):
    headers = {}
    while True:
        line = stream.readline()
        if not line:
            raise EOFError("DAP stream closed")
        if line == b"\r\n":
            break
        key, separator, value = line.partition(b":")
        if not separator:
            raise ValueError("Invalid DAP header")
        headers[key.strip().lower()] = value.strip()
    size = int(headers[b"content-length"])
    if not 0 < size <= 16 * 1024 * 1024:
        raise ValueError("Invalid DAP frame size")
    body = stream.read(size)
    if len(body) != size:
        raise EOFError("Incomplete DAP frame")
    return json.loads(body.decode("utf8"))


class Session:
    def __init__(self, adapter, root, transport):
        self.endpoint_dir = tempfile.TemporaryDirectory(prefix="cxdap-elf-") if transport == "ipc" else None
        self.connection = None
        args = [str(adapter), "--root", str(root)]
        if self.endpoint_dir:
            endpoint = str(Path(self.endpoint_dir.name) / "dap.sock")
            args += ["--transport", "ipc", "--endpoint", endpoint]
        else:
            args.append("--stdio")
        self.process = subprocess.Popen(
            args, cwd=root, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        self.input = self.process.stdout
        self.output = self.process.stdin
        if self.endpoint_dir:
            try:
                self.connection = socket.socket(socket.AF_UNIX)
                deadline = time.monotonic() + 10
                while True:
                    try:
                        self.connection.connect(endpoint)
                    except (FileNotFoundError, ConnectionRefusedError):
                        if self.process.poll() is not None or time.monotonic() >= deadline:
                            raise
                        time.sleep(0.02)
                    else:
                        break
                self.input = self.connection.makefile("rb")
                self.output = self.connection.makefile("wb")
            except BaseException:
                self.close()
                raise
        self.messages = queue.Queue()
        self.observed = []
        self.pending = []
        self.seq = 0
        self.stderr = bytearray()
        threading.Thread(target=self._reader, daemon=True).start()
        threading.Thread(target=self._stderr_reader, daemon=True).start()

    def _reader(self):
        try:
            while True:
                self.messages.put(read_frame(self.input))
        except Exception as error:
            self.messages.put(error)

    def _stderr_reader(self):
        try:
            while True:
                chunk = self.process.stderr.read(4096)
                if not chunk:
                    break
                self.stderr.extend(chunk)
        except (OSError, ValueError):
            pass

    def send(self, command, arguments=None):
        self.seq += 1
        body = json.dumps({"seq": self.seq, "type": "request", "command": command,
                           "arguments": arguments or {}}).encode("utf8")
        self.output.write(f"Content-Length: {len(body)}\r\n\r\n".encode("ascii") + body)
        self.output.flush()
        return self.seq

    def wait_for(self, predicate, timeout=20):
        for index, message in enumerate(self.pending):
            if predicate(message):
                return self.pending.pop(index)
        deadline = time.monotonic() + timeout
        while True:
            remaining = deadline - time.monotonic()
            if remaining <= 0:
                raise TimeoutError(f"DAP timeout; messages: {self.observed!r}")
            try:
                message = self.messages.get(timeout=remaining)
            except queue.Empty as error:
                raise TimeoutError(f"DAP timeout; messages: {self.observed!r}") from error
            if isinstance(message, Exception):
                raise message
            self.observed.append(message)
            if predicate(message):
                return message
            self.pending.append(message)

    def response(self, seq):
        message = self.wait_for(lambda m: m.get("type") == "response" and m.get("request_seq") == seq)
        assert message.get("success"), message
        return message.get("body") or {}

    def request(self, command, arguments=None):
        return self.response(self.send(command, arguments))

    def event(self, name):
        return self.wait_for(lambda m: m.get("type") == "event" and m.get("event") == name)["body"]

    def stopped(self):
        message = self.wait_for(lambda m: m.get("type") == "event" and m.get("event") in ("stopped", "exited"))
        assert message["event"] == "stopped", self.observed
        assert message["body"]["reason"] == "breakpoint", message
        return message["body"]

    def close(self):
        if self.process.poll() is None:
            self.process.kill()
        self.process.wait(timeout=15)
        for stream in {self.input, self.output, self.process.stdin, self.process.stdout, self.process.stderr}:
            stream.close()
        if self.connection:
            self.connection.close()
        if self.endpoint_dir:
            self.endpoint_dir.cleanup()


def check_stack(session, stop, source, line):
    thread = stop["threadId"]
    frames = session.request("stackTrace", {"threadId": thread})["stackFrames"]
    assert frames, stop
    frame = frames[0]
    assert frame["line"] == line, frame
    recorded = frame.get("source", {}).get("path")
    if recorded is None:
        recorded = frame.get("source", {}).get("adapterData", {}).get("recordedPath")
    assert recorded and Path(recorded).resolve() == source, frame
    return thread, frame["instructionPointerReference"]


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--cxdap", required=True, type=Path)
    parser.add_argument("--cxx", required=True, type=Path)
    parser.add_argument("--directory", required=True, type=Path)
    parser.add_argument("--pie", choices=("fixed", "pie"), required=True)
    parser.add_argument("--transport", choices=("stdio", "ipc"), default="stdio")
    opt = parser.parse_args()
    root = opt.directory.resolve()
    root.mkdir(parents=True, exist_ok=True)
    source = root / "cxdap-elf-source.cpp"
    source.write_text(CHILD, encoding="utf8")
    lines = [i for i, text in enumerate(CHILD.splitlines(), 1) if "// Source breakpoint" in text]
    assert len(lines) == 1
    line = lines[0]
    program = root / ("cxdap-elf-source-" + opt.pie)
    flags = ["-fPIE", "-pie"] if opt.pie == "pie" else ["-fno-pie", "-no-pie"]
    result = subprocess.run([str(opt.cxx.resolve()), "-std=c++17", "-g", "-gdwarf-5", "-O0",
                             *flags, str(source), "-o", str(program)], cwd=root,
                            capture_output=True, text=True, timeout=60)
    assert result.returncode == 0, result.stdout + result.stderr

    session = Session(opt.cxdap.resolve(), root, opt.transport)
    try:
        session.request("initialize", {"adapterID": "cxdap", "linesStartAt1": True, "pathFormat": "path"})
        launch = session.send("launch", {"program": str(program), "cwd": str(root), "stopOnEntry": False})
        identity = {"path": str(source)}
        deferred = session.request("setBreakpoints", {"source": identity, "breakpoints": [{"line": line}]})["breakpoints"]
        assert len(deferred) == 1 and not deferred[0]["verified"], deferred
        configuration = session.send("configurationDone")
        session.response(launch)
        session.response(configuration)

        first = session.stopped()
        changes = [m["body"]["breakpoint"] for m in session.observed
                   if m.get("event") == "breakpoint"]
        assert any(b.get("verified") and b.get("id") == deferred[0]["id"] and b.get("line") == line
                   for b in changes), session.observed
        thread, instruction = check_stack(session, first, source, line)
        installed = session.request("setInstructionBreakpoints", {
            "breakpoints": [{"instructionReference": instruction}],
        })["breakpoints"]
        assert len(installed) == 1 and installed[0]["verified"], installed
        cleared = session.request("setBreakpoints", {"source": identity, "breakpoints": []})
        assert cleared["breakpoints"] == [], cleared
        session.request("continue", {"threadId": thread})
        second = session.stopped()
        thread, repeated_instruction = check_stack(session, second, source, line)
        assert repeated_instruction == instruction, second
        session.request("stepIn", {"threadId": thread, "granularity": "instruction"})
        step = session.event("stopped")
        assert step["reason"] == "step" and step["threadId"] == thread, step
        cleared = session.request("setInstructionBreakpoints", {"breakpoints": []})
        assert cleared["breakpoints"] == [], cleared
        session.request("continue", {"threadId": thread})
        exited = session.event("exited")
        assert exited["exitCode"] == 0, exited
        output = "".join(m["body"].get("output", "") for m in session.observed
                         if m.get("event") == "output" and m["body"].get("category") == "stdout")
        assert output.replace("\r\n", "\n") == "value=5\nvalue=15\n", (output, session.observed)
        assert session.process.wait(timeout=15) == 0, bytes(session.stderr).decode("utf8", "replace")
    finally:
        session.close()


if __name__ == "__main__":
    main()
