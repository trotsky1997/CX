#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Pure model/trace observation guards; synthetic shapes are not actual execution."""
from pathlib import Path
import tempfile
import unittest

from s22_native_workspace_cli import config_work, WORK_FIELDS
from s22_native_workspace_trace import workspace_trace, MEMBERS


class WorkspaceGate(unittest.TestCase):
    def test_exact_model_work_and_actual_manifest_byte_extents(self):
        with tempfile.TemporaryDirectory() as tmp:
            workspace = Path(tmp)
            for member in MEMBERS:
                directory = workspace / member
                directory.mkdir()
                (directory / "cx.toml").write_text("inert pure unit model bytes")
            (workspace / "cx.toml").write_text("inert root model bytes")
            physical = [workspace / "cx.toml", *(workspace / member / "cx.toml" for member in MEMBERS)]
            work = {**dict.fromkeys(WORK_FIELDS, 0), "ancestorProbes": 1,
                    "manifestReads": 4, "manifestFiles": 4, "manifestBytes": sum(f.stat().st_size for f in physical),
                    "manifestNodes": 1, "workspaceAliases": 3, "packageEvaluations": 3,
                    "aliasIdentityChecks": 3, "elapsedNs": 100}
            report = {"format": "cx-config-check/1", "status": "valid", "target": "linux-x64",
                      "packages": [{"alias": member, "name": member, "cpp": 26} for member in MEMBERS],
                      "work": work}
            self.assertEqual(config_work(report, workspace), work)
            for key, bad in (("manifestReads", 5), ("manifestBytes", 0),
                             ("workspaceAliases", 2), ("patternCompiles", 1), ("packageEvaluations", 4)):
                with self.assertRaises(AssertionError):
                    config_work({**report, "work": {**work, key: bad}}, workspace)

    def test_actual_member_trace_distinguishes_unrelated_source_and_stale_target(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            workspace, caller = root / "workspace", root / "caller"
            cxc = root / "sdk/bin/cxc"
            actual = workspace / "chosen-app/main.cpp"
            obj = workspace / ".cx/chosen.o"
            compile_args = [str(cxc), "--backend=native", "--strict", "-c", str(actual), "-o", str(obj)]
            link_args = [str(cxc), "--backend=native", "--linker=cxclinker", str(obj)]
            trace = [{"exe": str(cxc), "argv": compile_args}, {"exe": str(cxc), "argv": link_args}]
            self.assertEqual(workspace_trace(trace, cxc, workspace, caller, ["chosen-app"], 1, [])["compiles"][0]["object"], obj)
            with self.assertRaises(AssertionError):
                workspace_trace(trace, cxc, workspace, caller, ["default-app"], 1, [])
            with self.assertRaises(AssertionError):
                workspace_trace(trace, cxc, workspace, caller, ["chosen-app"], 0, [])
            stale = {"exe": str(workspace / ".cx/older/chosen-app"), "argv": ["chosen-app"]}
            with self.assertRaises(AssertionError):
                workspace_trace(trace + [stale], cxc, workspace, caller, ["chosen-app"], 1, [])
            bad = {"exe": str(cxc), "argv": [a.replace(str(actual), str(caller / "main.cpp")) for a in compile_args]}
            with self.assertRaises(AssertionError):
                workspace_trace([bad], cxc, workspace, caller, ["chosen-app"], 0, [])


if __name__ == "__main__":
    unittest.main()
