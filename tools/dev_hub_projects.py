#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Cache roadmap observations for the development hub without creating job dependencies."""
from __future__ import annotations

import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import time
import uuid
from contextlib import contextmanager

import roadmap

ID = re.compile(r"[a-z][a-z0-9_-]{0,63}\Z")
MAX_ROADMAP = 2 * 1024 * 1024


def _write(path: Path, value: dict) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    temp = path.with_name(path.name + "." + uuid.uuid4().hex + ".tmp")
    raw = (json.dumps(value, ensure_ascii=False, indent=2) + "\n").encode("utf-8")
    with temp.open("xb") as stream:
        stream.write(raw)
        stream.flush()
        os.fsync(stream.fileno())
    deadline = time.monotonic() + 0.3
    try:
        while True:
            try:
                os.replace(temp, path)
                break
            except PermissionError as exc:
                if os.name != "nt" or getattr(exc, "winerror", None) not in (5, 32, 33) or time.monotonic() >= deadline:
                    raise
                time.sleep(0.01)
    finally:
        temp.unlink(missing_ok=True)


def _root(state_dir: Path) -> Path:
    if state_dir.is_symlink():
        raise ValueError("state directory cannot be a symbolic link")
    state_dir = state_dir.resolve()
    return state_dir / "projects"


def register(state_dir: Path, project_id: str, repo: Path, title: str = "") -> dict:
    if not ID.fullmatch(project_id):
        raise ValueError("invalid project ID")
    repo = repo.resolve(strict=True)
    if not repo.is_dir():
        raise ValueError("project root must be a directory")
    if not isinstance(title, str) or len(title) > 200:
        raise ValueError("project title must contain at most 200 characters")
    config = {"format": "cx.dev-hub.project/1", "id": project_id,
              "title": title or project_id, "root": str(repo)}
    path = _root(state_dir) / project_id / "config.json"
    if path.exists() and json.loads(path.read_bytes()) != config:
        raise ValueError("project ID already registered with different configuration")
    if not path.exists():
        _write(path, config)
    return config


def observe(config: dict, git_executable: str | None = None) -> dict:
    """One bounded read-only observation; never turns a checked row into a job acceptance."""
    repo = Path(config["root"])
    result = {"format": "cx.dev-hub.project-observation/1", "project": config,
              "observed_at": time.time(), "ok": True, "roadmap": None,
              "source_revision": None, "errors": []}
    git_executable = git_executable or shutil.which("git")
    if git_executable:
        env = dict(os.environ, GIT_OPTIONAL_LOCKS="0", GIT_TERMINAL_PROMPT="0")
        try:
            call = subprocess.run([git_executable, "-C", str(repo), "rev-parse", "HEAD"],
                                  stdin=subprocess.DEVNULL, capture_output=True,
                                  timeout=5, env=env, check=False)
            value = call.stdout.decode("ascii", errors="strict").strip()
            if call.returncode or not re.fullmatch(r"[0-9a-f]{40,64}", value):
                raise ValueError("Git revision unavailable")
            result["source_revision"] = value
        except (OSError, ValueError, subprocess.TimeoutExpired) as exc:
            result["errors"].append({"code": "project.revision_unavailable", "message": str(exc)[:240]})
    else:
        result["errors"].append({"code": "project.git_unavailable", "message": "Git is unavailable"})
    path = repo / "ROADMAP.md"
    if path.exists():
        try:
            if path.is_symlink() or path.stat().st_size > MAX_ROADMAP:
                raise ValueError("roadmap is linked or exceeds the input limit")
            with path.open("rb") as stream:
                raw = stream.read(MAX_ROADMAP + 1)
            if len(raw) > MAX_ROADMAP:
                raise ValueError("roadmap exceeds the input limit")
            items = roadmap.read_roadmap(raw.decode("utf-8"), root=repo)
            data = roadmap.report(items)
            data["sha256"] = hashlib.sha256(raw).hexdigest()
            data["checked"] = sum(row["checked"] for row in data["items"])
            data["total"] = sum(row["total"] for row in data["items"])
            data["implicit_job_dependencies"] = False
            data["job_acceptance_is_separate"] = True
            result["roadmap"] = data
        except (OSError, ValueError, UnicodeError) as exc:
            result["errors"].append({"code": "project.roadmap_invalid", "message": str(exc)[:240]})
    else:
        result["roadmap_status"] = "absent"
    result["ok"] = not result["errors"]
    return result


def refresh(state_dir: Path, git_executable: str | None = None) -> dict:
    results = []
    for path in sorted(_root(state_dir).glob("*/config.json")):
        if path.is_symlink() or path.parent.is_symlink():
            raise ValueError("linked project configuration")
        config = json.loads(path.read_bytes())
        if not ID.fullmatch(config.get("id", "")) or config["id"] != path.parent.name:
            raise ValueError("project configuration identity mismatch")
        observation = observe(config, git_executable)
        _write(path.parent / "observation.json", observation)
        results.append(observation)
    return {"format": "cx.dev-hub.projects/1", "projects": results,
            "ok": all(item["ok"] for item in results)}


def cached(state_dir: Path) -> dict:
    """No Git, network or agent calls on the dashboard read path."""
    values = []
    for path in sorted(_root(state_dir).glob("*/observation.json")):
        if path.is_symlink() or path.parent.is_symlink() or path.stat().st_size > 4 * MAX_ROADMAP:
            raise ValueError("invalid cached project observation")
        values.append(json.loads(path.read_bytes()))
    return {"format": "cx.dev-hub.projects/1", "projects": values,
            "ok": all(value.get("ok", False) for value in values)}


@contextmanager
def _watch_lock(path: Path):
    path.parent.mkdir(parents=True, exist_ok=True)
    stream = path.open("a+b")
    try:
        if os.name == "nt":
            import msvcrt
            if not path.stat().st_size:
                stream.write(b"0")
                stream.flush()
            stream.seek(0)
            try:
                msvcrt.locking(stream.fileno(), msvcrt.LK_NBLCK, 1)
            except OSError as exc:
                raise BlockingIOError("project watcher already owns the lock") from exc
        else:
            import fcntl
            fcntl.flock(stream.fileno(), fcntl.LOCK_EX | fcntl.LOCK_NB)
        yield
    finally:
        stream.close()


def watch(state_dir: Path, interval: float, git_executable: str | None) -> dict:
    state_dir = state_dir.resolve()
    control = _root(state_dir) / "watch-stop"
    try:
        with _watch_lock(_root(state_dir) / "watch.lock"):
            while not control.exists():
                result = refresh(state_dir, git_executable)
                _write(_root(state_dir) / "watcher.json", {
                    "pid": os.getpid(), "updated_at": time.time(),
                    "ok": result["ok"], "projects": len(result["projects"])})
                deadline = time.monotonic() + interval
                while time.monotonic() < deadline and not control.exists():
                    time.sleep(min(0.2, max(0, deadline - time.monotonic())))
    except BlockingIOError:
        return {"ok": True, "status": "already_running"}
    except OSError as exc:
        if os.name == "nt" and getattr(exc, "winerror", None) in {32, 33}:
            return {"ok": True, "status": "already_running"}
        raise
    return {"ok": True, "status": "stopped"}


def start_watch(state_dir: Path, interval: float, git_executable: str | None) -> dict:
    state_dir = state_dir.resolve()
    path = _root(state_dir)
    path.mkdir(parents=True, exist_ok=True)
    control = path / "watch-stop"
    if control.exists():
        control.unlink()
    argv = [sys.executable, str(Path(__file__).resolve()), "--state-dir", str(state_dir),
            "watch", "--interval", str(interval)]
    if git_executable:
        argv.extend(["--git", git_executable])
    options = {"creationflags": subprocess.CREATE_NO_WINDOW | subprocess.CREATE_NEW_PROCESS_GROUP} \
        if os.name == "nt" else {"start_new_session": True}
    with (path / ("watch-" + uuid.uuid4().hex + ".log")).open("xb") as log:
        process = subprocess.Popen(argv, stdin=subprocess.DEVNULL, stdout=log, stderr=log,
                                   close_fds=True, **options)
    return {"ok": True, "status": "start_requested", "pid": process.pid,
            "interval_seconds": interval}


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--state-dir", required=True, type=Path)
    sub = parser.add_subparsers(dest="command", required=True)
    add = sub.add_parser("add")
    add.add_argument("--id", required=True)
    add.add_argument("--root", required=True, type=Path)
    add.add_argument("--title", default="")
    update = sub.add_parser("refresh")
    update.add_argument("--git")
    sub.add_parser("status")
    for name in ("start", "watch"):
        watcher = sub.add_parser(name)
        watcher.add_argument("--git")
        watcher.add_argument("--interval", type=float, default=30.0)
    sub.add_parser("stop")
    args = parser.parse_args()
    try:
        if args.command == "add":
            result = {"ok": True, "project": register(args.state_dir, args.id, args.root, args.title)}
        elif args.command == "refresh":
            result = refresh(args.state_dir, args.git)
        elif args.command in {"start", "watch"}:
            if not 0.2 <= args.interval <= 86400:
                raise ValueError("refresh interval must be between 0.2 and 86400 seconds")
            result = (start_watch if args.command == "start" else watch)(args.state_dir, args.interval, args.git)
        elif args.command == "stop":
            _write(_root(args.state_dir) / "watch-stop", {"requested_at": time.time()})
            result = {"ok": True, "status": "stop_requested"}
        else:
            result = cached(args.state_dir)
    except (OSError, ValueError, KeyError, TypeError) as exc:
        result = {"ok": False, "error": {"code": "project.invalid", "message": str(exc)[:240]}}
    sys.stdout.buffer.write((json.dumps(result, ensure_ascii=False) + "\n").encode("utf-8"))
    return 0 if result["ok"] else 1


if __name__ == "__main__":
    raise SystemExit(main())
