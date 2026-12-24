# SPDX-License-Identifier: Apache-2.0
"""Exercise installed CX editor tools through their local command lines and stdio."""

import argparse
import io
import json
from pathlib import Path
import subprocess
import sys
import tempfile


TIMEOUT = 30
MAX_FRAME = 16 * 1024 * 1024


def frame(message):
    body = json.dumps(message, ensure_ascii=False, separators=(",", ":")).encode("utf-8")
    return f"Content-Length: {len(body)}\r\n\r\n".encode("ascii") + body


def read_messages(data):
    stream = io.BytesIO(data)
    messages = []
    while stream.tell() < len(data):
        headers = {}
        while True:
            line = stream.readline(8193)
            if not line or len(line) > 8192 or not line.endswith(b"\r\n"):
                raise AssertionError("Invalid protocol header")
            if line == b"\r\n":
                break
            name, separator, value = line[:-2].partition(b":")
            if not separator:
                raise AssertionError("Malformed protocol header")
            key = name.strip().lower()
            if key in headers:
                raise AssertionError("Duplicate protocol header")
            headers[key] = value.strip()
        length = headers.get(b"content-length", b"")
        if not length.isdigit() or not 0 < int(length) <= MAX_FRAME:
            raise AssertionError("Invalid Content-Length")
        body = stream.read(int(length))
        if len(body) != int(length):
            raise AssertionError("Truncated protocol message")
        message = json.loads(body.decode("utf-8"))
        if not isinstance(message, dict):
            raise AssertionError("Expected a protocol object")
        messages.append(message)
    return messages


def run_tool(executable, arguments, directory, payload=b""):
    try:
        result = subprocess.run(
            [str(executable), *arguments],
            input=payload,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            cwd=directory,
            timeout=TIMEOUT,
            check=False,
        )
    except subprocess.TimeoutExpired as error:
        raise AssertionError(f"{executable.name} timed out") from error
    if result.returncode != 0:
        stderr = result.stderr.decode("utf-8", errors="replace")
        raise AssertionError(f"{executable.name} exited with {result.returncode}: {stderr}")
    return result.stdout


def lsp_request(method, request_id=None, params=None):
    message = {"jsonrpc": "2.0", "method": method}
    if request_id is not None:
        message["id"] = request_id
    if params is not None:
        message["params"] = params
    return frame(message)


def lsp_result(messages, request_id):
    responses = [m for m in messages if m.get("id") == request_id and "method" not in m]
    if len(responses) != 1:
        raise AssertionError(f"Expected one LSP response for {request_id}")
    response = responses[0]
    if response.get("jsonrpc") != "2.0" or "error" in response or "result" not in response:
        raise AssertionError(f"Unsuccessful LSP response: {response}")
    return response["result"]


def exercise_lsp(executable, directory):
    payload = b"".join((
        lsp_request("initialize", 1, {
            "processId": None,
            "rootUri": directory.as_uri(),
            "capabilities": {},
        }),
        lsp_request("initialized", params={}),
        lsp_request("shutdown", 2),
        lsp_request("exit"),
    ))
    messages = read_messages(run_tool(executable, ["--stdio", "--root", str(directory)], directory, payload))
    if any(m.get("jsonrpc") != "2.0" for m in messages):
        raise AssertionError("Invalid JSON-RPC version")
    initialized = lsp_result(messages, 1)
    if not isinstance(initialized, dict) or not isinstance(initialized.get("capabilities"), dict):
        raise AssertionError("Missing LSP server capabilities")
    if lsp_result(messages, 2) is not None:
        raise AssertionError("LSP shutdown must return null")


def advertised_python(value):
    """Recognize enabled Python entries in capability lists or mappings."""
    if isinstance(value, str):
        return value.lower() in {"python", "python3", "py"}
    if isinstance(value, list):
        return any(advertised_python(item) for item in value)
    if isinstance(value, dict):
        return any(
            (key.lower() in {"python", "python3", "py"} and item not in (False, None))
            or advertised_python(item)
            for key, item in value.items()
        )
    return False


def exercise_tsp(executable, directory):
    output = run_tool(executable, ["--capabilities", "--root", str(directory)], directory)
    text = output.decode("utf-8")
    upper = text.upper()
    if "CPP" not in upper or "CPP2" not in upper or "NATIVE" not in upper:
        raise AssertionError(f"Missing native CPP/CPP2 capabilities: {text}")
    try:
        capabilities = json.loads(text)
    except json.JSONDecodeError:
        # Some installations expose capabilities as text.
        if "python" in text.lower():
            raise AssertionError(f"Unexpected Python capability: {text}")
    else:
        if advertised_python(capabilities):
            raise AssertionError(f"Unexpected Python provider: {text}")


def dap_request(sequence, command, arguments):
    return frame({
        "seq": sequence,
        "type": "request",
        "command": command,
        "arguments": arguments,
    })


def dap_response(messages, sequence, command):
    responses = [m for m in messages if m.get("type") == "response" and m.get("request_seq") == sequence]
    if len(responses) != 1:
        raise AssertionError(f"Expected one DAP response for {command}")
    response = responses[0]
    if response.get("command") != command or response.get("success") is not True:
        raise AssertionError(f"Unsuccessful DAP response: {response}")
    return response


def exercise_dap(executable, directory):
    # Disconnect without launching or attaching to any program.
    payload = b"".join((
        dap_request(1, "initialize", {
            "clientID": "cx-installed-test",
            "adapterID": "cxdap",
            "pathFormat": "path",
            "linesStartAt1": True,
            "columnsStartAt1": True,
        }),
        dap_request(2, "disconnect", {"terminateDebuggee": False}),
    ))
    messages = read_messages(run_tool(executable, ["--stdio", "--root", str(directory)], directory, payload))
    if any(m.get("type") not in {"response", "event", "request"} for m in messages):
        raise AssertionError("Invalid DAP message type")
    dap_response(messages, 1, "initialize")
    dap_response(messages, 2, "disconnect")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("cxlsp", "cxtsp", "cxdap", "cxdbg"):
        parser.add_argument(f"--{name}", required=True, type=Path, help=f"Installed {name} executable")
    parser.add_argument("--directory", type=Path, help="Existing empty local test directory")
    args = parser.parse_args()
    owned_directory = tempfile.TemporaryDirectory(prefix="cx-editor-tools-") if args.directory is None else None
    directory = args.directory.resolve() if args.directory else Path(owned_directory.name).resolve()
    if not directory.is_dir() or any(directory.iterdir()):
        parser.error("--directory must be an existing empty directory")
    tools = {name: getattr(args, name).resolve() for name in ("cxlsp", "cxtsp", "cxdap", "cxdbg")}
    try:
        for name, executable in tools.items():
            version = run_tool(executable, ["--version"], directory).decode("utf-8")
            if name.upper() not in version.upper():
                raise AssertionError(f"Unexpected {name} version output: {version}")
        exercise_lsp(tools["cxlsp"], directory)
        exercise_tsp(tools["cxtsp"], directory)
        exercise_dap(tools["cxdap"], directory)
        help_text = run_tool(tools["cxdbg"], ["--help"], directory).decode("utf-8")
        if "CXDBG" not in help_text.upper():
            raise AssertionError("Unexpected CXDBG help output")
    except (AssertionError, OSError, ValueError) as error:
        print(f"Editor tools integration test failed: {error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
