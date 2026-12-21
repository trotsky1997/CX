# SPDX-License-Identifier: Apache-2.0
"""CX_LEAN=/path/to/lean CX_CXC=/path/to/cxc python tests/formal_search.py"""
import argparse
import os
from pathlib import Path
import subprocess
import sys
from tempfile import TemporaryDirectory
import time
import unittest
from unittest.mock import patch

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "support/formal"))
import project
import runner
import search


class FormalCase(unittest.TestCase):
    def setUp(self):
        folder = TemporaryDirectory(prefix="CX 反例 ")
        self.addCleanup(folder.cleanup)
        self.root = Path(folder.name).resolve()


class RunnerTests(FormalCase):
    def test_capture_and_limits(self):
        def invoke(src, **kw):
            return runner.run([sys.executable, "-c", src], self.root, **kw)
        read = invoke("import os; os.write(1, b'abc'); os.write(2, bytes([255]))",
                      output_limit=4)
        self.assertEqual((read.returncode, read.stdout, read.stderr), (0, "abc", "�"))
        with self.assertRaises(runner.OutputLimitError):
            invoke("import os; os.write(1, b'abc'); os.write(2, b'ab')", output_limit=4)
        with self.assertRaises(runner.OutputLimitError):
            invoke("while True: print('x'*65536)", output_limit=1024)
        with self.assertRaises(runner.OutputLimitError):
            with runner.budget(5, output_limit=3), runner.budget(10, output_limit=400):
                invoke("print(123)", output_limit=1000)
        with self.assertRaises(subprocess.TimeoutExpired):
            with runner.budget(0.1):
                invoke("import time; time.sleep(5)", timeout=60)
        if sys.platform == "linux":
            with runner.budget(30, memory_mb=128):
                result = invoke("import resource as r; print(r.getrlimit(r.RLIMIT_CPU)[0], "
                                "r.getrlimit(r.RLIMIT_AS)[0])", cpu_seconds=2)
                self.assertEqual(result.stdout.strip(), f"2 {128 << 20}")

    def test_process_tree(self):
        # The grandchild would leave a marker if cancellation killed only its parent.
        grandchild = "import time; time.sleep(1.4); open('leaked', 'w').close()"
        script = ("import subprocess,sys,time; "
                  f"subprocess.Popen([sys.executable,'-c',{grandchild!r}]); "
                  "print('spawned', flush=True); time.sleep(20)")
        with self.assertRaises(subprocess.TimeoutExpired) as ctx:
            runner.run([sys.executable, "-c", script], self.root, timeout=1)
        self.assertIn("spawned", ctx.exception.stdout)
        time.sleep(1.5)
        self.assertFalse((self.root / "leaked").exists())

    def test_untrusted_or_fail_closed(self):
        cwd = self.root / "work"
        cwd.mkdir()
        baseline = self.root / "baseline"
        baseline.write_text("frozen")
        private = self.root / "private"
        private.write_text("not shared")
        # Read-only imports must remain visible, credentials and siblings must not.
        if sys.platform == "linux":
            command = ["/bin/sh", "-c",
                       'test -z "$CX_SECRET" && test ! -e "$1" && test -r "$2" && '
                       'test ! -w "$2" && touch ran', "sh", private, baseline]
        else:
            command = [sys.executable, "-c", "open('ran','w').close()"]
        try:
            result = runner.run(command, cwd, untrusted=True, readonly=(baseline,),
                                env={"CX_SECRET": "should never reach the child"})
        except runner.IsolationError:
            self.assertFalse((cwd / "ran").exists())
        else:
            self.assertEqual(sys.platform, "linux")
            self.assertEqual(result.returncode, 0, result)
            self.assertTrue((cwd / "ran").is_file())
        self.assertEqual(baseline.read_text(), "frozen")

    def test_no_retry_without_sandbox(self):
        with patch.object(runner.shutil, "which", return_value=None):
            with self.assertRaises(runner.IsolationError):
                runner.run([sys.executable, "-c", "open('ran','w').close()"],
                           self.root, untrusted=True)
        self.assertFalse((self.root / "ran").exists())


class SearchTests(FormalCase):
    @classmethod
    def setUpClass(cls):
        cls.tools = {"lean": Path(os.environ["CX_LEAN"]).resolve(strict=True),
                     "cxc": Path(os.environ["CX_CXC"]).resolve(strict=True)}

    def setUp(self):
        super().setUp()
        self.stage = self.root / "formal"
        self.stage.mkdir()
        for name, text in project.SCAFFOLD.items():
            (self.stage / name).write_text(text.replace("exact Nat.min_le_right _ _", "sorry"),
                                           encoding="utf-8")
        self.row = dict(id="add.bound", statement="Spec.addBound", theorem="Proofs.addBound",
                        _root=self.root)

    def suggest(self, mode="prove", **policy):
        return search.suggest(self.stage, self.row, self.tools, policy, mode)

    def test_repair_and_search_without_edits(self):
        baseline = search._snapshot(self.stage)
        for mode in ("prove", "search"):
            with self.subTest(mode=mode):
                result = self.suggest(mode, max_attempts=1)
                self.assertEqual(result["status"], "candidate", result)
                self.assertEqual(result["attempts"], 1)
                self.assertEqual(result["history"][0]["status"], "passed")
                proposal = result["candidate"]
                self.assertEqual(proposal["scope"], "model")
                self.assertEqual(proposal["isolation"], "generated-template")
                self.assertNotIn("sorry", proposal["content"])
                if mode == "search":
                    self.assertIn("have candidate", proposal["content"])
                self.assertEqual(search._snapshot(self.stage), baseline)

    def test_budget_is_not_evidence(self):
        self.assertEqual(self.suggest(timeout_seconds=0.001)["status"], "timeout")
        self.assertEqual(self.suggest(output_bytes=8)["status"], "timeout")
        (self.stage / "Spec.lean").write_text("def Spec.addBound : Prop := False\n")
        result = self.suggest(max_attempts=1)
        self.assertFalse(result["ok"], result)
        self.assertEqual(result["status"], "unknown", result)
        self.assertEqual(result["attempts"], 1)

    def test_frozen_inputs(self):
        baseline = search._snapshot(self.stage)
        for file in ("Spec.lean", "obligations.toml", "Proofs.lean"):
            def mutate(stage, *args, **kwargs):
                (stage / file).unlink()
                return {"status": "passed", "axioms": []}
            with self.subTest(file=file), patch.object(search.kernel, "check", side_effect=mutate):
                result = self.suggest()
                self.assertFalse(result["ok"])
                self.assertIn(result["status"], ("stale", "unsupported"))
                self.assertEqual(search._snapshot(self.stage), baseline)

    def test_supplied_candidates_never_use_trusted_fallback(self):
        supplied = project.SCAFFOLD["Proofs.lean"]
        for policy in (dict(candidate_text=supplied), dict(untrusted=True)):
            with patch.object(search.kernel, "check", side_effect=runner.IsolationError("unavailable")) as check:
                result = self.suggest(**policy)
                self.assertEqual(check.call_count, 1)
                self.assertIs(check.call_args.kwargs["untrusted"], True)
                self.assertEqual(result["status"], "blocked")
        for bad in ("", supplied.replace("import Spec", "import Unsafe"),
                    supplied.replace("Spec.addBound", "True"), supplied + "axiom bad : False\n",
                    supplied.replace("end Proofs", "  theorem extra : True := by trivial\nend Proofs")):
            with self.subTest(bad=bad), patch.object(search.kernel, "check") as check:
                self.assertFalse(self.suggest(candidate_text=bad)["ok"])
                check.assert_not_called()

    def test_replay_index(self):
        self.row["binding"] = {"source": "index.cpp", "symbol": "lookup(int)", "spec": "index"}
        source = self.root / "index.cpp"
        code = "int lookup(int i){ int a[199]{}; if (0<=i && i<100) return a[2*i+1]; return 0; }"
        source.write_text(code)
        result = self.suggest("counterexample")
        self.assertTrue(result["ok"], result)
        record = result["counterexample"]
        self.assertEqual(record["inputs"], {"i": 99})
        self.assertEqual(record["kind"], "bounds")
        self.assertEqual(record["assumptions"]["i"]["exclusiveMaximum"], 100)
        self.assertEqual(record["cpp"]["compared"], 0)
        self.assertTrue(search.replay(self.stage, self.row, self.tools, {}, record)["replayed"])
        for change in ({"inputs": {"i": 100}}, {"actual": 197}, {"replay": ["other"]}):
            altered = {**record, **change}
            report = search.replay(self.stage, self.row, self.tools, {}, altered)
            self.assertEqual(report["status"], "stale", report)
        source.write_text(code.replace("199", "200"))
        report = search.replay(self.stage, self.row, self.tools, {}, record)
        self.assertFalse(report["ok"], report)
        self.assertEqual(report["status"], "unknown")

    def test_differential_and_domain(self):
        self.row["binding"] = {"source": "add.cpp", "symbol": "sum(unsigned char, unsigned char)",
                               "spec": "sat_add_u8"}
        source = self.root / "add.cpp"
        code = "unsigned char sum(unsigned char a, unsigned char b){return a;}"
        source.write_text(code)
        result = self.suggest("counterexample")
        self.assertTrue(result["ok"], result)
        record = result["counterexample"]
        self.assertEqual(record["inputs"], {"a": 0, "b": 1})
        self.assertEqual((record["kind"], record["expected"], record["actual"]), ("spec", 1, 0))
        self.assertEqual(record["cpp"]["compared"], 65536)
        self.assertEqual(record["cpp"]["status"], "passed")
        report = search.replay(self.stage, self.row, self.tools, {}, record)
        self.assertTrue(report["ok"], report)
        source.write_text(code.replace("return a;", "return a / b;"))
        report = self.suggest("counterexample")
        self.assertTrue(report["ok"], report)
        self.assertEqual(report["counterexample"]["kind"], "domain")
        self.assertEqual(report["counterexample"]["cpp"]["compared"], 0)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(add_help=False)
    parser.add_argument("--lean")
    parser.add_argument("--cxc")
    args, rest = parser.parse_known_args()
    if args.lean:
        os.environ["CX_LEAN"] = args.lean
    if args.cxc:
        os.environ["CX_CXC"] = args.cxc
    unittest.main(argv=[sys.argv[0], *rest])
