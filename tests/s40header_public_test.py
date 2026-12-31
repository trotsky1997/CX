#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Regression checks for the public surface and a real isolated probe when its capture is available."""

import os
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import s40header_public as p
import s40header_public_check as check
import s40header_public_delta as delta


class Public(unittest.TestCase):
    def test_probe_profile(self):
        root = Path("/w")
        sdk = p.command(root / "cx", root / "sdk", root / "probe", "sdk")
        cx = p.command(root / "cx", root / "sdk", root / "probe", "cx")
        self.assertNotIn("-I", sdk)
        self.assertEqual(
            [cx[i + 1] for i, v in enumerate(cx) if v == "-I"],
            ["/w/cx/support", "/w/cx/examples/core-next/compat", "/w/cx/third_party/include"],
        )
        self.assertEqual(p.source("cx/core.hpp"), b"#include <cx/core.hpp>\nint cx_header_probe() {return 42;}\n")
        with self.assertRaises(ValueError):
            p.select({"a": {"role": "fragment"}}, ["a"])
        with self.assertRaises(ValueError):
            p.select({"a": {"role": "cx-entry"}}, ["a", "a"])

    def test_forbidden_edges(self):
        files = {
            "cx/core.hpp": {"root": "cx", "role": "cx-core"},
            "cx/app.hpp": {"root": "cx", "role": "cx-entry"},
            "bits": {"root": "sdk", "role": "sdk-helper", "component": "impl"},
            "string": {"root": "sdk", "role": "sdk-entry"},
            "vendor": {"root": "cx", "role": "vendor"},
        }
        check.policy(files, "string", "bits")
        for a, b in (
            ("cx/core.hpp", "cx/app.hpp"),
            ("cx/app.hpp", "vendor"),
            ("string", "cx/app.hpp"),
            ("cx/app.hpp", "bits"),
        ):
            with self.subTest(a=a, b=b), self.assertRaises(ValueError):
                check.policy(files, a, b)

    def test_identity_and_search_path(self):
        name = "cstdio"
        files = {
            name: {
                "root": "sdk",
                "role": "sdk-entry",
                "sha256": "a",
                "bytes": 1,
                "path": "sysroot/usr/include/cstdio",
            }
        }
        b = check.Boundary(
            {
                "out": "/run",
                "cx": "/project",
                "sdk": "/sdk",
                "inventory": {"roots": {"base": "sysroot/usr/include"}, "files": files},
            }
        )
        row = {"path": "/sdk/sysroot/usr/include/cstdio", "device": 1, "inode": 2, "sha256": "a", "bytes": 1}

        def bind(r, candidate):
            return b.bind({"inputs": [r], "includeProbes": [{"path": candidate}]}, "/t.cpp", name)

        self.assertEqual(bind(row, row["path"])[row["path"]], name)
        for r in (dict(row, sha256="b"), dict(row, inode=3), dict(row, path="/project/src/cstdio")):
            with self.assertRaises(ValueError):
                bind(r, row["path"])
        with self.assertRaises(ValueError):
            bind(row, "/usr/include/cstdio")

    def test_no_cross_generation_receipt(self):
        files = {n: {"role": "cx-entry", "sha256": "old"} for n in "abc"}
        actions = {n: {"accepted": n != "a", "direct": [], "inputs": [n], "objectSha256": "hash"} for n in files}
        old = {"driverSha256": "a", "captureSha256": "b", "failed": ["a"], "partial": False}
        after = {"driverSha256": "c", "captureSha256": "d", "failed": [], "accepted": True, "complete": False}
        base = old, files, actions
        changed = dict(files, b=dict(files["b"], sha256="new"))
        fresh = {"a": dict(actions["a"], accepted=True)}
        with self.assertRaises(ValueError):
            delta.compare(base, (after, changed, fresh))
        result = delta.compare(base, (after, changed, dict(fresh, b=actions["b"])))
        self.assertEqual(result["notRerun"], ["c"])
        self.assertFalse(result["fullRerun"] or result["reusable"])


@unittest.skipUnless(os.environ.get("CX_S40HEADER_PUBLIC"), "optional full Linux evidence")
class Real(unittest.TestCase):
    def test_header_proof(self):
        root = Path(os.environ["CX_S40HEADER_PUBLIC"]).resolve()
        plan = p.doc((root / "plan.json").read_bytes())
        names = p.select(plan["inventory"]["files"], None)
        self.assertEqual(len(names), 191)
        i = names.index("cx/core.hpp")
        d = root / f"p{i:04d}"
        run = p.doc((d / "run.json").read_bytes())
        payload = {name: check.evidence(d, name, sha) for name, sha in run["sha256"].items()}
        b = check.Boundary(plan)
        remote = b.out / d.name
        initial, _ = check.positive(b, "cx/core.hpp", remote, payload)
        self.assertEqual(len(initial["inputs"]), 23)
        for name, field in (("trace.json", "truncated"), ("deps.json", "cacheable"), ("diag.json", "accepted")):
            data = p.doc(payload[name])
            data[field] = not data[field]
            with self.subTest(name=name), self.assertRaises(ValueError):
                check.positive(b, "cx/core.hpp", remote, dict(payload, **{name: p.encode(data)}))
        with self.assertRaises(ValueError):
            check.positive(b, "cx/net.hpp", remote, payload)
        with self.assertRaises(ValueError):
            check.object_symbol(payload["probe.o"][:64])
        with self.assertRaises(ValueError):
            check.evidence(d, "trace.json", "0" * 64)


if __name__ == "__main__":
    unittest.main()
