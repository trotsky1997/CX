#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Loopback HTTP/API tests with an injected backend; no agents or builds."""
import concurrent.futures
import http.client
import importlib.util
import json
from pathlib import Path
import sys
import tempfile
import threading
import time
import unittest

ROOT = Path(__file__).resolve().parents[1]
SPEC = importlib.util.spec_from_file_location("cx_dev_hub_web", ROOT / "tools/dev_hub_web.py")
WEB = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(WEB)
TOKEN = "a" * 64


class FakeBackend:
    def __init__(self):
        self.calls = []

    def __call__(self, operation, payload):
        self.calls.append((operation, payload))
        if operation == "status":
            return {"tasks": [{"id": "<img src=x onerror=alert(1)>", "status": "candidate"}],
                    "token": "do-not-return", "argv": ["private"], "counts": {"candidate": 1}}
        if operation == "events":
            return {"events": [{"seq": payload["after"] + 1}], "cursor": payload["after"] + 1}
        if operation == "projects":
            return {"projects": [{"project": {"id": "cx"}, "source_revision": "abc",
                                  "roadmap": {"checked": 75, "total": 117}}]}
        if operation == "gc_plan":
            return {"format": "cx.dev-hub/1", "ok": True,
                    "gc": {"entries": [{"path": "owned/run/scratch/temp.bin"}], "nonce": "internal-nonce"}}
        if operation == "gc_apply":
            return {"plan": json.loads(Path(payload["planfile"]).read_bytes()), "applied": True}
        return {"operation": operation, "payload": payload}


class HttpTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.temporary = tempfile.TemporaryDirectory(prefix="cx web tests ")
        cls.backend = FakeBackend()
        cls.server = WEB.HubServer(("127.0.0.1", 0), Path(cls.temporary.name), cls.backend, TOKEN)
        cls.thread = threading.Thread(target=cls.server.serve_forever, daemon=True)
        cls.thread.start()

    @classmethod
    def tearDownClass(cls):
        cls.server.shutdown()
        cls.server.server_close()
        cls.thread.join(timeout=2)
        cls.temporary.cleanup()

    def request(self, method="GET", path="/api/status", data=None, headers=None, raw=None, auth=True):
        connection = http.client.HTTPConnection("127.0.0.1", self.server.server_port, timeout=3)
        selected = {"Authorization": "Bearer " + TOKEN} if auth else {}
        if data is not None:
            selected["Content-Type"] = "application/json"
            raw = json.dumps(data).encode()
        if headers:
            selected.update(headers)
        connection.request(method, path, body=raw, headers=selected)
        response = connection.getresponse()
        status, values, body = response.status, dict(response.getheaders()), response.read()
        connection.close()
        return status, values, body

    def test_root_bootstraps_httponly_cookie_without_embedding_token(self):
        status, headers, body = self.request(path="/", auth=False)
        self.assertEqual(status, 200)
        self.assertNotIn(TOKEN.encode(), body)
        self.assertIn("HttpOnly", headers["Set-Cookie"])
        self.assertIn("SameSite=Strict", headers["Set-Cookie"])
        self.assertIn("frame-ancestors 'none'", headers["Content-Security-Policy"])

    def test_api_requires_auth_including_projects_and_events(self):
        for path in ("/api/status", "/api/events", "/api/projects"):
            self.assertEqual(self.request(path=path, auth=False)[0], 401)

    def test_bad_host_origin_port_and_fetch_site(self):
        for headers in ({"Host": "evil.example"}, {"Host": "127.0.0.1:1"},
                        {"Origin": "http://evil.example"}, {"Origin": "null"},
                        {"Origin": "http://127.0.0.1:1"}, {"Sec-Fetch-Site": "cross-site"}):
            status, response, _ = self.request(headers=headers)
            self.assertEqual(status, 403)
            self.assertNotIn("Access-Control-Allow-Origin", response)

    def test_cookie_write_requires_exact_local_origin(self):
        cookie = self.server.cookie_name + "=" + TOKEN
        self.assertEqual(self.request("POST", "/api/scheduler/start", {},
                                     {"Cookie": cookie}, auth=False)[0], 403)
        self.assertEqual(self.request("POST", "/api/scheduler/start", {},
                                     {"Cookie": cookie, "Origin": self.server.origin}, auth=False)[0], 200)

    def test_top_level_shell_navigation_is_not_cross_site_api_access(self):
        headers = {"Sec-Fetch-Site": "cross-site", "Sec-Fetch-Mode": "navigate",
                   "Sec-Fetch-Dest": "document"}
        self.assertEqual(self.request(path="/", headers=headers, auth=False)[0], 200)
        self.assertEqual(self.request(path="/api/status", headers=headers)[0], 403)
        self.assertEqual(self.request(path="/app.js", headers=headers, auth=False)[0], 403)

    def test_status_redaction_and_literal_xss_value(self):
        status, _, body = self.request()
        value = json.loads(body)["data"]
        self.assertEqual(status, 200)
        self.assertEqual(value["token"], "[redacted]")
        self.assertEqual(value["argv"], "[redacted]")
        self.assertEqual(value["tasks"][0]["id"], "<img src=x onerror=alert(1)>")

    def test_events_cursor_and_project_cache_route(self):
        for after in (0, 7, 19):
            status, _, body = self.request(path="/api/events?after=" + str(after))
            self.assertEqual(status, 200)
            self.assertEqual(json.loads(body)["data"]["cursor"], after + 1)
        status, _, body = self.request(path="/api/projects")
        self.assertEqual(status, 200)
        self.assertEqual(json.loads(body)["data"]["projects"][0]["roadmap"]["checked"], 75)
        for suffix in ("after=-1", "after=abc", "after=1&after=2", "other=2", "after=9999999999999999999"):
            self.assertEqual(self.request(path="/api/events?" + suffix)[0], 400)

    def test_tasks_reviews_and_scheduler_have_fixed_routes(self):
        self.assertEqual(self.request("POST", "/api/tasks", {"id": "one", "argv": ["literal path"]})[0], 200)
        self.assertEqual(self.request("POST", "/api/reviews", {"id": "one", "decision": "accept", "reason": "证据已核对"})[0], 200)
        self.assertEqual(self.request("POST", "/api/scheduler/stop", {})[0], 200)
        self.assertEqual(self.request("POST", "/api/scheduler/start", {"argv": ["anything"]})[0], 400)
        for value in (["accept"], "unknown"):
            self.assertEqual(self.request("POST", "/api/reviews", {"id": "one", "decision": value, "reason": "x"})[0], 400)
        self.assertEqual(self.request("POST", "/api/command", {"argv": ["anything"]})[0], 404)

    def test_bad_json_content_type_size_and_encoding(self):
        self.assertEqual(self.request("POST", "/api/tasks", raw=b"{", headers={"Content-Type": "application/json"})[0], 400)
        self.assertEqual(self.request("POST", "/api/tasks", raw=b"[]", headers={"Content-Type": "application/json"})[0], 400)
        self.assertEqual(self.request("POST", "/api/tasks", raw=b"{}", headers={"Content-Type": "text/plain"})[0], 415)
        self.assertEqual(self.request("POST", "/api/tasks", raw=b"", headers={"Content-Type": "application/json", "Content-Length": "262145"})[0], 413)
        self.assertEqual(self.request("POST", "/api/tasks", raw=b"", headers={"Transfer-Encoding": "chunked"})[0], 400)

    def test_gc_applies_only_owned_preview_plan(self):
        status, _, body = self.request("POST", "/api/gc/plan", {})
        self.assertEqual(status, 200)
        plan = json.loads(body)["data"]
        self.assertEqual(plan["plan"]["nonce"], "[redacted]")
        status, _, body = self.request("POST", "/api/gc/apply", {"plan_id": plan["plan_id"]})
        self.assertEqual(status, 200)
        self.assertTrue(json.loads(body)["data"]["applied"])
        applied = [x for x in self.backend.calls if x[0] == "gc_apply"][-1]
        self.assertEqual(json.loads(Path(applied[1]["planfile"]).read_bytes())["nonce"], "internal-nonce")
        self.assertNotIn("gc", json.loads(Path(applied[1]["planfile"]).read_bytes()))
        for data in ({"planfile": "../../outside.json"}, {"plan_id": "../bad"}, {"planfile": sys.executable}):
            self.assertEqual(self.request("POST", "/api/gc/apply", data)[0], 400)

    def test_fixed_assets_no_path_download_and_text_only_rendering(self):
        for path in ("/app.js", "/app.css"):
            self.assertEqual(self.request(path=path, auth=False)[0], 200)
        self.assertEqual(self.request(path="/%2e%2e/dev_hub_web.py", auth=False)[0], 404)
        js = (ROOT / "tools/dev_hub_web/app.js").read_text()
        for unsafe in ("innerHTML", "insertAdjacentHTML", "document.write", "eval("):
            self.assertNotIn(unsafe, js)
        self.assertIn("textContent", js)
        self.assertIn("setInterval(poll,2000)", js)
        self.assertIn("/api/projects", js)
        self.assertIn("scheduling?.state", js)

    def test_concurrent_status_requests_do_not_share_a_server_lock(self):
        def one(_):
            return self.request(path="/api/events?after=3")[0]
        with concurrent.futures.ThreadPoolExecutor(max_workers=8) as pool:
            self.assertEqual(list(pool.map(one, range(16))), [200] * 16)


class BackendTests(unittest.TestCase):
    def test_structured_rejection_and_gc_residuals_remain_actionable(self):
        with tempfile.TemporaryDirectory(prefix="cx web contracts ") as folder:
            root = Path(folder)
            script = root / "mock.py"
            backend = WEB.CliBackend(root / "state", script)
            script.write_text("import json,sys;print(json.dumps({'format':'cx.dev-hub/1','ok':False,'error':{'message':'cwd must be inside worktree'}}));sys.exit(1)")
            with self.assertRaises(WEB.ApiError) as rejected:
                backend("status", {})
            self.assertEqual((rejected.exception.status, rejected.exception.code), (422, "hub_rejected"))
            self.assertIn("worktree", str(rejected.exception))
            script.write_text("import json;print(json.dumps({'format':'cx.dev-hub/1','ok':True,'gc':{'ok':False,'nonce':'private','residual':[{'id':'run-1'}],'totals':{'deleted_bytes':3}}}))")
            with self.assertRaises(WEB.ApiError) as partial:
                backend("gc_apply", {"planfile": str(root / "plan.json")})
            self.assertEqual((partial.exception.status, partial.exception.code), (409, "gc_incomplete"))
            self.assertEqual(partial.exception.details["totals"]["deleted_bytes"], 3)
            self.assertEqual(partial.exception.details["nonce"], "[redacted]")

    def test_fixed_cli_argv_and_empty_output_failure(self):
        with tempfile.TemporaryDirectory(prefix="cx web backend ") as folder:
            root = Path(folder)
            script = root / "mock cli.py"
            script.write_text("import json,sys;print(json.dumps({'tail':sys.argv[1:]}))", encoding="utf-8")
            backend = WEB.CliBackend(root / "state", script)
            value = backend("reviews", {"id": "t1", "decision": "reject", "reason": "中文 reason with spaces"})
            self.assertEqual(value["tail"][-6:], ["review", "t1", "--decision", "reject", "--reason", "中文 reason with spaces"])
            self.assertEqual(backend("events", {"after": 8})["tail"][-3:], ["events", "--after", "8"])
            script.write_text("pass", encoding="utf-8")
            with self.assertRaises(WEB.ApiError) as error:
                backend("status", {})
            self.assertEqual(error.exception.code, "backend_bad_json")

    def test_owned_cli_timeout_and_no_stderr_disclosure(self):
        with tempfile.TemporaryDirectory(prefix="cx web timeout ") as folder:
            root = Path(folder)
            script = root / "mock.py"
            script.write_text("import time;time.sleep(2)", encoding="utf-8")
            backend = WEB.CliBackend(root / "state", script, timeout=0.05)
            with self.assertRaises(WEB.ApiError) as error:
                backend("status", {})
            self.assertEqual(error.exception.status, 504)
            script.write_text("import sys;print('private password',file=sys.stderr);sys.exit(2)", encoding="utf-8")
            with self.assertRaises(WEB.ApiError) as error:
                backend("status", {})
            self.assertNotIn("private", str(error.exception))

    def test_loopback_only_and_persistent_token(self):
        with tempfile.TemporaryDirectory(prefix="cx web token ") as folder:
            state = Path(folder)
            first = WEB.state_token(state)
            self.assertEqual(first, WEB.state_token(state))
            self.assertEqual(len(first), 64)
            with self.assertRaises(ValueError):
                WEB.HubServer(("0.0.0.0", 0), state, FakeBackend())


if __name__ == "__main__":
    unittest.main(verbosity=2)
