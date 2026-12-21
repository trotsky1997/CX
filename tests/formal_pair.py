#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""End-to-end cx formal transform checks with CX, CX_CXC and CX_LEAN_HOME."""
import hashlib
import json
import os
from pathlib import Path
import subprocess
import tempfile


MANIFEST = """version = 1
[policy]
min_speedup_percent = 100

[[obligation]]
id = "scale"
statement = "Spec.scale"
theorem = "Proofs.scale"
minimum = "transform"
[obligation.binding]
target = "math"
source = "scale.cpp"
symbol = "scale(unsigned char)"
candidate = "candidate.cpp"
"""
SPEC = """def Spec.scale : Prop :=
  ∀ a : Nat, a < 256 → (a * 2 ≤ 2147483647) ∧ ((a * 2) % 256 < 256)
"""
PROOFS = """import Spec
theorem Proofs.scale : Spec.scale := by
  unfold Spec.scale
  omega
"""
ORIGINAL = "unsigned char scale(unsigned char x) { return static_cast<unsigned char>(x * 2); }\n"


def test(root):
    cx = Path(os.environ["CX"]).resolve(strict=True)
    cxc = Path(os.environ["CX_CXC"]).resolve(strict=True)
    env = dict(os.environ, CX_LEAN_HOME=str(Path(os.environ["CX_LEAN_HOME"]).resolve(strict=True)))

    def cli(action, *args, fail=False):
        command = [cx, "formal", action, *args, "--json", "--offline", "--cxc", cxc]
        p = subprocess.run(command, cwd=root, env=env, capture_output=True, encoding="utf-8", timeout=180)
        assert p.returncode == int(fail), (action, p.stdout[:4000], p.stderr[:1000])
        result = json.loads(p.stdout)
        assert result["exitCode"] == p.returncode and result["ok"] is not fail, result
        assert result["format"] == f"cx-formal-{action}/1", result
        return result

    (root / "cx.toml").write_text('[package]\nname = "math"\n', encoding="utf-8")
    cli("init")
    for filename, text in (("obligations.toml", MANIFEST), ("Spec.lean", SPEC), ("Proofs.lean", PROOFS)):
        (root / "formal" / filename).write_text(text, encoding="utf-8")
    source, candidate = root / "scale.cpp", root / "candidate.cpp"
    source.write_text(ORIGINAL, encoding="utf-8")
    candidate.write_text(ORIGINAL.replace("x * 2", "x + x"), encoding="utf-8")
    pinned = candidate.read_bytes()
    cli("lock", "--review-bindings")
    review = json.loads((root / "formal/bindings.lock").read_bytes())["records"]["scale"]
    assert review["candidateSha256"] == hashlib.sha256(pinned).hexdigest()

    item, = cli("check", "--locked")["results"]
    assert item["status"] == "passed" and item["achieved"] == "transform", item
    pair = cli("equivalence", "--id", "scale", "--locked")
    assert pair["achieved"] == "transform" and "performance" not in pair, pair
    assert pair["bindingDigest"] == item["transform"]["bindingDigest"]
    timed = cli("optimize", "--id", "scale", "--candidate", candidate.name, "--locked")
    assert timed["bindingDigest"] == pair["bindingDigest"]
    assert timed["decision"] == "original" and len(timed["performance"]["samplesNs"]) == 8
    assert source.read_text(encoding="utf-8") == ORIGINAL and candidate.read_bytes() == pinned

    candidate.write_text(ORIGINAL, encoding="utf-8")
    refused = cli("optimize", "--id", "scale", fail=True)
    assert refused["status"] == "stale" and refused["decision"] == "original" and "performance" not in refused
    stale, = cli("check", "--locked", fail=True)["results"]
    assert stale["status"] == "stale" and stale["achieved"] != "transform", stale


if __name__ == "__main__":
    with tempfile.TemporaryDirectory(prefix="CX 替换 ") as tmp:
        test(Path(tmp).resolve())
    print("Formal CLI checked reviewed equivalence, optimization fallback and invalidation")
