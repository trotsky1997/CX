#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""CLI contract tests. Set CX and CX_LEAN_HOME to the installed executable and prefix."""
from concurrent.futures import ThreadPoolExecutor
import json
import os
from pathlib import Path
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
CX = Path(os.getenv("CX", ROOT / "bin" / ("cx.exe" if os.name == "nt" else "cx"))).resolve()
try:
    from jsonschema import Draft202012Validator
except ImportError:
    validators = {}
else:
    validators = {name: Draft202012Validator(json.loads((ROOT / path).read_bytes()))
                  for name, path in (("all", "schema/automation.schema.json"),
                                     ("cx-formal-check/1", "docs/formal/check.schema.json"))}


def snapshot(root):
    return {p.relative_to(root): (p.read_bytes(), p.stat().st_mtime_ns)
            for p in root.rglob("*") if p.is_file()}


class Formal(unittest.TestCase):
    def setUp(self):
        scratch = tempfile.TemporaryDirectory(prefix="formal 本地 ")
        self.addCleanup(scratch.cleanup)
        self.root = Path(scratch.name).resolve()
        self.lean = Path(os.environ["CX_LEAN_HOME"]).resolve(strict=True)
        self.proof = self.root / "formal/Proofs.lean"
        self.manifest = self.root / "formal/obligations.toml"

    def cli(self, *args, fail=False, path=None):
        r = subprocess.run([CX, "formal", *args, "--json"], cwd=path or self.root,
                           env=dict(os.environ, CX_LEAN_HOME=str(self.lean)),
                           timeout=240, capture_output=True, encoding="utf-8")
        self.assertEqual(r.returncode, int(fail), (args, r.stderr, r.stdout[:3000]))
        data = json.loads(r.stdout)
        self.assertEqual(data["exitCode"], r.returncode)
        self.assertIs(data["ok"], not fail)
        for key in ("all", data["format"]):
            if key in validators:
                validators[key].validate(data)
        return data

    def test_concurrent_audit_and_fresh_replay(self):
        self.cli("init", "--dry-run")
        self.assertFalse(list(self.root.iterdir()))
        self.cli("init")
        self.assertFalse(self.cli("init")["packages"][0]["changed"])
        self.cli("restore", "--locked", "--offline")
        self.assertEqual(self.cli("audit", fail=True)["results"][0]["status"], "blocked")
        with ThreadPoolExecutor(2) as pool:
            a, b = list(pool.map(lambda _: self.cli("--offline", "--locked"), range(2)))
        expected = a["results"][0]["proofDigest"]
        self.assertEqual(b["results"][0]["proofDigest"], expected)
        before = snapshot(self.root)
        self.cli("audit")
        self.assertEqual(before, snapshot(self.root))
        warm = self.cli("check", "--out", "baseline.json")
        self.assertGreater(warm["results"][0]["cachedSources"], 0)
        self.assertEqual(warm, json.loads((self.root / "baseline.json").read_bytes()))
        blob = next(p for p in (self.root / ".cx/formal/sources").iterdir() if p.suffix == "")
        raw = blob.read_bytes()
        blob.write_bytes(b"x" * len(raw))
        self.cli("check")
        self.assertEqual(blob.read_bytes(), raw)
        clean = self.cli("check", "--fresh", "--baseline", "baseline.json")["results"][0]
        self.assertEqual((clean["proofDigest"], clean["cachedSources"]), (expected, 0))
        self.proof.write_text(self.proof.read_text(encoding="utf-8") + "\n", encoding="utf-8")
        self.assertEqual(self.cli("audit", fail=True)["results"][0]["status"], "stale")
        self.assertNotEqual(self.cli("check", "--baseline", "baseline.json")["results"][0]["proofDigest"], expected)
        self.manifest.write_text(self.manifest.read_text(encoding="utf-8").replace("jobs = 2", "jobs = 1"),
                                 encoding="utf-8")
        self.cli("check", fail=True)
        self.cli("lock")
        self.assertIn("baseline", self.cli("check", "--baseline", "baseline.json", fail=True)["error"]["message"])

    def test_partial_failure_and_selection(self):
        self.cli("init")
        for args in (("check", "--id", "absent"), ("check", "--id", "add.bound", "--id", "add.bound"),
                     ("lock", "--locked"), ("audit", "--id", "add.bound"), ("check", "--jobs", "0"),
                     ("unknown",), ("check", "--out", "cx.toml"), ("check", "--review-bindings")):
            self.assertEqual(self.cli(*args, fail=True)["format"], "cx-error/1")
        with self.manifest.open("a", encoding="utf-8") as f:
            f.write('\n[[obligation]]\nid = "second"\nstatement = "Spec.addBound"\n'
                    'theorem = "Proofs.addBound"\nminimum = "source"\n')
        self.cli("lock")
        results = self.cli("check", fail=True)["results"]
        self.assertEqual([r["status"] for r in results], ["passed", "blocked"])
        self.assertEqual(self.cli("check", "--id", "add.bound", "--out", "subset.json")["selection"], "subset")
        self.cli("check", "--baseline", "subset.json", fail=True)
        self.assertEqual(self.cli("explain", "second", fail=True)["results"][0]["diagnostics"][0]["code"], "CXF102")
        coverage = self.cli("coverage", fail=True)["coverage"]
        self.assertEqual(coverage["obligations"]["total"], 2)
        self.assertFalse(coverage["entities"]["complete"])

    def test_proposals_do_not_modify_proof(self):
        self.cli("init")
        broken = self.proof.read_text(encoding="utf-8").replace("exact Nat.min_le_right _ _", "sorry")
        self.proof.write_text(broken, encoding="utf-8")
        self.cli("check", fail=True)
        for action in ("prove", "search"):
            proposal = self.cli(action, "--id", "add.bound", "--seed", "123")
            self.assertEqual(proposal["status"], "candidate")
            self.assertNotIn("sorry", proposal["candidate"]["content"])
            self.assertEqual(self.proof.read_text(encoding="utf-8"), broken)
        self.proof.write_text(proposal["candidate"]["content"], encoding="utf-8")
        self.cli("check")

    def test_workspace(self):
        for name in ("alpha", "beta"):
            path = self.root / name
            path.mkdir()
            self.cli("init", path=path)
        (self.root / "cx.toml").write_text('[workspace.members]\na = "alpha"\nb = "beta"\n', encoding="utf-8")
        self.cli("check", fail=True)
        self.cli("lock", "--workspace")
        self.assertEqual(self.cli("check", "-p", "a")["results"][0]["package"], "alpha")
        self.cli("restore", "--workspace", "--offline")
        full = self.cli("check", "--workspace", "--out", "workspace.json")
        self.assertEqual(full["selection"], "workspace")
        self.assertEqual([r["package"] for r in full["results"]], ["alpha", "beta"])
        self.cli("check", "-p", "beta", "--baseline", "workspace.json", fail=True)


if __name__ == "__main__":
    unittest.main()
