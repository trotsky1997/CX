#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Two focused Core reference contexts: bundled offline JSON and selected-source human text."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import subprocess
import tempfile

p = argparse.ArgumentParser(description=__doc__)
p.add_argument("--cx", required=True, type=Path)
p.add_argument("--tmp", required=True, type=Path)
p.add_argument("--core-package", type=Path,
               help="optional versioned cxcore source; otherwise use this checkout's canonical header")
p.add_argument("--out", required=True, type=Path)
a = p.parse_args()
a.tmp.mkdir(parents=True, exist_ok=True)
root = Path(tempfile.mkdtemp(prefix="core-reference-", dir=a.tmp)).resolve()
(root / "src").mkdir()
(root / "cx.toml").write_text('[package]\nname = "doc-client"\nversion = "0.1.0"\ncpp = 23\n'.replace('\\n', '\n'))
(root / "src/main.cpp").write_text("int main() { return 0; }\n")
cx = a.cx.resolve(strict=True)
report = {"format": "cx.core-reference-focused/1", "ok": False, "fixture": str(root),
          "binary": str(cx), "binarySha256": hashlib.sha256(cx.read_bytes()).hexdigest(), "records": []}
env = dict(os.environ, PATH="", CX_CXC=str(root / "absent-cxc"), CX_CXX=str(root / "absent-cxx"),
           CX_SCANNER=str(root / "absent-scanner"), CX_CURL=str(root / "absent-curl"),
           CX_CPPREFERENCE="", ALL_PROXY="http://127.0.0.1:1", NO_PROXY="", NO_COLOR="1")

def call(args):
    cmd = [str(cx), "doc", "reference", *map(str, args), "--offline"]
    proc = subprocess.run(cmd, cwd=root, env=env, capture_output=True, text=True, timeout=30)
    report["records"].append({"argv": cmd, "cwd": str(root), "exit": proc.returncode,
                              "stdout": proc.stdout, "stderr": proc.stderr})
    a.out.parent.mkdir(parents=True, exist_ok=True)
    a.out.write_text(json.dumps(report, indent=2) + "\n")
    assert proc.returncode == 0, proc.stderr + proc.stdout
    return proc.stdout

result = json.loads(call(["cx::TextView::check", "--json"]))
assert result["status"] == "found" and not result["compilerUsed"] and not result["networkUsed"]
assert result["offline"] and not result["ambiguous"]
normal = next(m for m in result["matches"] if "std::string_view input" in m["signature"])
assert normal["evidence"] == "source-text" and normal["extraction"] == "lexical"
core = normal["coreReference"]
assert core["summaryOrigin"] == "maintained-source-catalog" and core["signatureOrigin"] == "lexical-source"
assert core["version"] == "development" and core["availableSince"] == "0.2.0"
source = Path(normal["file"])
assert source.is_file() and hashlib.sha256(source.read_bytes()).hexdigest() == core["headerSha256"]
assert "check" in source.read_text().splitlines()[normal["line"] - 1]
assert normal["documentation"] and normal["sources"][0]["jump"]["kind"] == "file"
selected = (a.core_package / "src/cx/core/result.hpp" if a.core_package else
            Path(__file__).resolve().parents[1] / "support/cx/core/result.hpp")
human = call(["cx::Error::format_into", selected])
assert "format_into" in human and "FormatResult" in human
assert "maintained-source-catalog" in human and "lexical-source" in human
assert "required" in human and selected.name + ":" in human
if a.core_package:
    import tomllib
    declared = tomllib.loads((a.core_package / "cx.toml").read_text())["package"]["version"]
    assert "cxcore " + declared in human
report["ok"] = True
report["contexts"] = ["new project / bundled support / JSON", "selected local header / human output"]
report["toolConstraints"] = {"PATH": "empty", "compilerAndCurlOverrides": "nonexistent paths", "offline": True}
report["inputsUnchanged"] = hashlib.sha256(cx.read_bytes()).hexdigest() == report["binarySha256"]
a.out.write_text(json.dumps(report, indent=2) + "\n")
print(json.dumps({"ok": True, "calls": len(report["records"]), "report": str(a.out)}))
