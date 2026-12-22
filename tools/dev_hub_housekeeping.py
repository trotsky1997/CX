#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Independent GC policy worker. Defaults: 300s interval, 86400s retention, plan only.

configure --auto-apply explicitly enables applying each newly generated exact
plan. start detaches; stop is cooperative after the current cycle. status reads
cached metadata. No database, workspace scan, arbitrary command or saved-PID kill.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import math
import os
from pathlib import Path
import re
import secrets
import subprocess
import sys
import time

FORMAT = "cx.dev-hub.housekeeping/1"
MAX_OUTPUT = 8 * 1024 * 1024
METADATA_RETRY_SECONDS = 0.4


class PolicyError(ValueError):
    pass


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def write(path, value, *, once=False, raw=None):
    data = raw if raw is not None else (json.dumps(value, ensure_ascii=False, sort_keys=True) + "\n").encode()
    if once:
        descriptor = os.open(path, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600)
        with os.fdopen(descriptor, "wb") as stream:
            stream.write(data)
            stream.flush()
            os.fsync(stream.fileno())
    else:
        temp = path.with_name(path.name + "." + secrets.token_hex(8) + ".tmp")
        write(temp, None, once=True, raw=data)
        deadline = time.monotonic() + METADATA_RETRY_SECONDS
        while True:
            try:
                os.replace(temp, path)
                break
            except OSError as error:
                # A short-lived Windows reader can deny rename/delete sharing.
                # Keep the old target intact; do not change permissions or
                # reinterpret a persistent access failure as success.
                remaining = deadline - time.monotonic()
                if (os.name != "nt" or getattr(error, "winerror", None) not in {5, 32, 33}
                        or remaining <= 0):
                    raise
                time.sleep(min(0.025, remaining))


def read(path, limit=MAX_OUTPUT):
    if path.is_symlink() or path.stat().st_size > limit:
        raise PolicyError("linked or oversized housekeeping input")
    return json.loads(path.read_bytes())


def root(state):
    state = Path(state).absolute()
    if state.is_symlink() or getattr(state, "is_junction", lambda: False)():
        raise PolicyError("state must not be a link")
    state.mkdir(parents=True, exist_ok=True)
    state = state.resolve()
    home = state / "housekeeping"
    for path in (home, home / "cycles"):
        if path.is_symlink() or getattr(path, "is_junction", lambda: False)():
            raise PolicyError("housekeeping paths must not be links")
        path.mkdir(exist_ok=True)
    return state, home


class Lock:
    def __init__(self, path):
        self.stream = path.open("a+b")
        if self.stream.seek(0, 2) == 0:
            self.stream.write(b"0")
            self.stream.flush()
        self.stream.seek(0)
        try:
            if os.name == "nt":
                import msvcrt
                msvcrt.locking(self.stream.fileno(), msvcrt.LK_NBLCK, 1)
            else:
                import fcntl
                fcntl.flock(self.stream, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except OSError:
            self.stream.close()
            raise PolicyError("worker_busy")

    def __enter__(self):
        return self

    def __exit__(self, *args):
        if os.name == "nt":
            import msvcrt
            self.stream.seek(0)
            msvcrt.locking(self.stream.fileno(), msvcrt.LK_UNLCK, 1)
        self.stream.close()


def validate(policy):
    required = {"interval_seconds", "retention_seconds", "auto_apply", "hub_cli", "python"}
    if not isinstance(policy, dict) or set(policy) != required:
        raise PolicyError("invalid housekeeping policy fields")
    for key in ("interval_seconds", "retention_seconds"):
        value = policy[key]
        if type(value) not in (int, float) or not math.isfinite(value) or value <= 0:
            raise PolicyError(key + " must be positive and finite")
    if type(policy["auto_apply"]) is not bool:
        raise PolicyError("auto_apply must be boolean")
    result = dict(policy)
    for key in ("hub_cli", "python"):
        if not isinstance(policy[key], str) or not Path(policy[key]).is_absolute():
            raise PolicyError(key + " must be an absolute local file")
        path = Path(policy[key])
        if (key == "hub_cli" and path.is_symlink()) or not path.resolve().is_file():
            raise PolicyError(key + " must be a regular local file")
        result[key] = str(path.resolve())
    return result


def policy_for(home):
    return validate(read(home / "policy.json", 8192))


def gc_member(raw):
    """Return decoded envelope and the exact UTF-8 bytes of its gc member."""
    text = raw.decode("utf-8")
    duplicates = []
    def pairs(rows):
        result = {}
        for key, value in rows:
            if key in result:
                duplicates.append(key)
            result[key] = value
        return result
    value = json.loads(text, object_pairs_hook=pairs)
    if duplicates or not isinstance(value, dict):
        raise PolicyError("invalid or duplicate CLI JSON fields")
    decoder = json.JSONDecoder()
    pos = len(text) - len(text.lstrip()) + 1
    while pos < len(text):
        while pos < len(text) and text[pos].isspace(): pos += 1
        if text[pos] == "}": break
        key, pos = decoder.raw_decode(text, pos)
        while text[pos].isspace(): pos += 1
        if text[pos] != ":": raise PolicyError("invalid CLI envelope")
        pos += 1
        while text[pos].isspace(): pos += 1
        start = pos
        member, pos = decoder.raw_decode(text, pos)
        if key == "gc":
            return value, text[start:pos].encode("utf-8")
        while pos < len(text) and text[pos].isspace(): pos += 1
        if text[pos] == ",": pos += 1
    return value, None


def heartbeat(home, phase, cycle=None):
    write(home / "heartbeat.json", {"format": FORMAT, "at": time.time(), "pid": os.getpid(),
                                     "phase": phase, "cycle": cycle})


def latest(home, result):
    summary = {key: value for key, value in result.items() if key not in {"records", "residual"}}
    summary["residual_count"] = len(result.get("residual", []))
    if result.get("finished_at"):
        summary["receipt_path"] = str(Path(result["work_dir"]) / "receipt.json")
    write(home / "latest.json", summary)


def invoke(state, home, directory, policy, label, tail):
    argv = [policy["python"], policy["hub_cli"], "--state-dir", str(state), "gc", *tail]
    out_path, err_path = directory / (label + ".stdout.log"), directory / (label + ".stderr.log")
    start = time.time()
    with out_path.open("xb") as out, err_path.open("xb") as err:
        child = subprocess.Popen(argv, stdin=subprocess.DEVNULL, stdout=out, stderr=err,
                                 shell=False, close_fds=True, cwd=Path(policy["hub_cli"]).parent.parent)
        while child.poll() is None:
            heartbeat(home, label, directory.name)
            time.sleep(0.2)  # Only this independent worker waits. stop never kills GC.
    row = {"argv": argv, "exit_code": child.returncode, "started_at": start,
           "finished_at": time.time(), "stdout": str(out_path), "stderr": str(err_path),
           "stdout_sha256": sha(out_path), "stderr_sha256": sha(err_path)}
    write(directory / (label + ".command.json"), row, once=True)
    if out_path.stat().st_size > MAX_OUTPUT:
        raise PolicyError("CLI output exceeded the bound")
    raw = out_path.read_bytes()
    try:
        envelope, member = gc_member(raw)
    except (ValueError, UnicodeError, IndexError):
        raise PolicyError("invalid_cli_json")
    message = envelope.get("error", {})
    busy = (envelope.get("busy") is True or isinstance(message, dict)
            and (message.get("code") == "lock_busy" or message.get("message") == "lock_busy"))
    if busy:
        return row, "skipped", None, None
    if child.returncode or envelope.get("ok") is not True or not isinstance(member, bytes):
        raise PolicyError("main_gc_failed")
    result = json.loads(member)
    if not isinstance(result, dict): raise PolicyError("invalid_gc_result")
    return row, "ok", result, member


def cycle(state, home, policy):
    identity = time.strftime("%Y%m%dT%H%M%S", time.gmtime()) + "-" + secrets.token_hex(8)
    directory = home / "cycles" / identity
    directory.mkdir()
    started = time.time()
    result = {"format": FORMAT, "id": identity, "status": "planning", "started_at": started,
              "auto_apply": policy["auto_apply"], "records": [], "reclaimed_bytes": 0,
              "work_dir": str(directory), "main_cli_sha256": sha(Path(policy["hub_cli"]))}
    write(directory / "policy.json", policy, once=True)
    latest(home, result)
    try:
        row, disposition, plan, raw = invoke(state, home, directory, policy, "plan",
                                           ["plan", "--retention-seconds", str(policy["retention_seconds"])])
        result["records"].append(row)
        if disposition == "skipped":
            result.update(status="skipped", reason="main_lock_busy")
        else:
            if (plan.get("format") != "cx.dev-hub.gc-plan/1"
                    or not isinstance(plan.get("state_dir"), str)
                    or Path(plan["state_dir"]).resolve() != state
                    or not re.fullmatch(r"[0-9a-f]{64}", str(plan.get("plan_id", "")))):
                raise PolicyError("invalid_or_foreign_gc_plan")
            plan_path = directory / "plan.json"
            write(plan_path, None, once=True, raw=raw)
            result.update(status="planned", plan_path=str(plan_path), plan_sha256=sha(plan_path),
                          plan_id=plan["plan_id"])
            if policy["auto_apply"]:
                result["status"] = "applying"
                latest(home, result)
                if sha(plan_path) != result["plan_sha256"]:
                    raise PolicyError("plan_changed")
                row, disposition, applied, apply_raw = invoke(state, home, directory, policy, "apply",
                                                            ["apply", str(plan_path)])
                result["records"].append(row)
                if disposition == "skipped":
                    result.update(status="skipped", reason="main_lock_busy_before_apply")
                else:
                    if applied.get("format") != "cx.dev-hub.gc-apply/1" or applied.get("plan_id") != plan["plan_id"]:
                        raise PolicyError("invalid_gc_apply_result")
                    apply_path = directory / "apply.json"
                    write(apply_path, None, once=True, raw=apply_raw)
                    totals = applied.get("totals", {})
                    count = totals.get("deleted_bytes", 0) if isinstance(totals, dict) else 0
                    count = count if type(count) is int and count >= 0 else 0
                    result.update(status="applied" if applied.get("ok") is True else "partial",
                                  apply_path=str(apply_path), apply_sha256=sha(apply_path),
                                  reclaimed_bytes=count, residual=applied.get("residual", []))
    except (OSError, ValueError, subprocess.SubprocessError) as error:
        result.update(status="failed", reason=str(error)[:200])
    result.update(finished_at=time.time(), next_run=time.time() + policy["interval_seconds"])
    write(directory / "receipt.json", result, once=True)
    latest(home, result)
    return result


def status(state, home):
    latest = read(home / "latest.json") if (home / "latest.json").is_file() else None
    beat = read(home / "heartbeat.json", 8192) if (home / "heartbeat.json").is_file() else None
    fresh = bool(beat and time.time() - beat.get("at", 0) < 3 and beat.get("phase") != "stopped")
    return {"state_dir": str(state), "active_heartbeat": fresh, "heartbeat": beat,
            "stop_requested": (home / "stop.json").exists(), "last_run": latest,
            "next_run": latest.get("next_run") if latest else None,
            "reclaimed_bytes": latest.get("reclaimed_bytes", 0) if latest else 0,
            "latest_plan_path": latest.get("plan_path") if latest else None,
            "policy": read(home / "policy.json", 8192) if (home / "policy.json").is_file() else None}


def worker(state, home):
    try:
        lock = Lock(home / "worker.lock")
    except PolicyError:
        return {"busy": True}
    with lock:
        while not (home / "stop.json").exists():
            policy = policy_for(home)
            latest = read(home / "latest.json") if (home / "latest.json").is_file() else {}
            due = latest.get("next_run", 0)
            if time.time() >= due:
                cycle(state, home, policy)
            heartbeat(home, "sleeping")
            time.sleep(0.2)
        heartbeat(home, "stopped")
    return {"stopped": True}


def start(state, home):
    policy_for(home)
    (home / "stop.json").unlink(missing_ok=True)
    log = home / ("worker-" + secrets.token_hex(8) + ".log")
    argv = [sys.executable, str(Path(__file__).resolve()), "--state-dir", str(state), "_worker"]
    options = {"close_fds": True}
    if os.name == "nt":
        options["creationflags"] = subprocess.CREATE_NO_WINDOW | subprocess.CREATE_NEW_PROCESS_GROUP
    else:
        options["start_new_session"] = True
    with log.open("xb") as stream:
        subprocess.Popen(argv, stdin=subprocess.DEVNULL, stdout=stream, stderr=stream, **options)
    return {"requested": "start", "log_path": str(log)}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--state-dir", type=Path, required=True)
    sub = parser.add_subparsers(dest="command", required=True)
    configure = sub.add_parser("configure")
    configure.add_argument("--interval-seconds", type=float, default=300)
    configure.add_argument("--retention-seconds", type=float, default=86400)
    configure.add_argument("--auto-apply", action=argparse.BooleanOptionalAction, default=False)
    configure.add_argument("--hub-cli", type=Path, default=Path(__file__).with_name("dev_hub.py"))
    configure.add_argument("--python", type=Path, default=Path(sys.executable))
    for name in ("start", "stop", "status", "cycle", "_worker"): sub.add_parser(name)
    args = parser.parse_args()
    try:
        state, home = root(args.state_dir)
        if args.command == "configure":
            policy = validate({"interval_seconds": args.interval_seconds, "retention_seconds": args.retention_seconds,
                               "auto_apply": args.auto_apply, "hub_cli": str(args.hub_cli.absolute()),
                               "python": str(args.python.absolute())})
            write(home / "policy.json", policy)
            result = {"policy": policy}
        elif args.command == "start": result = start(state, home)
        elif args.command == "stop":
            write(home / "stop.json", {"at": time.time()})
            result = {"requested": "stop", "after_current_cycle": True}
        elif args.command == "status": result = status(state, home)
        elif args.command == "cycle":
            with Lock(home / "worker.lock"):
                result = {"cycle": cycle(state, home, policy_for(home))}
                heartbeat(home, "stopped")
        else: result = worker(state, home)
        print(json.dumps({"format": FORMAT, "ok": True, **result}, ensure_ascii=False))
        return 0
    except (OSError, ValueError) as error:
        print(json.dumps({"format": FORMAT, "ok": False, "error": {"code": "housekeeping", "message": str(error)[:200]}}))
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
