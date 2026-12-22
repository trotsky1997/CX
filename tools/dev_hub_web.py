#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Loopback-only development hub dashboard; Python standard library only."""
from __future__ import annotations

import argparse
import hashlib
import hmac
from http import HTTPStatus
from http.cookies import SimpleCookie
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import ipaddress
import json
import os
from pathlib import Path
import re
import secrets
import socket
import subprocess
import sys
import tempfile
from urllib.parse import parse_qs, urlsplit

MAX_BODY = 256 * 1024
MAX_OUTPUT = 1024 * 1024
ASSETS = Path(__file__).with_name("dev_hub_web")
SENSITIVE = {"token", "access_token", "refresh_token", "api_key", "password", "secret",
             "authorization", "credentials", "prompt", "prompt_text", "argv", "nonce"}


class ApiError(Exception):
    def __init__(self, status: int, code: str, message: str, details=None):
        super().__init__(message)
        self.status, self.code, self.message = status, code, message
        self.details = details


def public(value):
    """Keep credentials and complete execution/prompt inputs out of API responses."""
    if isinstance(value, dict):
        return {str(k): "[redacted]" if str(k).lower().replace("-", "_") in SENSITIVE
                else public(v) for k, v in value.items()}
    if isinstance(value, list):
        return [public(v) for v in value]
    return value


def private_json(path: Path, value) -> None:
    data = (json.dumps(value, ensure_ascii=False, sort_keys=True) + "\n").encode()
    descriptor = os.open(path, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600)
    with os.fdopen(descriptor, "wb") as stream:
        stream.write(data)
        stream.flush()
        os.fsync(stream.fileno())


def state_token(state: Path) -> str:
    state.mkdir(parents=True, exist_ok=True)
    path = state / "web-token"
    try:
        descriptor = os.open(path, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600)
    except FileExistsError:
        if path.is_symlink() or not path.is_file():
            raise ValueError("web-token must be a regular private state file")
        token = path.read_text(encoding="ascii").strip()
        if not re.fullmatch(r"[a-f0-9]{64}", token):
            raise ValueError("invalid web-token state file")
        return token
    token = secrets.token_hex(32)
    with os.fdopen(descriptor, "w", encoding="ascii") as stream:
        stream.write(token + "\n")
        stream.flush()
        os.fsync(stream.fileno())
    return token


class CliBackend:
    """Fixed commands only. Provider work stays detached in the main hub."""
    def __init__(self, state: Path, script: Path, python: Path | str = sys.executable,
                 timeout: float = 5.0, projects_script: Path | None = None):
        self.state, self.script = state.resolve(), script.resolve()
        self.python, self.timeout = str(python), timeout
        self.projects_script = (projects_script or script.with_name("dev_hub_projects.py")).resolve()
        self.requests = self.state / "web" / "requests"
        self.temporary = self.state / "web" / "tmp"
        self.requests.mkdir(parents=True, exist_ok=True)
        self.temporary.mkdir(parents=True, exist_ok=True)

    def __call__(self, operation: str, payload: dict):
        request = None
        script = self.script
        if operation == "tasks":
            request = self.requests / (secrets.token_hex(16) + ".json")
            private_json(request, payload)
            tail = ["enqueue", "--file", str(request)]
        elif operation == "status":
            tail = ["status"]
        elif operation == "projects":
            script = self.projects_script
            tail = ["status"]  # Cache only: never Git, network, refresh or an agent.
        elif operation == "events":
            tail = ["events", "--after", str(payload["after"])]
        elif operation == "reviews":
            tail = ["review", payload["id"], "--decision", payload["decision"],
                    "--reason", payload["reason"]]
        elif operation in {"start", "stop", "init"}:
            tail = [operation]
        elif operation == "gc_plan":
            tail = ["gc", "plan"]
        elif operation == "gc_apply":
            tail = ["gc", "apply", payload["planfile"]]
        else:
            raise ApiError(400, "unsupported_operation", "Unsupported hub operation")
        argv = [self.python, str(script), "--state-dir", str(self.state), *tail]
        try:
            with tempfile.TemporaryFile(dir=self.temporary) as out, \
                    tempfile.TemporaryFile(dir=self.temporary) as err:
                process = subprocess.Popen(argv, stdin=subprocess.DEVNULL, stdout=out, stderr=err,
                                           shell=False, close_fds=True, cwd=self.script.parent.parent)
                try:
                    code = process.wait(timeout=self.timeout)
                except subprocess.TimeoutExpired:
                    process.kill()  # Only this owned, short CLI process; never a saved PID.
                    process.wait(timeout=2)
                    raise ApiError(504, "backend_timeout", "Hub command exceeded its short deadline")
                if out.tell() > MAX_OUTPUT:
                    raise ApiError(502, "backend_output_limit", "Hub response exceeded the output limit")
                out.seek(0)
                try:
                    value = json.loads(out.read(MAX_OUTPUT + 1))
                except (ValueError, UnicodeError):
                    if code:
                        raise ApiError(502, "backend_failed", "Hub command failed; inspect local hub logs")
                    raise ApiError(502, "backend_bad_json", "Hub returned invalid JSON")
                if not isinstance(value, (dict, list)):
                    raise ApiError(502, "backend_bad_json", "Hub returned an invalid response shape")
                if isinstance(value, dict) and value.get("format") == "cx.dev-hub/1":
                    if value.get("ok") is False:
                        error = value.get("error", {})
                        message = error.get("message") if isinstance(error, dict) else None
                        raise ApiError(422, "hub_rejected", message[:240] if isinstance(message, str)
                                       else "The hub rejected this operation")
                    if isinstance(value.get("gc"), dict) and value["gc"].get("ok") is False:
                        raise ApiError(409, "gc_incomplete", "GC preserved changed or residual directories",
                                       details=public(value["gc"]))
                if code:
                    raise ApiError(502, "backend_failed", "Hub command failed; inspect local hub logs")
                return value
        except OSError:
            raise ApiError(502, "backend_unavailable", "The configured local hub CLI is unavailable")
        finally:
            if request is not None:
                request.unlink(missing_ok=True)


class HubServer(ThreadingHTTPServer):
    daemon_threads = True
    allow_reuse_address = True

    def __init__(self, address, state: Path, backend, token: str | None = None):
        host, port = address
        if host not in {"127.0.0.1", "::1"} or not ipaddress.ip_address(host).is_loopback:
            raise ValueError("only 127.0.0.1 or ::1 may be bound")
        if host == "::1":
            self.address_family = socket.AF_INET6
        self.state = Path(state).resolve()
        self.token = token or state_token(self.state)
        self.backend = backend
        self.plans = self.state / "web" / "plans"
        self.plans.mkdir(parents=True, exist_ok=True)
        super().__init__((host, port), Handler)
        actual = self.server_address[1]
        self.authority = f"[{host}]:{actual}" if host == "::1" else f"{host}:{actual}"
        self.origin = "http://" + self.authority
        self.cookie_name = "cx_dev_hub_" + str(actual)

    def operation(self, name: str, payload: dict):
        if name == "gc_apply":
            if set(payload) not in ({"plan_id"}, {"planfile"}):
                raise ApiError(400, "invalid_plan", "Supply exactly one plan_id or owned planfile")
            if "plan_id" in payload:
                identity = payload["plan_id"]
                if not isinstance(identity, str) or not re.fullmatch(r"[a-f0-9]{32}", identity):
                    raise ApiError(400, "invalid_plan", "Invalid GC plan identifier")
                path = self.plans / (identity + ".json")
            else:
                if not isinstance(payload["planfile"], str):
                    raise ApiError(400, "invalid_plan", "Invalid GC plan path")
                path = Path(payload["planfile"])
                if not path.is_absolute():
                    path = self.plans / path
            if (path.is_symlink() or not path.is_file() or path.resolve().parent != self.plans.resolve()
                    or not re.fullmatch(r"[a-f0-9]{32}\.json", path.name)):
                raise ApiError(400, "invalid_plan", "GC apply only accepts plans created by this dashboard")
            return self.backend("gc_apply", {"planfile": str(path.resolve())})
        value = self.backend(name, payload)
        if name == "gc_plan":
            # Persist the GC module plan, not the main CLI response envelope.
            if isinstance(value, dict) and isinstance(value.get("gc"), dict):
                value = value["gc"]
            identity = secrets.token_hex(16)
            private_json(self.plans / (identity + ".json"), value)
            return {"plan_id": identity, "plan": value}
        return value


class Handler(BaseHTTPRequestHandler):
    server_version = "CXDevHub"
    sys_version = ""

    def setup(self):
        super().setup()
        self.connection.settimeout(5)

    def log_message(self, _format, *args):
        pass  # Never print paths/query strings, tokens, prompts or backend output.

    def send_error(self, code, message=None, explain=None):
        self.respond(code, {"ok": False, "error": {"code": "http_error",
                         "message": HTTPStatus(code).phrase}})

    def respond(self, status, value=None, *, body=None, content_type="application/json", cookie=False):
        if body is None:
            body = (json.dumps(value, ensure_ascii=False) + "\n").encode()
        self.send_response(status)
        self.send_header("Content-Type", content_type + "; charset=utf-8")
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Cache-Control", "no-store")
        self.send_header("X-Content-Type-Options", "nosniff")
        self.send_header("X-Frame-Options", "DENY")
        self.send_header("Referrer-Policy", "no-referrer")
        self.send_header("Content-Security-Policy", "default-src 'none'; script-src 'self'; "
                         "style-src 'self'; connect-src 'self'; img-src 'self'; "
                         "frame-ancestors 'none'; base-uri 'none'; form-action 'self'")
        if cookie:
            self.send_header("Set-Cookie", f"{self.server.cookie_name}={self.server.token}; "
                             "Path=/; HttpOnly; SameSite=Strict")
        self.end_headers()
        if self.command != "HEAD":
            self.wfile.write(body)

    def gate(self, *, authenticated=False):
        if self.headers.get_all("Host") != [self.server.authority]:
            raise ApiError(403, "invalid_host", "Host must match this loopback server and port")
        origins = self.headers.get_all("Origin", [])
        if origins and origins != [self.server.origin]:
            raise ApiError(403, "invalid_origin", "Cross-origin requests are not allowed")
        shell_navigation = (not authenticated and self.command in {"GET", "HEAD"}
                            and self.path == "/" and self.headers.get("Sec-Fetch-Mode") == "navigate"
                            and self.headers.get("Sec-Fetch-Dest") == "document")
        if self.headers.get("Sec-Fetch-Site", "").lower() == "cross-site" and not shell_navigation:
            raise ApiError(403, "cross_site", "Cross-site requests are not allowed")
        if not authenticated:
            return
        supplied = self.headers.get_all("Authorization", [])
        bearer = len(supplied) == 1 and supplied[0].startswith("Bearer ")
        if bearer and hmac.compare_digest(supplied[0][7:], self.server.token):
            return
        cookies = SimpleCookie()
        raw = self.headers.get("Cookie", "")
        if len(raw) <= 8192:
            try:
                cookies.load(raw)
            except Exception:
                pass
        item = cookies.get(self.server.cookie_name)
        if item and hmac.compare_digest(item.value, self.server.token):
            if self.command == "POST" and origins != [self.server.origin]:
                raise ApiError(403, "origin_required", "Cookie-authenticated writes require the local Origin")
            return
        raise ApiError(401, "unauthorized", "Local dashboard authentication is required")

    def target(self):
        parsed = urlsplit(self.path)
        if parsed.scheme or parsed.netloc or parsed.fragment:
            raise ApiError(400, "invalid_target", "Invalid request target")
        return parsed.path, parse_qs(parsed.query, keep_blank_values=True)

    def request_json(self):
        if self.headers.get("Transfer-Encoding"):
            raise ApiError(400, "transfer_encoding", "Chunked request bodies are not supported")
        lengths = self.headers.get_all("Content-Length", [])
        if len(lengths) != 1 or not re.fullmatch(r"[0-9]{1,9}", lengths[0]):
            raise ApiError(400, "content_length", "A valid Content-Length is required")
        count = int(lengths[0])
        if count > MAX_BODY:
            raise ApiError(413, "body_limit", "JSON request bodies are limited to 256 KiB")
        if self.headers.get("Content-Type", "").split(";", 1)[0].strip().lower() != "application/json":
            raise ApiError(415, "content_type", "Use application/json")
        try:
            body = self.rfile.read(count)
            if len(body) != count:
                raise ValueError("incomplete")
            value = json.loads(body)
        except (ValueError, UnicodeError, OSError):
            raise ApiError(400, "bad_json", "Request must contain valid complete JSON")
        if not isinstance(value, dict):
            raise ApiError(400, "bad_json", "Request JSON must be an object")
        return value

    def dispatch(self):
        path, query = self.target()
        api = path.startswith("/api/")
        self.gate(authenticated=api)
        if self.command in {"GET", "HEAD"} and not api:
            assets = {"/": ("index.html", "text/html"), "/app.js": ("app.js", "text/javascript"),
                      "/app.css": ("app.css", "text/css")}
            if path not in assets or query:
                raise ApiError(404, "not_found", "Not found")
            name, kind = assets[path]
            self.respond(200, body=(ASSETS / name).read_bytes(), content_type=kind, cookie=path == "/")
            return
        if self.command == "GET" and path == "/api/status" and not query:
            result = self.server.operation("status", {})
        elif self.command == "GET" and path == "/api/projects" and not query:
            result = self.server.operation("projects", {})
        elif self.command == "GET" and path == "/api/events":
            values = query.get("after", ["0"])
            if set(query) - {"after"} or len(values) != 1 or not re.fullmatch(r"[0-9]{1,19}", values[0]):
                raise ApiError(400, "invalid_cursor", "after must be a nonnegative event cursor")
            cursor = int(values[0])
            if cursor > 2**63 - 1:
                raise ApiError(400, "invalid_cursor", "Event cursor is too large")
            result = self.server.operation("events", {"after": cursor})
        elif self.command == "POST" and not query:
            data = self.request_json()
            if path == "/api/tasks":
                result = self.server.operation("tasks", data)
            elif path == "/api/reviews":
                if (set(data) != {"id", "decision", "reason"}
                        or not isinstance(data["id"], str)
                        or not re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9_.:-]{0,127}", data["id"])
                        or not isinstance(data["decision"], str)
                        or data["decision"] not in {"accept", "reject"}
                        or not isinstance(data["reason"], str) or not 1 <= len(data["reason"]) <= 4096):
                    raise ApiError(400, "invalid_review", "Review needs a valid id, accept/reject and reason")
                result = self.server.operation("reviews", data)
            elif path in {"/api/scheduler/start", "/api/scheduler/stop", "/api/gc/plan"}:
                if data:
                    raise ApiError(400, "unexpected_fields", "This operation accepts an empty object")
                result = self.server.operation("gc_plan" if path.endswith("/plan") else path.rsplit("/", 1)[1], {})
            elif path == "/api/gc/apply":
                result = self.server.operation("gc_apply", data)
            else:
                raise ApiError(404, "not_found", "Unknown API route")
        else:
            raise ApiError(404, "not_found", "Unknown API route or method")
        self.respond(200, {"ok": True, "data": public(result)})

    def handle_api(self):
        try:
            self.dispatch()
        except ApiError as error:
            value = {"code": error.code, "message": error.message}
            if error.details is not None:
                value["details"] = public(error.details)
            self.respond(error.status, {"ok": False, "error": value})
        except (BrokenPipeError, ConnectionResetError, TimeoutError):
            pass
        except Exception:
            self.respond(500, {"ok": False, "error": {"code": "internal_error", "message": "Internal dashboard error"}})

    do_GET = handle_api
    do_HEAD = handle_api
    do_POST = handle_api

    def do_OPTIONS(self):
        try:
            self.gate()
            raise ApiError(405, "method_not_allowed", "Cross-origin access is not supported")
        except ApiError as error:
            self.respond(error.status, {"ok": False, "error": {"code": error.code, "message": error.message}})


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--state-dir", type=Path, required=True)
    parser.add_argument("--hub-cli", type=Path, default=Path(__file__).with_name("dev_hub.py"))
    parser.add_argument("--projects-cli", type=Path)
    parser.add_argument("--python", default=sys.executable)
    parser.add_argument("--bind", choices=("127.0.0.1", "::1"), default="127.0.0.1")
    parser.add_argument("--port", type=int, default=8765)
    parser.add_argument("--backend-timeout", type=float, default=5.0)
    args = parser.parse_args()
    if not 0 <= args.port <= 65535 or not 0 < args.backend_timeout <= 30:
        parser.error("invalid port or short backend timeout")
    backend = CliBackend(args.state_dir, args.hub_cli, args.python, args.backend_timeout, args.projects_cli)
    server = HubServer((args.bind, args.port), args.state_dir, backend)
    print(json.dumps({"ok": True, "url": server.origin, "state_dir": str(server.state)}, ensure_ascii=False), flush=True)
    try:
        server.serve_forever(poll_interval=0.2)
    except KeyboardInterrupt:
        pass
    finally:
        server.server_close()


if __name__ == "__main__":
    main()
