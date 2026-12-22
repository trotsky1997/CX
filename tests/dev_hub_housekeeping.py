#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Tiny fixed-main-CLI fixtures; no real GC, agent, source or SDK cleanup."""
import concurrent.futures
import hashlib
import importlib.util
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import threading
import time
import unittest
from unittest import mock

ROOT = Path(__file__).resolve().parents[1]
SCRIPT = ROOT / "tools/dev_hub_housekeeping.py"
SPEC = importlib.util.spec_from_file_location("housekeeping", SCRIPT)
MOD = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(MOD)
FIXTURE = r'''
import json,pathlib,sys,time,os
state=pathlib.Path(sys.argv[2]); tail=sys.argv[4:]; action=tail[0]
mode=(state/'mode').read_text()if(state/'mode').exists()else'ok'
calls=state/'fake-calls';calls.mkdir(exist_ok=True)
(calls/(action+'-'+str(os.getpid())+'-'+str(time.time_ns())+'.json')).write_text(json.dumps(sys.argv[1:]))
if action=='plan':
 if mode=='slow':
  (state/'plan-started').write_text('started');time.sleep(.8)
 if mode=='bad':sys.stdout.write('not JSON');sys.exit(0)
 if mode=='nonzero':print(json.dumps({'ok':False,'error':{'code':'fixture'}}));sys.exit(3)
 if mode=='busy':print(json.dumps({'ok':False,'error':{'message':'lock_busy'}}));sys.exit(1)
 planned_state=state.parent if mode=='foreign'else state
 raw=('{\n  "format" : "cx.dev-hub.gc-plan/1", "state_dir":'+json.dumps(str(planned_state.resolve()))+',\n "plan_id":"'+'b'*64+'", "note":"原字节", "candidates": []\n}').encode('utf-8')
 (state/'expected-plan.bin').write_bytes(raw)
 sys.stdout.buffer.write(b'{"format":"cx.dev-hub/1","ok":true,"gc":'+raw+b'}\n')
elif action=='apply':
 raw=pathlib.Path(tail[1]).read_bytes();plan=json.loads(raw)
 assert 'gc'not in plan and raw==(state/'expected-plan.bin').read_bytes()
 partial=mode=='partial'
 print(json.dumps({'format':'cx.dev-hub/1','ok':True,'gc':{'format':'cx.dev-hub.gc-apply/1','plan_id':plan['plan_id'],'ok':not partial,'residual':[{'path':'fixture-residual'}]if partial else[],'totals':{'deleted_bytes':5 if partial else 12}}}))
'''


def native_reader(path):
    """A real Windows read handle which deliberately omits FILE_SHARE_DELETE."""
    import ctypes
    from ctypes import wintypes
    kernel = ctypes.WinDLL("kernel32", use_last_error=True)
    kernel.CreateFileW.argtypes = [wintypes.LPCWSTR, wintypes.DWORD, wintypes.DWORD,
                                  wintypes.LPVOID, wintypes.DWORD, wintypes.DWORD, wintypes.HANDLE]
    kernel.CreateFileW.restype = wintypes.HANDLE
    kernel.CloseHandle.argtypes = [wintypes.HANDLE]
    kernel.CloseHandle.restype = wintypes.BOOL
    handle = kernel.CreateFileW(str(path), 0x80000000, 0x1 | 0x2, None, 3, 0x80, None)
    if handle == ctypes.c_void_p(-1).value:
        raise ctypes.WinError(ctypes.get_last_error())
    return kernel, handle


def metadata(path):
    """The fixture reader may briefly race a native Windows replacement too."""
    deadline = time.monotonic() + .3
    while True:
        try:
            return json.loads(path.read_bytes())
        except PermissionError:
            if sys.platform != "win32" or time.monotonic() >= deadline:
                raise
            time.sleep(.01)


class HousekeepingTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory(prefix="cx housekeeping ")
        self.root = Path(self.temp.name)
        self.state = self.root / "state"
        self.state.mkdir()
        self.hub = self.root / "dev_hub.py"
        self.hub.write_text(FIXTURE, encoding="utf-8")
        self.started = False

    def tearDown(self):
        self.cli("stop")
        deadline = time.monotonic() + (3 if self.started else 0)
        while time.monotonic() < deadline:
            beat = self.state / "housekeeping/heartbeat.json"
            if not beat.exists() or metadata(beat).get("phase") == "stopped":
                break
            time.sleep(.05)
        self.temp.cleanup()

    def cli(self, *args):
        started = time.monotonic()
        p = subprocess.run([sys.executable, "-I", str(SCRIPT), "--state-dir", str(self.state), *args],
                           capture_output=True, text=True, timeout=5)
        return p.returncode, json.loads(p.stdout), time.monotonic() - started

    def configure(self, auto=False, interval=300):
        code, value, _ = self.cli("configure", "--hub-cli", str(self.hub), "--interval-seconds", str(interval),
                                  "--auto-apply" if auto else "--no-auto-apply")
        self.assertEqual(code, 0, value)

    def cycle(self):
        code, value, _ = self.cli("cycle")
        self.assertEqual(code, 0, value)
        return value["cycle"]

    def test_auto_cycle_preserves_exact_unwrapped_plan(self):
        self.configure(True)
        value = self.cycle()
        self.assertEqual(value["status"], "applied")
        self.assertEqual(value["reclaimed_bytes"], 12)
        raw = Path(value["plan_path"]).read_bytes()
        self.assertEqual(raw, (self.state / "expected-plan.bin").read_bytes())
        self.assertNotIn("gc", json.loads(raw))
        self.assertEqual(hashlib.sha256(raw).hexdigest(), value["plan_sha256"])
        receipt = Path(value["work_dir"]) / "receipt.json"
        before = receipt.read_bytes()
        self.cycle()
        self.assertEqual(before, receipt.read_bytes())

    def test_disabled_is_plan_only_and_defaults(self):
        self.configure()
        value = self.cycle()
        self.assertEqual(value["status"], "planned")
        self.assertFalse(list((self.state / "fake-calls").glob("apply-*")))
        code, summary, _ = self.cli("status")
        self.assertEqual(code, 0)
        self.assertEqual(summary["policy"]["interval_seconds"], 300)
        self.assertEqual(summary["policy"]["retention_seconds"], 86400)
        self.assertFalse(summary["policy"]["auto_apply"])
        self.assertTrue(summary["latest_plan_path"])

    def test_bad_json_nonzero_and_busy_never_apply(self):
        self.configure(True)
        for mode, expected in [("bad", "failed"), ("nonzero", "failed"), ("busy", "skipped")]:
            (self.state / "mode").write_text(mode)
            value = self.cycle()
            self.assertEqual(value["status"], expected)
            self.assertFalse(list((self.state / "fake-calls").glob("apply-*")))
            self.assertTrue((Path(value["work_dir"]) / "plan.command.json").is_file())
            self.assertGreater(value["next_run"], value["finished_at"])

    def test_partial_result_retains_residual_and_exact_reclaimed_bytes(self):
        self.configure(True)
        (self.state / "mode").write_text("partial")
        value = self.cycle()
        self.assertEqual(value["status"], "partial")
        self.assertEqual(value["reclaimed_bytes"], 5)
        self.assertEqual(value["residual"], [{"path": "fixture-residual"}])

    def test_foreign_state_plan_is_never_applied(self):
        self.configure(True)
        (self.state / "mode").write_text("foreign")
        value = self.cycle()
        self.assertEqual(value["status"], "failed")
        self.assertEqual(value["reason"], "invalid_or_foreign_gc_plan")
        self.assertFalse(list((self.state / "fake-calls").glob("apply-*")))

    def test_double_start_status_stop_nonblocking_and_no_duplicate_cycle(self):
        self.configure(True, interval=30)
        self.started = True
        (self.state / "mode").write_text("slow")
        with concurrent.futures.ThreadPoolExecutor(max_workers=2) as pool:
            starts = list(pool.map(lambda _: self.cli("start"), range(2)))
        self.assertTrue(all(code == 0 and seconds < 1 for code, _, seconds in starts), starts)
        deadline = time.monotonic() + 3
        while not (self.state / "plan-started").exists() and time.monotonic() < deadline:
            time.sleep(.03)
        self.assertTrue((self.state / "plan-started").exists())
        code, _, elapsed = self.cli("status")
        self.assertEqual(code, 0)
        self.assertLess(elapsed, .8)
        code, stopped, elapsed = self.cli("stop")
        self.assertEqual(code, 0)
        self.assertLess(elapsed, .8)
        self.assertTrue(stopped["after_current_cycle"])
        deadline = time.monotonic() + 4
        while time.monotonic() < deadline:
            beat = self.state / "housekeeping/heartbeat.json"
            if beat.exists() and metadata(beat).get("phase") == "stopped": break
            time.sleep(.04)
        self.assertEqual(metadata(beat)["phase"], "stopped")
        self.assertEqual(len(list((self.state / "fake-calls").glob("plan-*"))), 1)
        self.assertEqual(len(list((self.state / "fake-calls").glob("apply-*"))), 1)

    def test_policy_rejects_nonfinite_zero_and_foreign_fields(self):
        for value in ("nan", "inf", "0", "-1"):
            self.assertNotEqual(self.cli("configure", "--hub-cli", str(self.hub),
                                         "--interval-seconds", value)[0], 0)
        with self.assertRaises(ValueError): MOD.validate({"arbitrary_command": "no"})

    @unittest.skipUnless(sys.platform == "win32", "native Windows sharing control")
    def test_windows_reader_release_keeps_worker_alive_and_cooperative(self):
        self.configure(False, interval=30)
        state, home = MOD.root(self.state)
        heartbeat = home / "heartbeat.json"
        errors = []
        def work():
            try:
                MOD.worker(state, home)
            except BaseException as error:
                errors.append(error)
        worker = threading.Thread(target=work, daemon=True)
        worker.start()
        self.started = True
        deadline = time.monotonic() + 3
        while not heartbeat.exists() and time.monotonic() < deadline:
            time.sleep(.02)
        self.assertTrue(heartbeat.exists())
        kernel, handle = native_reader(heartbeat)
        before = heartbeat.read_bytes()
        old_at = json.loads(before)["at"]
        denied = threading.Event()
        actual_errors = []
        original = MOD.os.replace
        def observe(source, target):
            try:
                return original(source, target)
            except OSError as error:
                if Path(target) == heartbeat:
                    actual_errors.append(getattr(error, "winerror", None))
                    denied.set()
                raise
        try:
            # Observe native failures, never synthesize them. The real read
            # handle forces this worker's normal heartbeat replacement to fail.
            with mock.patch.object(MOD.os, "replace", side_effect=observe):
                self.assertTrue(denied.wait(2), "worker must encounter the real sharing conflict")
                time.sleep(.1)
                self.assertEqual(heartbeat.read_bytes(), before)
                kernel.CloseHandle(handle)
                handle = None
                deadline = time.monotonic() + 2
                while metadata(heartbeat)["at"] <= old_at and time.monotonic() < deadline:
                    time.sleep(.02)
                self.assertGreater(metadata(heartbeat)["at"], old_at)
                self.assertTrue(worker.is_alive())
                self.assertFalse(errors)
                self.assertTrue(actual_errors)
                self.assertTrue(all(code in {5, 32, 33} for code in actual_errors))
                MOD.write(home / "stop.json", {"at": time.time()})
                worker.join(timeout=3)
            self.assertFalse(worker.is_alive())
            self.assertFalse(errors)
            self.assertEqual(metadata(heartbeat)["phase"], "stopped")
        finally:
            if handle is not None:
                kernel.CloseHandle(handle)
            MOD.write(home / "stop.json", {"at": time.time()})
            worker.join(timeout=3)

    @unittest.skipUnless(sys.platform == "win32", "native Windows sharing control")
    def test_windows_persistent_reader_is_bounded_and_preserves_target(self):
        target = self.state / "metadata.json"
        MOD.write(target, {"generation": 1})
        before = target.read_bytes()
        kernel, handle = native_reader(target)
        try:
            started = time.monotonic()
            with self.assertRaises(OSError) as error:
                MOD.write(target, {"generation": 2})
            elapsed = time.monotonic() - started
            self.assertIn(error.exception.winerror, {5, 32, 33})
            self.assertGreaterEqual(elapsed, .35)
            self.assertLess(elapsed, .9)
            self.assertEqual(target.read_bytes(), before)
            self.assertEqual(len(list(self.state.glob("metadata.json.*.tmp"))), 1)
        finally:
            kernel.CloseHandle(handle)


if __name__ == "__main__":
    unittest.main(verbosity=2)
