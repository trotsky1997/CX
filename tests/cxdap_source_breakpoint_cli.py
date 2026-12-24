# SPDX-License-Identifier: Apache-2.0
"""Build an actual PE/PDB fixture and exercise owned DAP breakpoints."""
import argparse
import json
from pathlib import Path
import queue
import shutil
import subprocess
import threading

from cxlsp_stdio import read_frame


FUNCTION = "cxdap_source_site"


def run(args, directory):
    result = subprocess.run([str(arg) for arg in args], cwd=directory, capture_output=True,
                            text=True, timeout=60)
    assert result.returncode == 0, result.stdout + result.stderr
    return result.stdout


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--cxdap", required=True, type=Path)
    parser.add_argument("--cxdbg", type=Path)
    parser.add_argument("--clang-cl", required=True, type=Path)
    parser.add_argument("--lld-link", required=True, type=Path)
    parser.add_argument("--directory", required=True, type=Path)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--hit-count", action="store_true")
    mode.add_argument("--logpoint", action="store_true")
    mode.add_argument("--function-name", action="store_true")
    opt = parser.parse_args()
    root = opt.directory.resolve()
    root.mkdir(parents=True, exist_ok=True)
    source = root / "owned-source.cpp"
    shutil.copyfile(Path(__file__).with_name("cxdap_source_breakpoint_child.cpp"), source)
    line = next(i for i, text in enumerate(source.read_text(encoding="utf8").splitlines(), 1)
                if "// Source breakpoint" in text)
    obj, exe, pdb = [root / ("owned-source." + suffix) for suffix in ("obj", "exe", "pdb")]
    run([opt.clang_cl.resolve(), "/nologo", "/c", "/Z7", "/Od", "/GS-",
         "/clang:--target=x86_64-pc-windows-msvc", "/Fo" + str(obj), source], root)
    run([opt.lld_link.resolve(), "/nologo", "/machine:x64", "/nodefaultlib",
         "/subsystem:console", "/entry:mainCRTStartup", "/debug:full",
         "/out:" + str(exe), "/pdb:" + str(pdb), obj], root)

    if opt.cxdbg:
        material = json.loads(run([opt.cxdbg.resolve(), "symbols", "--program", exe, "--symbols", pdb,
                                   "--root", root, "--json"], root))
        rows = material["metadata"]["pdbTypes"]["rows"]
        assert any(row.get("modifier", {}).get("type") == 0x74 for row in rows), rows

    process = subprocess.Popen([str(opt.cxdap.resolve()), "--stdio", "--root", str(root)],
                               cwd=root, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                               stderr=subprocess.PIPE)
    messages = queue.Queue()
    observed = []

    def reader():
        try:
            while True:
                messages.put(read_frame(process.stdout))
        except Exception as error:
            messages.put(error)

    threading.Thread(target=reader, daemon=True).start()

    def take():
        message = messages.get(timeout=20)
        if isinstance(message, Exception):
            raise message
        observed.append(message)
        return message

    def send(seq, command, arguments=None):
        body = json.dumps({"seq": seq, "type": "request", "command": command,
                           "arguments": arguments or {}}).encode("utf8")
        process.stdin.write(f"Content-Length: {len(body)}\r\n\r\n".encode("ascii") + body)
        process.stdin.flush()

    def response(seq):
        while True:
            message = take()
            if message.get("request_seq") == seq:
                assert message["success"], message
                return message.get("body")

    def wait_event(*names):
        while True:
            for message in observed:
                if message.get("event") in names:
                    return message
            take()

    try:
        send(1, "initialize", {"adapterID": "cxdap", "linesStartAt1": True, "pathFormat": "path"})
        capabilities = response(1)
        if opt.hit_count:
            assert capabilities["supportsHitConditionalBreakpoints"], capabilities
        if opt.logpoint:
            assert capabilities["supportsLogPoints"], capabilities
        if opt.function_name:
            assert capabilities["supportsFunctionBreakpoints"], capabilities
        send(2, "launch", {"program": str(exe), "cwd": str(root), "symbolFile": str(pdb), "stopOnEntry": False})
        identity = {"path": str(source)}
        location = {"line": line}
        if opt.hit_count or opt.logpoint:
            location["hitCondition"] = "2"
        if opt.logpoint:
            location["logMessage"] = "hello {{site}}"
        if opt.function_name:
            send(3, "setFunctionBreakpoints", {"breakpoints": [{"name": FUNCTION}]})
        else:
            send(3, "setBreakpoints", {"source": identity, "breakpoints": [location]})
        deferred = response(3)["breakpoints"][0]
        assert deferred["verified"] is False, deferred
        send(4, "configurationDone")
        response(2)
        response(4)

        if opt.logpoint:
            while not any(m.get("event") == "exited" for m in observed):
                message = take()
                assert message.get("event") != "stopped", observed
            assert not any(m.get("event") == "stopped" for m in observed), observed
            exited = next(m for m in observed if m.get("event") == "exited")
            assert exited["body"]["exitCode"] == 0, exited
            changes = [m["body"]["breakpoint"] for m in observed if m.get("event") == "breakpoint"]
            assert any(row["verified"] and row["id"] == deferred["id"] and row["line"] == line for row in changes), observed
            console = [m["body"]["output"] for m in observed
                       if m.get("event") == "output" and m["body"].get("category") == "console"]
            assert console == ["hello {site}\n"], observed
        elif opt.function_name:
            message = wait_event("stopped", "exited")
            assert message["event"] == "stopped", observed
            stop = message["body"]
            assert stop["reason"] == "breakpoint", stop
            assert stop.get("hitBreakpointIds") == [deferred["id"]], stop
            changes = [m["body"]["breakpoint"] for m in observed
                       if m.get("event") == "breakpoint" and m["body"].get("reason") == "changed"]
            assert any(row["id"] == deferred["id"] and row["verified"] is True for row in changes), observed
            send(5, "stackTrace", {"threadId": stop["threadId"]})
            frames = response(5)["stackFrames"]
            assert frames and frames[0].get("cxdbg", {}).get("functionName") == FUNCTION, frames
            send(6, "setFunctionBreakpoints", {"breakpoints": [{"name": FUNCTION}]})
            replacement = response(6)["breakpoints"]
            assert len(replacement) == 1 and replacement[0]["id"] == deferred["id"] and replacement[0]["verified"] is True, replacement
            send(7, "setFunctionBreakpoints", {"breakpoints": []})
            assert response(7)["breakpoints"] == []
            send(8, "continue", {"threadId": stop["threadId"]})
            response(8)
            terminal = wait_event("exited")
            assert not any(m.get("event") == "stopped" for m in observed[observed.index(message) + 1:]), observed
            assert terminal["body"]["exitCode"] == 0, terminal
        else:
            while True:
                message = take()
                if message.get("event") == "exited":
                    raise AssertionError(json.dumps(observed))
                if message.get("event") == "stopped":
                    stop = message["body"]
                    assert stop["reason"] == "breakpoint", observed
                    break
            changes = [m["body"]["breakpoint"] for m in observed if m.get("event") == "breakpoint"]
            assert any(row["verified"] and row["id"] == deferred["id"] and row["line"] == line for row in changes), observed
            if opt.hit_count:
                assert stop["hitBreakpointIds"] == [deferred["id"]], stop
            else:
                send(5, "setBreakpoints", {"source": identity, "breakpoints": []})
                assert response(5)["breakpoints"] == []
            send(6, "continue", {"threadId": stop["threadId"]})
            response(6)
            while True:
                message = take()
                assert message.get("event") != "stopped", observed
                if message.get("event") == "exited":
                    assert message["body"]["exitCode"] == 0, message
                    break
        assert process.wait(timeout=15) == 0, process.stderr.read().decode("utf8", "replace")
    finally:
        if process.poll() is None:
            process.kill()
            process.wait(timeout=15)
        for stream in (process.stdin, process.stdout, process.stderr):
            stream.close()


if __name__ == "__main__":
    main()
