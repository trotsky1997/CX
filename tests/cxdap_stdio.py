#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Exercise the owned debug child through the normal DAP protocol.

Usage: cxdap_stdio.py CXDAP_EXECUTABLE EXPLICIT_CXDBG_CHILD [--cx]
--cx selects the default cx dap route instead of the standalone cxdap component.
Only these explicitly supplied child processes are launched by the test.
"""
import argparse
import json
from pathlib import Path
import queue
import subprocess
import threading
from cxlsp_stdio import read_frame


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("adapter", type=Path)
    parser.add_argument("child", type=Path)
    parser.add_argument("--cx", action="store_true")
    parser.add_argument("--breakpoints", type=Path, metavar="CXDBG")
    parser.add_argument("--elf-stack", choices=("pie", "fixed"))
    options = parser.parse_args()
    adapter = str(options.adapter.resolve())
    child = options.child.resolve()
    args = [adapter] + (["dap"] if options.cx else ["--stdio"])
    rva = None
    if options.breakpoints:
        material = json.loads(subprocess.check_output(
            [str(options.breakpoints.resolve()), "symbols", "--program", str(child),
             "--root", str(child.parent), "--json"], cwd=child.parent, timeout=20))
        rva = next(row["rva"] for row in material["metadata"]["exports"]
                   if "owned_breakpoint_site" in row["names"])
    args += ["--root", str(child.parent)]
    process = subprocess.Popen(args, cwd=child.parent, stdin=subprocess.PIPE,
                               stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    received = queue.Queue()

    def reader():
        try:
            while True:
                received.put(read_frame(process.stdout))
        except BaseException as error:
            received.put(error)

    threading.Thread(target=reader, daemon=True).start()

    def send(sequence, command, arguments=None):
        value = {"seq": sequence, "type": "request", "command": command,
                 "arguments": {} if arguments is None else arguments}
        data = json.dumps(value, ensure_ascii=False).encode("utf-8")
        process.stdin.write(b"Content-Length: " + str(len(data)).encode("ascii") + b"\r\n\r\n" + data)
        process.stdin.flush()

    def take():
        message = received.get(timeout=15)
        if isinstance(message, BaseException):
            raise message
        assert "jsonrpc" not in message
        return message

    def response(identity):
        while True:
            message = take()
            if message.get("type") == "response" and message.get("request_seq") == identity:
                assert message["success"], message
                return message.get("body")

    try:
        send(1, "initialize", {"adapterID": "cxdap", "linesStartAt1": True, "pathFormat": "path"})
        capabilities = response(1)
        assert capabilities["cxdbg"]["launchOwnedProgramOnly"]
        assert not capabilities["supportsReadMemoryRequest"]
        send(2, "launch", {"program": str(child), "cwd": str(child.parent),
             "args": ["two words", "中文"], "stopOnEntry": True})
        send(3, "configurationDone")
        response(2)
        response(3)
        thread = None
        while thread is None:
            message = take()
            if message.get("event") == "stopped":
                assert message["body"]["reason"] == "entry"
                thread = message["body"]["threadId"]
        send(4, "threads")
        assert any(item["id"] == thread for item in response(4)["threads"])
        sequence = 5
        if capabilities["supportsSteppingGranularity"]:
            send(sequence, "stepIn", {"threadId": thread, "granularity": "instruction"})
            response(sequence)
            sequence += 1
            while True:
                message = take()
                if message.get("event") == "stopped":
                    assert message["body"]["reason"] == "step", message
                    assert message["body"]["threadId"] == thread, message
                    break
        if options.elf_stack:
            send(sequence, "continue", {"threadId": thread})
            response(sequence)
            sequence += 1
            while True:
                message = take()
                if message.get("event") == "exited":
                    raise AssertionError("Owned ELF exited before its source stack stop")
                if message.get("event") == "stopped":
                    assert message["body"]["threadId"] == thread, message
                    assert message["body"]["reason"] == "exception", message
                    break
            send(sequence, "stackTrace", {"threadId": thread, "levels": 4})
            frames = response(sequence)["stackFrames"]
            sequence += 1
            assert frames[0]["cxdbg"].get("addressKind") == "elf-link-time-virtual-address", frames
            assert frames[0]["source"]["name"] == "cxdbg_elf_stack_child.cpp", frames
            assert frames[0]["line"] in (3, 4), frames
            if options.elf_stack == "fixed":
                assert frames[0]["cxdbg"]["moduleOffset"] == int(frames[0]["instructionPointerReference"], 16), frames
            else:
                assert frames[0]["cxdbg"]["moduleOffset"] != int(frames[0]["instructionPointerReference"], 16), frames
            assert any(frame.get("source", {}).get("name") == "cxdbg_elf_stack_child.cpp" and
                       frame["cxdbg"]["addressRole"] == "return-address" for frame in frames[1:]), frames
        if rva is not None:
            assert capabilities["supportsInstructionBreakpoints"], capabilities
            send(sequence, "modules")
            modules = response(sequence)["modules"]
            sequence += 1
            image = next(item for item in modules if item["cxdbg"]["mainImage"])
            address = hex(int(image["cxdbg"]["imageBase"], 16) + rva)
            send(sequence, "setInstructionBreakpoints", {"breakpoints": [{"instructionReference": address}]})
            installed = response(sequence)["breakpoints"]
            assert len(installed) == 1 and installed[0]["verified"], installed
            sequence += 1
            for _ in range(2):
                send(sequence, "continue", {"threadId": thread})
                response(sequence)
                sequence += 1
                while True:
                    message = take()
                    if message.get("event") == "exited":
                        raise AssertionError("Owned program exited before the expected breakpoint")
                    if message.get("event") == "stopped":
                        assert message["body"]["reason"] == "breakpoint", message
                        assert message["body"]["threadId"] == thread, message
                        break
            send(sequence, "setInstructionBreakpoints", {"breakpoints": []})
            assert response(sequence)["breakpoints"] == []
            sequence += 1
        send(sequence, "continue", {"threadId": thread})
        response(sequence)
        output, errors = [], []
        exit_code = None
        while True:
            message = take()
            if message.get("event") == "output":
                category = message["body"]["category"]
                if category == "stdout": output.append(message["body"]["output"])
                if category == "stderr": errors.append(message["body"]["output"])
            elif message.get("event") == "exited":
                exit_code = message["body"]["exitCode"]
            elif message.get("event") == "terminated":
                break
        assert exit_code == 0
        if rva is None and not options.elf_stack:
            assert "Content-Length: 999" in "".join(output)
            assert "stdin:eof" in "".join(output)
            assert "argument:中文" in "".join(output)
            assert "child stderr 😀" in "".join(errors)
        assert process.wait(timeout=15) == 0, process.stderr.read().decode("utf-8", "replace")
    finally:
        if process.poll() is None:
            process.kill()
            process.wait(timeout=15)
        for stream in (process.stdin, process.stdout, process.stderr):
            stream.close()


if __name__ == "__main__":
    main()
