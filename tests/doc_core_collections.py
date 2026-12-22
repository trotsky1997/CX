#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Three offline lexical Core collection lookups without a compiler."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
p = argparse.ArgumentParser(description=__doc__)
p.add_argument("--cx", type=Path, required=True)
p.add_argument("--tmp", type=Path, required=True)
p.add_argument("--out", type=Path, required=True)
a = p.parse_args()
a.tmp.mkdir(parents=True, exist_ok=True)
project = Path(tempfile.mkdtemp(prefix="collection-docs-", dir=a.tmp)).resolve()
(project / "cx.toml").write_text('[package]\nname="collection-docs"\nversion="0.1.0"\ncpp=23\n')
cx = a.cx.resolve(strict=True)
sha = lambda file: hashlib.sha256(file.read_bytes()).hexdigest()
pin = sha(cx)
env = {k: v for k, v in os.environ.items() if not k.startswith("CX_")}
env.update(PATH="", CX_CXC=str(project / "absent-cxc"), CX_CXX=str(project / "absent-cxx"),
           CX_SCANNER=str(project / "absent-scanner"), CX_CURL=str(project / "absent-curl"),
           CX_CPPREFERENCE="", ALL_PROXY="http://127.0.0.1:1", NO_PROXY="", NO_COLOR="1")
report = {"format": "cx.collections-reference-focused/1", "ok": False, "project": str(project),
          "binary": str(cx), "binarySha256": pin, "calls": []}
for symbol, headers in [("cx::StaticVec", {"static_vec.hpp"}),
                        ("cx::Ring::try_front", {"ring.hpp"}),
                        ("cx::error_code", {"static_vec.hpp", "ring.hpp"})]:
    argv = [str(cx), "doc", "reference", symbol, "--offline", "--json"]
    result = subprocess.run(argv, cwd=project, env=env, capture_output=True, text=True, timeout=30)
    report["calls"].append({"argv": argv, "cwd": str(project), "exit": result.returncode,
                            "stdout": result.stdout, "stderr": result.stderr})
    a.out.parent.mkdir(parents=True, exist_ok=True)
    a.out.write_text(json.dumps(report, indent=2) + "\n")
    assert result.returncode == 0, result.stdout + result.stderr
    doc = json.loads(result.stdout)
    assert doc["status"] == "found" and not doc["compilerUsed"] and not doc["networkUsed"]
    assert doc["offline"] and not doc["ambiguous"]
    matches = [m for m in doc["matches"] if m["qualified"] == symbol]
    assert matches and {Path(m["file"]).name for m in matches} == headers
    for item in matches:
        core = item["coreReference"]
        assert core["availableSince"] == "0.5.0" and core["summary"]
        assert core["summaryOrigin"] == "maintained-source-catalog"
        assert core["signatureOrigin"] == "lexical-source"
        assert item["evidence"] == "source-text" and item["extraction"] == "lexical"
        source = Path(item["file"])
        assert sha(source) == core["headerSha256"] == sha(ROOT / "support/cx/core" / source.name)
        assert symbol.split("::")[-1] in source.read_text().splitlines()[item["line"] - 1]
        assert item["signature"] and item["sources"][0]["jump"]["kind"] == "file"
    if symbol == "cx::StaticVec":
        assert all(m["kind"] == "ClassTemplate" for m in matches)
    if symbol == "cx::error_code":
        assert len(matches) == 2 and doc["overloads"]
        assert any("StaticVecError" in m["signature"] for m in matches)
        assert any("RingError" in m["signature"] for m in matches)
report.update(ok=True, inputsUnchanged=sha(cx) == pin,
              scope="Three JSON queries in a new empty project. Written signatures/real source lines and exact header hashes; no AST or C++ overload-resolution claim; no package or compiler rebuild.")
a.out.write_text(json.dumps(report, indent=2) + "\n")
print(json.dumps({"ok": True, "calls": len(report["calls"]), "report": str(a.out)}))
