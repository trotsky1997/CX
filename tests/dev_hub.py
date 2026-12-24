#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Small real-process hub tests; retained owned fixtures, no agents or builds."""
import concurrent.futures
import hashlib
import importlib.util
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import time
import unittest

TOOL = Path(__file__).resolve().parents[1] / "tools/dev_hub.py"
SPEC = importlib.util.spec_from_file_location("hub_under_test", TOOL)
hub = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(hub)


class HubTests(unittest.TestCase):
    def test_gc_planning_does_not_claim_dispatch_or_mutation_locks(self):
        with hub.Lock(self.state / "dispatch.lock"), hub.Lock(self.state / "run-state.lock"):
            value = hub.gc_command(self.state, "plan", None, 86400)["gc"]
            self.assertEqual(value["format"], "cx.dev-hub.gc-plan/1")
            self.assertEqual(value["candidates"], [])
            path = self.root / "explicit-plan.json"
            path.write_text(json.dumps(value), encoding="utf-8")
            with self.assertRaises(hub.HubError):
                hub.gc_command(self.state, "apply", path, 86400)

    def setUp(self):
        self.root = Path(tempfile.mkdtemp(prefix="cx-hub-test-", dir="C:/" if os.name == "nt" else "/tmp"))
        self.state = self.root / "state"
        (self.state / "projects/cx").mkdir(parents=True)
        (self.state / "projects/cx/retained").write_text("project cache")
        hub.init(self.state, {"global_limit": 2, "providers": {"direct": {"limit": 2}}})
        self.folders = {}

    def tearDown(self):
        # Do not delete logs, evidence or race fixtures. No PID-based killing.
        with hub.transaction(self.state) as conn:
            hub.put_setting(conn, "shutdown", True)

    def task(self, name, *, folder=None, code=None, **extra):
        folder = folder or self.root / name
        folder.mkdir(parents=True, exist_ok=True)
        self.folders[name] = folder
        spec = {"id": name, "provider": "direct", "cwd": str(folder), "worktree": str(folder),
                "argv": [sys.executable, "-I", "-c", code or
                         'from pathlib import Path;Path("result.txt").write_text("result")'],
                "artifacts": ["result.txt"], **extra}
        hub.enqueue(self.state, spec)
        return spec

    def wait(self, name, states=("candidate", "failed", "blocked"), timeout=5):
        end = time.monotonic() + timeout
        while time.monotonic() < end:
            hub.tick(self.state)
            task = next(t for t in hub.status(self.state)["tasks"] if t["id"] == name)
            if task["status"] in states:
                return task
            time.sleep(0.03)
        self.fail("job did not reach requested state: " + name)

    def cli(self, *args, ok=True):
        call = subprocess.run([sys.executable, "-I", str(TOOL), "--state-dir", str(self.state), *args],
                              capture_output=True, text=True, timeout=5)
        data = json.loads(call.stdout)
        self.assertEqual(call.returncode, 0 if ok else 1, call.stderr + call.stdout)
        self.assertEqual(data["ok"], ok)
        return data

    def test_candidate_rehash_and_immutable_receipt(self):
        self.task("one")
        task = self.wait("one")
        self.assertEqual(task["status"], "candidate")  # quiet direct tool is valid.
        folder = self.state / "runs" / task["run_id"]
        receipt = (folder / "receipt.json").read_bytes()
        self.assertEqual(json.loads((folder / ".dev-hub-owner.json").read_bytes())["run_id"], task["run_id"])
        forged = json.loads(receipt)
        forged["artifacts"] = []
        forged["logs"] = []
        hub.atomic(folder / "receipt.json", forged)
        with self.assertRaises(hub.HubError):
            hub.review(self.state, "one", "accept", "must bind the durable whole receipt")
        (folder / "receipt.json").write_bytes(receipt)
        (self.folders["one"] / "result.txt").write_text("changed")
        with self.assertRaises(hub.HubError):
            hub.review(self.state, "one", "accept", "must not accept stale bytes")
        hub.review(self.state, "one", "reject", "artifact changed")
        self.assertEqual((folder / "receipt.json").read_bytes(), receipt)
        self.assertTrue((self.state / "projects/cx/retained").exists())

    def test_accepted_dependency_and_no_implicit_roadmap_gate(self):
        self.task("parent", roadmap_tags=["18.5"])
        self.task("child", dependencies=["parent"], roadmap_tags=["03"])
        self.assertEqual(self.wait("parent")["status"], "candidate")
        self.assertEqual(next(t for t in hub.status(self.state)["tasks"] if t["id"] == "child")["status"], "queued")
        hub.review(self.state, "parent", "accept", "reviewed exact artifact")
        self.assertEqual(self.wait("child")["status"], "candidate")

    def test_priority_cap_and_parent_subdir_claim(self):
        hub.init(self.state, {"global_limit": 2, "providers": {"direct": {"limit": 1}}})
        shared = self.root / "shared"
        shared.mkdir()
        low = self.task("low", priority=1)
        high = self.task("high", folder=shared, priority=10, protected=True,
                         code='import time;from pathlib import Path;time.sleep(.3);Path("result.txt").write_text("ok")')
        sub = shared / "sub"; sub.mkdir()
        hub.enqueue(self.state, dict(high, id="sub", cwd=str(sub), priority=9))
        dispatched = hub.tick(self.state)["dispatched"]
        self.assertEqual(len(dispatched), 1)
        self.assertEqual(next(t for t in hub.status(self.state)["tasks"] if t["id"] == "high")["status"], "starting")
        self.wait("high")
        self.assertEqual(self.wait("low")["status"], "candidate")
        self.assertEqual(next(t for t in hub.status(self.state)["tasks"] if t["id"] == "sub")["status"], "queued")
        hub.review(self.state, "high", "accept", "release exclusive tree")
        self.assertEqual(self.wait("sub")["status"], "candidate")

    def test_failure_and_missing_artifact(self):
        self.task("fail", code='print("failed");raise SystemExit(2)')
        self.task("missing", code='print("no artifact")')
        self.assertEqual(self.wait("fail")["status"], "failed")
        self.assertEqual(self.wait("missing")["status"], "failed")
        with self.assertRaises(hub.HubError):
            hub.review(self.state, "fail", "accept", "not a candidate")

    def test_concurrent_ticks_launch_once_and_fast_reads(self):
        folder = self.root / "witness"
        spec = self.task("race", folder=folder, code='import time;from pathlib import Path;f=Path("launches");f.open("a").write("1");time.sleep(.7);Path("result.txt").write_text("ok")')
        with concurrent.futures.ThreadPoolExecutor(max_workers=2) as pool:
            results = list(pool.map(lambda _: self.cli("tick"), range(2)))
        self.assertEqual(sum(len(x["dispatched"]) for x in results), 1)
        start = time.monotonic(); self.cli("status"); elapsed = time.monotonic() - start
        self.assertLess(elapsed, 1.5)
        spec2 = dict(spec, id="queued")
        before = time.monotonic(); hub.enqueue(self.state, spec2)
        self.assertLess(time.monotonic() - before, .5)
        task = self.wait("race")
        self.assertEqual(task["status"], "candidate")
        receipt = self.state / "runs" / task["run_id"] / "receipt.json"
        data = json.loads(receipt.read_bytes())
        self.cli("_runner", task["run_id"], data["nonce"])
        self.assertEqual((folder / "launches").read_text(), "1")

    def test_stop_start_detached_daemon(self):
        self.task("slow", code='import time;from pathlib import Path;time.sleep(.5);Path("result.txt").write_text("ok")')
        before = time.monotonic(); self.cli("start")
        self.assertLess(time.monotonic() - before, 1.5)
        self.wait("slow", states=("running",))
        with hub.Lock(self.state / "run-state.lock"):
            time.sleep(.4)
        self.assertTrue(hub.locked(self.state / "daemon.lock"))
        self.cli("stop")
        self.task("later")
        self.assertEqual(self.wait("slow")["status"], "candidate")
        self.assertEqual(next(t for t in hub.status(self.state)["tasks"] if t["id"] == "later")["status"], "queued")
        self.cli("shutdown")
        self.cli("start")
        self.assertEqual(self.wait("later")["status"], "candidate")

    def test_lost_nonce_reservation_blocks_without_retry(self):
        spec = self.task("uncertain")
        ident, nonce = "run-" + "a" * 32, "b" * 32
        folder = self.state / "runs" / ident; folder.mkdir(); (folder / "scratch").mkdir()
        hub.atomic(folder / ".dev-hub-owner.json", {"format": "cx.dev-hub.run-owner/1", "run_id": ident, "nonce": nonce})
        hub.atomic(folder / "receipt.json", {"run_id": ident, "nonce": "c" * 32, "status": "candidate", "artifacts": []})
        with hub.transaction(self.state) as c:
            now = time.time() - 10
            c.execute("INSERT INTO runs VALUES(?,?,?,?,?,?,?,?,?,?)", (ident, "uncertain", "starting", nonce, str(folder), now, now, "[]", 0, None))
            c.execute("INSERT INTO claims VALUES(?,?)", (ident, str(self.folders["uncertain"])))
            c.execute("UPDATE tasks SET status='starting',run_id=? WHERE id='uncertain'", (ident,))
        hub.tick(self.state)
        task = next(t for t in hub.status(self.state)["tasks"] if t["id"] == "uncertain")
        self.assertEqual(task["status"], "blocked")
        self.assertEqual(len(hub.status(self.state)["runs"]), 1)
        self.assertTrue(hub.status(self.state)["runs"][0]["protected"])

    def test_validation_and_json_errors(self):
        spec = self.task("valid")
        for changes in ({"id": "../bad"}, {"id": "self", "dependencies": ["self"]},
                        {"id": "missingdep", "dependencies": ["absent"]},
                        {"id": "escape", "artifacts": ["../outside"]},
                        {"id": "stringargv", "argv": "echo no shell"}):
            with self.assertRaises((hub.HubError, ValueError)):
                hub.enqueue(self.state, dict(spec, **changes))
        with self.assertRaises(hub.HubError):
            hub.enqueue(self.state, dict(spec, priority=99))
        self.cli("status", "--bad-option", ok=False)
        events = self.cli("events", "--after", "0")["events"]
        self.assertTrue(events and all(isinstance(x["id"], int) for x in events))

    def test_agent_completion_protocol(self):
        def event(result):
            return (json.dumps({"event": "init", "conversation_id": "owned-test"}) + "\n" +
                    json.dumps({"event": "result", "result": result})).encode()
        good = {"status": "SUCCESS", "response": "Document the words permission denied."}
        for denied in ("absent", []):
            value = dict(good)
            if denied != "absent":
                value["denied_actions"] = denied
            self.assertEqual(hub.agent_completion("agy-neon", event(value)),
                             {"conversation_id": "owned-test"})
        for denied in ([{"action": "write"}], None, "", {}):
            with self.assertRaises(hub.HubError):
                hub.agent_completion("agy-neon", event(dict(good, denied_actions=denied)))
        for value in (dict(good, response=""), dict(good, status="FAILED")):
            with self.assertRaises(hub.HubError):
                hub.agent_completion("agy-neon", event(value))
        self.assertEqual(hub.agent_completion("direct", b""), {})


if __name__ == "__main__":
    unittest.main(verbosity=2)
