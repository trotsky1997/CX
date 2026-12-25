# SPDX-License-Identifier: Apache-2.0
"""Real CXFMT range preview, write and idempotence with Markdown CRLF."""
import argparse
import json
from pathlib import Path
import subprocess

PREFIX = "Keep  prose: café 😀.\r\n\r\n```json\r\n".encode("utf-8")
BODY = b'{"x":1}\r\n'
SUFFIX = b'```\r\n\r\n```cpp\r\nint value=1;\r\n```\r\n\r\n```python\r\nprint( 1 )\r\n```\r\n'
SOURCE = PREFIX + BODY + SUFFIX

def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--cx", type=Path, required=True)
    parser.add_argument("--directory", type=Path, required=True)
    args = parser.parse_args()
    root = args.directory.resolve()
    root.mkdir(parents=True, exist_ok=True)
    (root / "cx.toml").write_text('[package]\nname="fmt-fixture"\nversion="0.1.0"\ncpp=23\n\n[safety]\nmode="legacy"\n\n[native]\nkind="app"\nsources=["main.cpp"]\noutput="fixture"\n')
    (root / "main.cpp").write_text("int main(){return 0;}\n")
    path = root / "README.md"
    path.write_bytes(SOURCE)
    executable = args.cx.resolve()
    def call(label, *flags):
        proc = subprocess.run([str(executable), "fmt", "README.md", *map(str, flags), "--json"],
                              cwd=root, capture_output=True, timeout=30)
        report = json.loads(proc.stdout)
        (root / (label+".json")).write_bytes(proc.stdout)
        return proc.returncode, report
    start, end = len(PREFIX), len(PREFIX)+len(BODY)
    opts = ("--start-byte", start, "--end-byte", end)
    code, preview = call("preview", *opts, "--edits")
    assert code == 0 and preview["written"] == 0 and path.read_bytes() == SOURCE
    row = preview["files"][0]
    assert row["effectiveRange"] == {"startByte": start, "endByte": end}
    edits = row["edits"]
    assert len(edits) == 1 and edits[0]["range"] == {"startByte": start, "endByte": end}
    body_after = edits[0]["newText"].encode("utf-8")
    assert b'"x": 1' in body_after and body_after.endswith(b"\r\n")
    expected = PREFIX + body_after + SUFFIX
    code, written = call("write", *opts, "--write")
    assert code == 0 and written["written"] == 1 and path.read_bytes() == expected
    code, checked = call("selected-check", "--start-byte", start, "--end-byte", start+len(body_after), "--check")
    assert code == 0 and checked["written"] == 0 and not checked["files"][0]["edits"]
    code, whole = call("whole-check", "--check")
    assert code == 1 and whole["written"] == 0 and whole["files"][0]["edits"]
    assert path.read_bytes() == expected
    print("actual Markdown CRLF range:", start, end, "selected idempotent; other fence still pending")

if __name__ == "__main__":
    main()
