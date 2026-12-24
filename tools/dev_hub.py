#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Durable, nonblocking maintainer job hub. No shell, merges, retries or PID killing."""
from __future__ import annotations

import argparse
import contextlib
import hashlib
import importlib.util
import json
import os
from pathlib import Path
import re
import sqlite3
import stat
import subprocess
import sys
import time
import uuid

FORMAT = "cx.dev-hub/1"
CAPS = {"codex-luna": 16, "agy-hydrogen": 16, "agy-neon": 4, "direct": 4}
MODELS = {"codex-luna": "gpt-6-luna", "agy-hydrogen": "gemini-4-hydrogen-high",
          "agy-neon": "gemini-4-neon-high", "direct": "direct"}
ID = re.compile(r"[a-zA-Z0-9][a-zA-Z0-9_-]{0,63}\Z")
STATES = ("queued", "starting", "running", "candidate", "accepted", "rejected", "failed", "blocked")
LIMIT = 64 * 1024 * 1024
GRACE = 5.0
_DETACHED = []


class HubError(ValueError):
    pass


def load(path, limit=1024 * 1024):
    if path.is_symlink() or path.stat().st_size > limit:
        raise HubError("indirect or oversized JSON input")
    with path.open("rb") as f:
        raw = f.read(limit + 1)
    if len(raw) > limit:
        raise HubError("oversized JSON input")
    return json.loads(raw)


def replace_metadata(source, target):
    deadline = time.monotonic() + 0.3
    while True:
        try:
            os.replace(source, target)
            return
        except PermissionError as exc:
            if os.name != "nt" or getattr(exc, "winerror", None) not in (5, 32, 33) or time.monotonic() >= deadline:
                raise
            time.sleep(0.01)


def atomic(path, data, *, once=False):
    raw = (json.dumps(data, sort_keys=True, ensure_ascii=False) + "\n").encode()
    temp = path.with_name(path.name + "." + uuid.uuid4().hex + ".tmp")
    with temp.open("xb") as f:
        f.write(raw)
        f.flush()
        os.fsync(f.fileno())
    try:
        if once:
            os.link(temp, path)  # Atomic no-replace commit, never overwrite a receipt.
        else:
            replace_metadata(temp, path)
    finally:
        temp.unlink(missing_ok=True)


class Lock:
    def __init__(self, path):
        self.file = path.open("a+b")
        # Windows byte-range locks may cover bytes beyond EOF. Never write
        # a lock byte before acquiring it: concurrent initializers can race.
        self.file.seek(0)
        try:
            if os.name == "nt":
                import msvcrt
                msvcrt.locking(self.file.fileno(), msvcrt.LK_NBLCK, 1)
            else:
                import fcntl
                fcntl.flock(self.file, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except OSError:
            self.file.close()
            raise HubError("lock_busy")

    def close(self):
        if not self.file.closed:
            if os.name == "nt":
                import msvcrt
                self.file.seek(0)
                msvcrt.locking(self.file.fileno(), msvcrt.LK_UNLCK, 1)
            self.file.close()

    def __enter__(self):
        return self

    def __exit__(self, *args):
        self.close()


def brief_lock(path):
    deadline = time.monotonic() + 0.2
    while True:
        try:
            return Lock(path)
        except HubError:
            if time.monotonic() >= deadline:
                raise
            time.sleep(0.005)


def locked(path):
    try:
        with Lock(path):
            return False
    except HubError:
        return True


def state_path(value):
    path = Path(value).absolute()
    if path.is_symlink() or getattr(path, "is_junction", lambda: False)():
        raise HubError("state directory must not be a link")
    return path.resolve()


@contextlib.contextmanager
def connect(state, readonly=False):
    db = state / "hub.sqlite3"
    if not db.is_file():
        raise HubError("state_not_initialized")
    conn = sqlite3.connect(db.as_uri() + ("?mode=ro" if readonly else "?mode=rw"),
                           uri=True, timeout=0.2)
    conn.row_factory = sqlite3.Row
    conn.execute("PRAGMA busy_timeout=200")
    try:
        yield conn
    finally:
        conn.close()


@contextlib.contextmanager
def transaction(state, *, guard=True):
    with (brief_lock(state / "run-state.lock") if guard else contextlib.nullcontext()), connect(state) as conn:
        conn.execute("BEGIN IMMEDIATE")
        try:
            yield conn
            conn.commit()
        except BaseException:
            conn.rollback()
            raise


def setting(conn, key):
    return json.loads(conn.execute("SELECT value FROM settings WHERE key=?", (key,)).fetchone()[0])


def put_setting(conn, key, value):
    conn.execute("INSERT OR REPLACE INTO settings VALUES(?,?)", (key, json.dumps(value)))


def event(conn, kind, task=None, run=None, **data):
    conn.execute("INSERT INTO events(at,type,task_id,run_id,data) VALUES(?,?,?,?,?)",
                 (time.time(), kind, task, run, json.dumps(data)))


def config(data=None):
    data = data or {}
    if not isinstance(data, dict) or set(data) - {"global_limit", "providers", "git_executable"}:
        raise HubError("invalid configuration fields")
    total = data.get("global_limit", 4)
    if type(total) is not int or not 1 <= total <= 36:
        raise HubError("global_limit must be 1..36")
    providers = {}
    declared = data.get("providers", {})
    if not isinstance(declared, dict) or set(declared) - CAPS.keys():
        raise HubError("unknown provider")
    for name, maximum in CAPS.items():
        item = declared.get(name, {})
        if not isinstance(item, dict) or set(item) - {"executable", "model", "limit"}:
            raise HubError("invalid provider configuration")
        cap = item.get("limit", maximum)
        if type(cap) is not int or not 1 <= cap <= maximum:
            raise HubError("provider limit exceeds its permitted cap")
        exe = item.get("executable")
        if exe is not None:
            exe = executable(exe)
        model = item.get("model", MODELS[name])
        if not isinstance(model, str) or not model or len(model) > 128:
            raise HubError("invalid model")
        providers[name] = {"limit": cap, "executable": exe, "model": model}
    git = data.get("git_executable")
    return {"global_limit": total, "providers": providers,
            "git_executable": executable(git) if git else None}


def init(state, supplied=None):
    state.mkdir(parents=True, exist_ok=True)  # Preserve existing project caches.
    (state / "runs").mkdir(exist_ok=True)
    with contextlib.closing(sqlite3.connect(state / "hub.sqlite3", timeout=0.2)) as c, c:
        c.execute("PRAGMA journal_mode=WAL")
        c.executescript("""
        CREATE TABLE IF NOT EXISTS settings(key TEXT PRIMARY KEY,value TEXT NOT NULL);
        CREATE TABLE IF NOT EXISTS tasks(id TEXT PRIMARY KEY,spec TEXT NOT NULL,status TEXT NOT NULL,
          reason TEXT NOT NULL,priority INTEGER,created_at REAL,updated_at REAL,run_id TEXT);
        CREATE TABLE IF NOT EXISTS runs(id TEXT PRIMARY KEY,task_id TEXT,status TEXT,nonce TEXT,
          work_dir TEXT,created_at REAL,updated_at REAL,artifacts TEXT,protected INTEGER,receipt_sha TEXT);
        CREATE TABLE IF NOT EXISTS claims(run_id TEXT,root TEXT,PRIMARY KEY(run_id,root));
        CREATE TABLE IF NOT EXISTS events(id INTEGER PRIMARY KEY AUTOINCREMENT,at REAL,type TEXT,
          task_id TEXT,run_id TEXT,data TEXT);
        """)
        if "receipt_sha" not in {x[1] for x in c.execute("PRAGMA table_info(runs)")}:
            c.execute("ALTER TABLE runs ADD COLUMN receipt_sha TEXT")
        existing = c.execute("SELECT value FROM settings WHERE key='config'").fetchone()
        value = config(supplied) if supplied is not None or not existing else json.loads(existing[0])
        if existing and value != json.loads(existing[0]) and c.execute("SELECT 1 FROM claims LIMIT 1").fetchone():
            raise HubError("cannot change configuration while claims are held")
        put_setting(c, "config", value)
        for key, val in [("dispatch_enabled", True), ("shutdown", False), ("scheduler", {"heartbeat_at": None, "last_error": None})]:
            if not c.execute("SELECT 1 FROM settings WHERE key=?", (key,)).fetchone():
                put_setting(c, key, val)
        event(c, "initialized")
    return {"initialized": True, "state_dir": str(state), "config": value}


def executable(value):
    if not isinstance(value, str) or not Path(value).is_absolute():
        raise HubError("executable must be an explicit absolute path")
    p = Path(value).resolve(strict=True)
    if not p.is_file() or p.suffix.lower() in (".cmd", ".bat", ".ps1", ".sh"):
        raise HubError("executable must be a native executable; no shell scripts")
    return str(p)


def path_value(value, *, directory=False):
    if not isinstance(value, str) or not value or "\0" in value or ".." in Path(value).parts or not Path(value).is_absolute():
        raise HubError("paths must be absolute without traversal")
    p = Path(value).resolve(strict=directory)
    if directory and not p.is_dir():
        raise HubError("working path is not a directory")
    return p


def overlap(a, b):
    a, b = os.path.normcase(a), os.path.normcase(b)
    return Path(a).is_relative_to(b) or Path(b).is_relative_to(a)


def normalize(raw, cfg):
    allowed = {"id", "title", "description", "provider", "model", "cwd", "worktree", "argv",
               "prompt", "prompt_file", "dependencies", "priority", "resources", "artifacts",
               "roadmap_tags", "tags", "source_revision", "input_hashes", "protected"}
    if not isinstance(raw, dict) or set(raw) - allowed or not isinstance(raw.get("id"), str) or not ID.fullmatch(raw.get("id", "")):
        raise HubError("invalid task fields or ID")
    provider = raw.get("provider")
    if provider not in CAPS:
        raise HubError("unknown provider")
    cwd = path_value(raw.get("cwd"), directory=True)
    tree = path_value(raw.get("worktree"), directory=True)
    if not cwd.is_relative_to(tree):
        raise HubError("cwd must be inside its explicit worktree")
    detected = next((p for p in (cwd, *cwd.parents) if (p / ".git").exists()), None)
    if detected is not None and detected != tree:
        raise HubError("worktree must equal the actual Git checkout root")
    priority = raw.get("priority", 0)
    if type(priority) is not int or not -1000 <= priority <= 1000:
        raise HubError("invalid priority")
    deps = raw.get("dependencies", [])
    if not isinstance(deps, list) or len(deps) > 64 or any(not isinstance(x, str) or not ID.fullmatch(x) for x in deps):
        raise HubError("invalid explicit dependencies")
    if len(set(deps)) != len(deps) or raw["id"] in deps:
        raise HubError("duplicate or cyclic dependencies")
    resources = raw.get("resources", [])
    if not isinstance(resources, list) or len(resources) > 32:
        raise HubError("invalid resource claims")
    claims = sorted({os.path.normcase(str(p)) for p in [tree, *(path_value(x) for x in resources)]})
    artifacts = raw.get("artifacts", [])
    if not isinstance(artifacts, list) or not 1 <= len(artifacts) <= 16:
        raise HubError("declare 1..16 required artifact paths")
    for p in artifacts:
        if not isinstance(p, str) or not p or "\0" in p or ".." in Path(p).parts:
            raise HubError("invalid artifact path")
        if not p.startswith("{scratch}/"):
            target = (cwd / p).resolve()
            if not any(target.is_relative_to(Path(root)) for root in claims):
                raise HubError("artifact must be inside a claimed root or run scratch")
    prompt = raw.get("prompt", "")
    if "prompt_file" in raw:
        if prompt:
            raise HubError("select prompt or prompt_file")
        pf = path_value(raw["prompt_file"])
        if pf.is_symlink() or pf.stat().st_size > 65536:
            raise HubError("invalid prompt file")
        prompt = pf.read_text(encoding="utf-8")
    if not isinstance(prompt, str) or len(prompt.encode()) > 65536:
        raise HubError("invalid prompt")
    item = cfg["providers"][provider]
    model = raw.get("model", item["model"])
    if not isinstance(model, str) or not model or len(model) > 128:
        raise HubError("invalid model")
    if provider in ("agy-hydrogen", "agy-neon") and len(prompt.encode()) > 8192:
        raise HubError("AGY prompt exceeds 8192 UTF8 bytes")
    argv = raw.get("argv")
    if provider == "direct":
        if not isinstance(argv, list) or not 1 <= len(argv) <= 64 or any(not isinstance(x, str) or "\0" in x or len(x) > 16384 for x in argv):
            raise HubError("direct argv must be a bounded string array")
        argv = [executable(argv[0]), *argv[1:]]
    elif argv is not None or not prompt.strip() or not item["executable"]:
        raise HubError("agent needs configured executable and nonempty prompt; no custom agent argv")
    hashes = raw.get("input_hashes", {})
    if not isinstance(hashes, dict) or len(hashes) > 64 or any(not isinstance(v, str) or not re.fullmatch(r"[0-9a-f]{64}", v) for v in hashes.values()):
        raise HubError("invalid input hashes")
    hashes = {str(path_value(k)): v for k, v in hashes.items()}
    revision = raw.get("source_revision")
    if revision is not None and (not isinstance(revision, str) or not re.fullmatch(r"[0-9a-f]{40,64}", revision)):
        raise HubError("invalid source revision")
    tags = raw.get("roadmap_tags", raw.get("tags", []))
    if not isinstance(tags, list) or len(tags) > 64 or any(not isinstance(t, str) or len(t) > 80 for t in tags):
        raise HubError("invalid roadmap tags")
    title, description = raw.get("title", raw["id"]), raw.get("description", "")
    if not isinstance(title, str) or len(title) > 200 or not isinstance(description, str) or len(description) > 4000:
        raise HubError("invalid task description")
    if type(raw.get("protected", False)) is not bool:
        raise HubError("protected must be boolean")
    return dict(id=raw["id"], title=title, description=description, provider=provider,
                model=model, executable=item["executable"],
                cwd=str(cwd), worktree=str(tree), claims=claims, argv=argv, prompt=prompt,
                prompt_sha256=hashlib.sha256(prompt.encode()).hexdigest(), dependencies=deps,
                priority=priority, roadmap_tags=tags, artifacts=artifacts, input_hashes=hashes,
                source_revision=revision, git_executable=cfg["git_executable"], protected=raw.get("protected", False))


def enqueue(state, raw):
    with transaction(state) as c:
        spec = normalize(raw, setting(c, "config"))
        encoded = json.dumps(spec, sort_keys=True)
        old = c.execute("SELECT spec,status FROM tasks WHERE id=?", (spec["id"],)).fetchone()
        if old:
            if old["spec"] != encoded:
                raise HubError("task ID already exists with different specification")
            return {"id": spec["id"], "status": old["status"], "changed": False}
        for dep in spec["dependencies"]:
            if not c.execute("SELECT 1 FROM tasks WHERE id=?", (dep,)).fetchone():
                raise HubError("dependency must be enqueued first")
        now = time.time()
        c.execute("INSERT INTO tasks VALUES(?,?,?,?,?,?,?,NULL)",
                  (spec["id"], encoded, "queued", "", spec["priority"], now, now))
        event(c, "enqueued", spec["id"], priority=spec["priority"])
    return {"id": spec["id"], "status": "queued", "changed": True}


def file_hash(path):
    if path.is_symlink() or getattr(path, "is_junction", lambda: False)():
        raise HubError("linked artifact")
    a = path.stat()
    if not stat.S_ISREG(a.st_mode) or a.st_size > LIMIT:
        raise HubError("artifact is not a bounded regular file")
    h = hashlib.sha256()
    with path.open("rb") as f:
        before = os.fstat(f.fileno())
        remaining = LIMIT + 1
        while remaining:
            chunk = f.read(min(1024 * 1024, remaining))
            if not chunk:
                break
            h.update(chunk)
            remaining -= len(chunk)
        after = os.fstat(f.fileno())
    key = lambda s: (s.st_dev, s.st_ino, s.st_size, s.st_mtime_ns, s.st_ctime_ns)
    if (not remaining or key(before) != key(after) or key(a) != key(path.stat())
            or key(a)[:4] != key(before)[:4]):
        raise HubError("artifact changed while hashing")
    return {"path": str(path), "sha256": h.hexdigest(), "bytes": after.st_size}


def run_folder(state, run):
    folder = state / "runs" / run["id"]
    if folder.is_symlink() or folder.resolve() != folder:
        raise HubError("invalid owned run directory")
    owner = load(folder / ".dev-hub-owner.json")
    if owner != {"format": "cx.dev-hub.run-owner/1", "run_id": run["id"], "nonce": run["nonce"]}:
        raise HubError("run owner mismatch")
    return folder


def detach(argv, *, stdin=subprocess.DEVNULL):
    kwargs = dict(stdin=stdin, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, close_fds=True)
    if os.name == "nt":
        kwargs["creationflags"] = subprocess.DETACHED_PROCESS | subprocess.CREATE_NEW_PROCESS_GROUP | subprocess.CREATE_NO_WINDOW
    else:
        kwargs["start_new_session"] = True
    child = subprocess.Popen(argv, **kwargs)
    _DETACHED[:] = [p for p in _DETACHED if p.poll() is None]
    _DETACHED.append(child)
    return child


def internal(state, verb, *args):
    return [sys.executable, "-I", str(Path(__file__).resolve()), "--state-dir", str(state), verb, *args]


def agent_completion(provider, output):
    """Validate structured protocol events; prose is not a permission verdict."""
    if provider == "direct":
        return {}
    if not output.strip():
        raise HubError("empty_provider_output")
    entries = []
    for line in output.splitlines():
        try:
            item = json.loads(line)
            if isinstance(item, dict):
                entries.append(item)
        except (ValueError, UnicodeError):
            pass
    if provider == "codex-luna":
        if any(x.get("type") == "turn.failed" for x in entries):
            raise HubError("agent_turn_failed")
        messages = [x.get("item") for x in entries if x.get("type") == "item.completed"]
        if (not any(x.get("type") == "turn.completed" for x in entries)
                or not any(isinstance(x, dict) and x.get("type") == "agent_message"
                           and isinstance(x.get("text"), str) and x["text"].strip() for x in messages)):
            raise HubError("missing_agent_completion")
        return {}
    finals = [x.get("result") for x in entries if x.get("event") == "result"]
    final = finals[-1] if finals and isinstance(finals[-1], dict) else {}
    # AGY omits this field on success. A present value must be an empty list.
    denied = final.get("denied_actions", [])
    if not isinstance(denied, list) or denied:
        raise HubError("agent_actions_denied")
    if (final.get("status") != "SUCCESS" or not isinstance(final.get("response"), str)
            or not final["response"].strip()):
        raise HubError("missing_agent_completion")
    ids = [x["conversation_id"] for x in entries
           if x.get("event") == "init" and isinstance(x.get("conversation_id"), str)]
    return {"conversation_id": ids[-1]} if ids else {}


def receipt_proof(state, run, receipt):
    folder = run_folder(state, run)
    manifest = load(folder / "manifest.json")
    with connect(state, True) as c:
        expected_spec = json.loads(c.execute("SELECT spec FROM tasks WHERE id=?", (run["task_id"],)).fetchone()[0])
    if manifest != {"run_id": run["id"], "nonce": run["nonce"], "task": expected_spec}:
        raise HubError("manifest does not match durable task")
    if receipt.get("format") != "cx.dev-hub.receipt/1" or receipt.get("run_id") != run["id"] or receipt.get("nonce") != run["nonce"]:
        raise HubError("receipt identity mismatch")
    canonical = (json.dumps(receipt, sort_keys=True, ensure_ascii=False) + "\n").encode()
    proof = hashlib.sha256(canonical).hexdigest()
    if file_hash(folder / "receipt.json")["sha256"] != proof:
        raise HubError("receipt bytes changed")
    if receipt["status"] == "candidate":
        if type(receipt.get("exit_code")) is not int or receipt["exit_code"] != 0:
            raise HubError("candidate requires actual exit zero")
        expected = []
        for name in expected_spec["artifacts"]:
            path = Path(name.replace("{scratch}", str(folder / "scratch")).replace("{run_dir}", str(folder)))
            if not path.is_absolute():
                path = Path(expected_spec["cwd"]) / path
            expected.append(file_hash(path))
        logs = [file_hash(folder / name) for name in ("stdout.log", "stderr.log")]
        if receipt.get("artifacts") != expected or receipt.get("logs") != logs:
            raise HubError("receipt required evidence set mismatch")
        if expected_spec["provider"] != "direct":
            output = b""
            for name in ("stdout.log", "stderr.log"):
                if (folder / name).stat().st_size > 4 * 1024 * 1024:
                    raise HubError("output_requires_manual_review")
                output += (folder / name).read_bytes()
            agent_completion(expected_spec["provider"], output)
    return proof


def finish(state, run, receipt):
    proof = receipt_proof(state, run, receipt)
    with transaction(state) as c:
        current = c.execute("SELECT status,protected FROM runs WHERE id=?", (run["id"],)).fetchone()
        if current[0] not in ("starting", "running", "blocked"):
            return
        status = receipt["status"]
        if current[0] == status and not current[1]:
            return
        c.execute("UPDATE runs SET status=?,updated_at=?,artifacts=?,protected=?,receipt_sha=? WHERE id=?",
                  (status, receipt["finished_at"], json.dumps(receipt["artifacts"]), int(receipt.get("protected", False)), proof, run["id"]))
        c.execute("UPDATE tasks SET status=?,reason=?,updated_at=? WHERE id=?",
                  (status, receipt["reason"], receipt["finished_at"], run["task_id"]))
        if status != "candidate":
            c.execute("DELETE FROM claims WHERE run_id=?", (run["id"],))
        event(c, status, run["task_id"], run["id"], reason=receipt["reason"])


def reconcile(state):
    with connect(state, True) as c:
        runs = [dict(r) for r in c.execute("SELECT * FROM runs WHERE status IN ('starting','running','blocked')")]
    for run in runs:
        try:
            folder = run_folder(state, run)
            if (folder / "receipt.json").exists():
                receipt = load(folder / "receipt.json")
                if (receipt.get("nonce") != run["nonce"] or receipt.get("run_id") != run["id"]
                        or receipt.get("status") not in ("candidate", "failed", "blocked")
                        or not isinstance(receipt.get("artifacts"), list)):
                    raise HubError("invalid exit receipt")
                finish(state, run, receipt)
                continue
            alive = locked(folder / "runner.lock")
            if alive or time.time() - run["created_at"] < GRACE:
                continue
        except (OSError, ValueError):
            if time.time() - run["created_at"] < GRACE:
                continue
        with transaction(state) as c:
            if c.execute("SELECT status,protected FROM runs WHERE id=?", (run["id"],)).fetchone()[:] == ("blocked", 1):
                continue
            c.execute("UPDATE runs SET status='blocked',protected=1,updated_at=? WHERE id=?", (time.time(), run["id"]))
            c.execute("UPDATE tasks SET status='blocked',reason='uncertain_runner_state',updated_at=? WHERE id=?", (time.time(), run["task_id"]))
            event(c, "blocked", run["task_id"], run["id"], reason="uncertain_runner_state")


def tick(state):
    try:
        guard = Lock(state / "dispatch.lock")
    except HubError:
        return {"busy": True, "dispatched": []}
    launched = []
    with guard:
        reconcile(state)
        while True:
            with transaction(state) as c:
                if not setting(c, "dispatch_enabled"):
                    break
                cfg = setting(c, "config")
                active = c.execute("SELECT t.spec FROM runs r JOIN tasks t ON t.id=r.task_id WHERE r.status IN ('starting','running') OR (r.status='blocked' AND r.protected=1)").fetchall()
                if len(active) >= cfg["global_limit"]:
                    break
                counts = {p: sum(json.loads(r[0])["provider"] == p for r in active) for p in CAPS}
                held = [r[0] for r in c.execute("SELECT root FROM claims")]
                selected = None
                for row in c.execute("SELECT * FROM tasks WHERE status='queued' ORDER BY priority DESC,created_at,id"):
                    spec = json.loads(row["spec"])
                    if counts[spec["provider"]] >= cfg["providers"][spec["provider"]]["limit"]:
                        continue
                    if any(c.execute("SELECT status FROM tasks WHERE id=?", (d,)).fetchone()[0] != "accepted" for d in spec["dependencies"]):
                        continue
                    if any(overlap(a, b) for a in spec["claims"] for b in held):
                        continue
                    selected = spec
                    break
                if selected is None:
                    break
                ident, nonce, now = "run-" + uuid.uuid4().hex, uuid.uuid4().hex, time.time()
                folder = state / "runs" / ident
                c.execute("INSERT INTO runs VALUES(?,?,?,?,?,?,?,?,?,?)", (ident, selected["id"], "starting", nonce, str(folder), now, now, "[]", int(selected["protected"]), None))
                c.executemany("INSERT INTO claims VALUES(?,?)", [(ident, x) for x in selected["claims"]])
                c.execute("UPDATE tasks SET status='starting',reason='',run_id=?,updated_at=? WHERE id=?", (ident, now, selected["id"]))
                event(c, "reserved", selected["id"], ident)
            try:
                folder.mkdir()
                (folder / "scratch").mkdir()
                atomic(folder / ".dev-hub-owner.json", {"format": "cx.dev-hub.run-owner/1", "run_id": ident, "nonce": nonce}, once=True)
                atomic(folder / "manifest.json", {"run_id": ident, "nonce": nonce, "task": selected}, once=True)
                (folder / "prompt.txt").write_text(selected["prompt"], encoding="utf-8")
                detach(internal(state, "_runner", ident, nonce))
                launched.append(ident)
            except OSError:
                # A committed reservation is never automatically relaunched.
                with transaction(state) as c:
                    c.execute("UPDATE tasks SET reason='runner_launch_uncertain' WHERE id=?", (selected["id"],))
        return {"busy": False, "dispatched": launched}


def runner(state, ident, nonce):
    with connect(state, True) as c:
        run = dict(c.execute("SELECT * FROM runs WHERE id=? AND nonce=?", (ident, nonce)).fetchone() or {})
    if not run:
        raise HubError("unknown run reservation")
    folder = run_folder(state, run)
    with Lock(folder / "runner.lock"):
        if (folder / "launch.json").exists() or (folder / "receipt.json").exists():
            return {"launched": False}
        manifest = load(folder / "manifest.json")
        if manifest["nonce"] != nonce or manifest["run_id"] != ident:
            raise HubError("manifest mismatch")
        spec = manifest["task"]
        atomic(folder / "launch.json", {"nonce": nonce, "run_id": ident, "at": time.time()}, once=True)
        result = dict(format="cx.dev-hub.receipt/1", run_id=ident, nonce=nonce,
                      status="blocked", reason="precondition", exit_code=None, artifacts=[], logs=[])
        child = None
        try:
            if not Path(spec["cwd"]).is_dir() or Path(spec["cwd"]).resolve() != Path(spec["cwd"]):
                raise HubError("cwd_changed")
            for p, expected in spec["input_hashes"].items():
                if file_hash(Path(p))["sha256"] != expected:
                    raise HubError("input_hash_changed")
            if spec["source_revision"]:
                if not spec["git_executable"]:
                    raise HubError("git_not_configured")
                git = subprocess.run([spec["git_executable"], "-C", spec["worktree"], "rev-parse", "HEAD"], stdin=subprocess.DEVNULL, capture_output=True, timeout=3)
                if git.returncode or git.stdout.decode().strip() != spec["source_revision"]:
                    raise HubError("source_revision_changed")
            scratch = str(folder / "scratch")
            replace = lambda s: s.replace("{scratch}", scratch).replace("{run_dir}", str(folder))
            if spec["provider"] == "direct":
                argv = [replace(x) for x in spec["argv"]]
            elif spec["provider"] == "codex-luna":
                argv = [spec["executable"], "--no-daemon", "-a", "never", "exec", "--ignore-user-config", "--no-subagents", "--model", spec["model"], "--sandbox", "workspace-write", "--skip-git-repo-check", "--cd", spec["cwd"], "--json", "-"]
            else:
                argv = [spec["executable"], "--print", spec["prompt"], "--model", spec["model"], "--mode", "auto", "--sandbox", "--no-server", "--output-format", "stream-json", "--print-timeout", "0"]
            env = dict(os.environ, GIT_TERMINAL_PROMPT="0", CX_DEV_HUB_RUN_ID=ident,
                       CX_DEV_HUB_RUN_DIR=str(folder), CX_DEV_HUB_SCRATCH=scratch)
            with (folder / "stdout.log").open("xb") as stdout, (folder / "stderr.log").open("xb") as stderr, (folder / "prompt.txt").open("rb") as stdin:
                child = subprocess.Popen(argv, cwd=spec["cwd"], env=env, stdin=(subprocess.DEVNULL if spec["provider"] in ("agy-hydrogen", "agy-neon") else stdin), stdout=stdout, stderr=stderr, close_fds=True)
                try:
                    with transaction(state) as c:
                        c.execute("UPDATE runs SET status='running',updated_at=? WHERE id=?", (time.time(), ident))
                        c.execute("UPDATE tasks SET status='running',updated_at=? WHERE id=?", (time.time(), spec["id"]))
                        event(c, "running", spec["id"], ident)
                except (HubError, sqlite3.Error):
                    pass  # Reservation and runner lock still own this child.
                next_heartbeat = 0.0
                while child.poll() is None:
                    if time.monotonic() >= next_heartbeat:
                        now = time.time()
                        atomic(folder / "heartbeat.json", {"run_id": ident, "nonce": nonce, "at": now})
                        try:
                            with transaction(state) as c:
                                c.execute("UPDATE runs SET updated_at=? WHERE id=?", (now, ident))
                        except (HubError, sqlite3.OperationalError):
                            pass  # The OS runner lock remains the liveness authority.
                        next_heartbeat = time.monotonic() + 1.0
                    time.sleep(0.05)
                result["exit_code"] = child.returncode
            result["logs"] = [file_hash(folder / x) for x in ("stdout.log", "stderr.log")]
            output = b""
            for name in ("stdout.log", "stderr.log"):
                if (folder / name).stat().st_size > 4 * 1024 * 1024:
                    raise HubError("output_requires_manual_review")
                output += (folder / name).read_bytes()
            if child.returncode:
                result.update(status="failed", reason="provider_exit")
            elif spec["provider"] != "direct" and not output.strip():
                result.update(status="failed", reason="empty_provider_output")
            else:
                result.update(agent_completion(spec["provider"], output))
                artifacts = []
                for name in spec["artifacts"]:
                    path = Path(replace(name))
                    if not path.is_absolute():
                        path = Path(spec["cwd"]) / path
                    if path.is_symlink() or path.resolve() != path:
                        raise HubError("artifact_path_changed")
                    artifacts.append(file_hash(path))
                result.update(status="candidate", reason="awaiting_review", artifacts=artifacts,
                              protected=spec["protected"])
        except (OSError, ValueError, subprocess.SubprocessError) as exc:
            result.update(status="failed" if isinstance(exc, FileNotFoundError) else "blocked",
                          reason="artifact_missing" if isinstance(exc, FileNotFoundError) else str(exc)[:100])
        if child is not None and child.poll() is None:
            child.wait()  # Never publish an exit receipt while our child still runs.
        result["finished_at"] = time.time()
        atomic(folder / "receipt.json", result, once=True)
        finish(state, run, result)
    return {"run_id": ident, "status": result["status"]}


def review(state, task_id, decision, reason):
    if not reason.strip() or len(reason) > 2000:
        raise HubError("review requires a bounded nonempty reason")
    with connect(state, True) as c:
        task = c.execute("SELECT * FROM tasks WHERE id=?", (task_id,)).fetchone()
        if not task or task["status"] != "candidate":
            raise HubError("only a candidate can be reviewed")
        run = dict(c.execute("SELECT * FROM runs WHERE id=?", (task["run_id"],)).fetchone())
    folder = run_folder(state, run)
    with brief_lock(state / "run-state.lock"):
        if decision == "accept":
            receipt = load(folder / "receipt.json")
            if not run["receipt_sha"] or receipt_proof(state, run, receipt) != run["receipt_sha"] or receipt["artifacts"] != json.loads(run["artifacts"]):
                raise HubError("candidate receipt changed after completion")
            for value in [*receipt["artifacts"], *receipt["logs"]]:
                if file_hash(Path(value["path"])) != value:
                    raise HubError("candidate_artifact_or_log_changed")
        status = "accepted" if decision == "accept" else "rejected"
        with transaction(state, guard=False) as c:
            current = c.execute("SELECT status,run_id FROM tasks WHERE id=?", (task_id,)).fetchone()
            if current[:] != ("candidate", run["id"]):
                raise HubError("candidate changed during review")
            c.execute("UPDATE tasks SET status=?,reason=?,updated_at=? WHERE id=?", (status, reason, time.time(), task_id))
            c.execute("UPDATE runs SET status=?,updated_at=? WHERE id=?", (status, time.time(), run["id"]))
            c.execute("DELETE FROM claims WHERE run_id=?", (run["id"],))
            event(c, status, task_id, run["id"], reason=reason)
    return {"id": task_id, "status": status, "run_id": run["id"]}


def status(state):
    with connect(state, True) as c:
        cfg = setting(c, "config")
        tasks, runs = [], []
        states = {r[0]: r[1] for r in c.execute("SELECT id,status FROM tasks")}
        for row in c.execute("SELECT * FROM tasks ORDER BY created_at LIMIT 1000"):
            spec = json.loads(row["spec"])
            task = {k: spec[k] for k in ("id", "title", "description", "provider", "model", "cwd", "worktree", "roadmap_tags", "dependencies", "priority", "prompt_sha256")}
            task.update(status=row["status"], reason=row["reason"], run_id=row["run_id"], updated_at=row["updated_at"])
            if task["status"] == "queued" and any(states[d] != "accepted" for d in task["dependencies"]):
                task["blocked_reason"] = "dependencies_not_accepted"
            tasks.append(task)
        for row in c.execute("SELECT * FROM runs ORDER BY created_at DESC LIMIT 1000"):
            value = dict(row)
            value.pop("nonce")
            value["artifacts"] = json.loads(value["artifacts"])
            value["protected"] = bool(value["protected"])
            value["log_path"] = str(Path(value["work_dir"]) / "stdout.log")
            value["heartbeat_path"] = str(Path(value["work_dir"]) / "heartbeat.json")
            value["receipt_path"] = str(Path(value["work_dir"]) / "receipt.json")
            runs.append(value)
        counts = {s: states_count for s, states_count in c.execute("SELECT status,count(*) FROM tasks GROUP BY status")}
        summary = {s: counts.get(s, 0) for s in STATES}
        summary["ready"] = sum(t["status"] == "queued" and not t.get("blocked_reason") for t in tasks)
        providers = {p: {"limit": cfg["providers"][p]["limit"], "active": 0} for p in CAPS}
        for row in c.execute("SELECT t.spec FROM runs r JOIN tasks t ON t.id=r.task_id WHERE r.status IN ('starting','running') OR (r.status='blocked' AND r.protected=1)"):
            providers[json.loads(row[0])["provider"]]["active"] += 1
        return {"state_dir": str(state), "tasks": tasks, "runs": runs, "summary": summary,
                "providers": providers, "global_limit": cfg["global_limit"],
                "dispatch_enabled": setting(c, "dispatch_enabled"),
                "scheduler": (json.loads(row[0]) if (row := c.execute("SELECT value FROM settings WHERE key='scheduler'").fetchone()) else {}),
                "last_event_id": c.execute("SELECT coalesce(max(id),0) FROM events").fetchone()[0]}


def transient(exc):
    return ((isinstance(exc, HubError) and str(exc) == "lock_busy") or
            (isinstance(exc, sqlite3.OperationalError) and any(x in str(exc).lower() for x in ("locked", "busy"))))


def daemon(state):
    with Lock(state / "daemon.lock"):
        while True:
            last_error = None
            try:
                with connect(state, True) as c:
                    if setting(c, "shutdown"):
                        return {"stopped": True}
                tick(state)
            except (HubError, sqlite3.OperationalError) as exc:
                if not transient(exc):
                    raise
                last_error = "state_busy_deferred"
            heartbeat = {"heartbeat_at": time.time(), "last_error": last_error}
            atomic(state / "scheduler.json", heartbeat)
            try:
                with transaction(state) as c:
                    put_setting(c, "scheduler", heartbeat)
            except (HubError, sqlite3.OperationalError) as exc:
                if not transient(exc):
                    raise
            time.sleep(0.1)


def gc_command(state, action, path, retention):
    module_path = Path(__file__).with_name("dev_hub_gc.py")
    if not module_path.is_file():
        raise HubError("gc_module_unavailable")
    spec = importlib.util.spec_from_file_location("dev_hub_gc", module_path)
    mod = importlib.util.module_from_spec(spec)
    sys.modules[spec.name] = mod
    spec.loader.exec_module(mod)
    # Planning is an observation. Apply rechecks the exact plan against the
    # then-current registration under locks before any filesystem mutation.
    guarded = action == "apply"
    with (brief_lock(state / "dispatch.lock") if guarded else contextlib.nullcontext()), \
         (brief_lock(state / "run-state.lock") if guarded else contextlib.nullcontext()):
      with connect(state, True) as c:
        runs = []
        for row in c.execute("SELECT * FROM runs"):
            value = dict(row)
            value["artifacts"] = json.loads(value["artifacts"])
            value["protected"] = bool(value["protected"])
            runs.append(value)
      if action == "plan":
          result = mod.plan(state, runs, time.time(), retention)
      else:
          plan = load(path)
          if plan.get("format") == FORMAT and isinstance(plan.get("gc"), dict):
              plan = plan["gc"]
          result = mod.apply(state, plan, runs)
      return {"gc": result}


def main(argv=None):
    class Parser(argparse.ArgumentParser):
        def error(self, message):
            raise HubError("invalid arguments: " + message)
    parser = Parser(description=__doc__)
    parser.add_argument("--state-dir", required=True)
    subs = parser.add_subparsers(dest="verb", required=True)
    p = subs.add_parser("init"); p.add_argument("--config", type=Path)
    p = subs.add_parser("enqueue"); p.add_argument("--file", type=Path, required=True)
    subs.add_parser("status")
    p = subs.add_parser("events"); p.add_argument("--after", type=int, default=0)
    for name in ("start", "stop", "shutdown", "tick", "_daemon"):
        subs.add_parser(name)
    p = subs.add_parser("_runner"); p.add_argument("id"); p.add_argument("nonce")
    p = subs.add_parser("review"); p.add_argument("id"); p.add_argument("--decision", choices=("accept", "reject"), required=True); p.add_argument("--reason", required=True)
    p = subs.add_parser("gc"); g = p.add_subparsers(dest="action", required=True)
    q = g.add_parser("plan"); q.add_argument("--retention-seconds", type=float, default=86400)
    q = g.add_parser("apply"); q.add_argument("file", type=Path)
    command = "arguments"
    try:
        args = parser.parse_args(argv)
        command = args.verb
        state = state_path(args.state_dir)
        if args.verb == "init":
            result = init(state, load(args.config) if args.config else None)
        elif args.verb == "enqueue":
            result = enqueue(state, load(args.file))
        elif args.verb == "status":
            result = status(state)
        elif args.verb == "events":
            if args.after < 0 or args.after > 2**63 - 1:
                raise HubError("invalid event cursor")
            with connect(state, True) as c:
                rows = [dict(r) for r in c.execute("SELECT * FROM events WHERE id>? ORDER BY id LIMIT 200", (args.after,))]
                for row in rows:
                    row["data"] = json.loads(row["data"])
                result = {"events": rows, "last_event_id": rows[-1]["id"] if rows else args.after}
        elif args.verb == "tick":
            result = tick(state)
        elif args.verb in ("start", "stop", "shutdown"):
            with transaction(state) as c:
                if args.verb in ("start", "stop"):
                    put_setting(c, "dispatch_enabled", args.verb == "start")
                if args.verb in ("start", "shutdown"):
                    put_setting(c, "shutdown", args.verb == "shutdown")
                event(c, args.verb)
            if args.verb == "start" and not locked(state / "daemon.lock"):
                detach(internal(state, "_daemon"))
            result = {"requested": args.verb}
        elif args.verb == "review":
            result = review(state, args.id, args.decision, args.reason)
        elif args.verb == "gc":
            result = gc_command(state, args.action, getattr(args, "file", None), getattr(args, "retention_seconds", 86400))
        elif args.verb == "_runner":
            result = runner(state, args.id, args.nonce)
        else:
            result = daemon(state)
        print(json.dumps(dict(format=FORMAT, ok=True, command=args.verb, **result), ensure_ascii=False))
        return 0
    except (ValueError, OSError, sqlite3.Error, KeyError, TypeError) as exc:
        print(json.dumps({"format": FORMAT, "ok": False, "command": command,
                          "error": {"code": "hub", "message": str(exc)[:240]}}))
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
