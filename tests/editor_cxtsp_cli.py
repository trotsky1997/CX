"""Source-only CLI scenarios for native CXTSP; not executed during authoring."""
import argparse
import json
import subprocess
import tempfile


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--cx", required=True)
    parser.add_argument("--cxtsp")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix="cx-cxtsp-") as root:
        commands = [[args.cx, "ide", "tsp", "capabilities", "--root", root]]
        if args.cxtsp:
            commands.append([args.cxtsp, "--capabilities", "--root", root])
        for command in commands:
            result = subprocess.run(command, capture_output=True, text=True, check=True)
            capability = json.loads(result.stdout)["experimental"]["cx"]
            assert capability["provider"] == "cxtsp"
            assert capability["languages"] == ["cpp", "cpp2"]
            assert capability["typeRepresentation"] == "cx.native-type/1"
        executable = [args.cxtsp] if args.cxtsp else [args.cx, "ide", "tsp"]
        messages = [
            {"jsonrpc": "2.0", "id": 1, "method": "initialize", "params": {}},
            {"jsonrpc": "2.0", "id": 2, "method": "typeServer/getSupportedProtocolVersion", "params": {}},
            {"jsonrpc": "2.0", "id": 3, "method": "shutdown"},
            {"jsonrpc": "2.0", "method": "exit"},
        ]
        wire = bytearray()
        for message in messages:
            payload = json.dumps(message).encode("utf-8")
            wire.extend(f"Content-Length: {len(payload)}\r\n\r\n".encode("ascii"))
            wire.extend(payload)
        result = subprocess.run(executable + ["--root", root, "--stdio"], input=wire, capture_output=True, check=True)
        replies = []
        remaining = result.stdout
        while remaining:
            header, remaining = remaining.split(b"\r\n\r\n", 1)
            length = int(header.split(b":", 1)[1].strip())
            replies.append(json.loads(remaining[:length]))
            remaining = remaining[length:]
        assert replies[0]["result"]["serverInfo"]["name"] == "CXTSP"
        assert next(item for item in replies if item.get("id") == 2)["result"] == "0.4.1"


if __name__ == "__main__":
    main()
