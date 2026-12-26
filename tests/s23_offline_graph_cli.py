#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Actual local offline dependency resolution and selected package action graph."""
import argparse
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import time

from s01_native_first_dogfood_cli import absolute, exec_receipts, FORBIDDEN
from s23_offline_graph_observe import graph_observation, lock_observation, blocked_graph


def offline_trace(raw, cx, root):
    rows = exec_receipts(raw)
    assert rows and absolute(rows[0]["exe"], root) == cx, rows
    # Graph/lock operations never compile, link, execute target code, or
    # fetch packages. Only this actual CX process is needed in local scope.
    assert len(rows) == 1, rows
    assert not FORBIDDEN.search(Path(rows[0]["exe"]).name)
    assert "--offline" in rows[0]["argv"], rows
    assert not any("connect(" in line and ("AF_INET" in line or "AF_INET6" in line)
                   for line in raw.splitlines()), raw


def error_report(result, code, text):
    assert result.returncode != 0, result
    error = json.loads(result.stdout)
    assert error["error"]["code"] == code and text in json.dumps(error["error"]), error
    return error


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--cx", type=Path, required=True)
    p.add_argument("--cxc", type=Path)
    p.add_argument("--work", type=Path)
    p.add_argument("--receipts", type=Path)
    p.add_argument("--strace", default="strace")
    args = p.parse_args()
    cx = args.cx.resolve()
    fixture = Path(__file__).resolve().parent / "fixtures/s23-offline-graph"
    receipts = args.receipts.resolve() if args.receipts else None
    if receipts:
        receipts.mkdir(parents=True, exist_ok=True)
    if args.work:
        args.work.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="s23-offline-graph-", dir=args.work) as tmp:
        root = Path(tmp).resolve()
        shutil.copytree(fixture, root, dirs_exist_ok=True)
        lock = root / "cx.lock"
        env = {**os.environ, "CX_INDEX": str(root / "empty-index"), "CX_SOURCE_ROOT": str(root / "empty-index/sources"),
               "NO_COLOR": "1", "LC_ALL": "C"}
        if args.cxc:
            env["CX_CXC"] = str(args.cxc.resolve())
        actions = []
        started = time.monotonic()

        def call(label, argv, success=True):
            begin = time.monotonic()
            trace = root / (label + ".exec")
            result = subprocess.run([args.strace, "-f", "-e", "trace=execve,connect", "-s", "16384", "-o", str(trace),
                                     str(cx), "--json", *argv, "--offline"], cwd=root, env=env,
                                    text=True, capture_output=True, timeout=120)
            assert (result.returncode == 0 if success else result.returncode != 0), (label, result)
            raw = trace.read_text()
            offline_trace(raw, cx, root)
            if receipts:
                for suffix,content in ((".exec",raw),(".stdout",result.stdout),(".stderr",result.stderr),(".exit",str(result.returncode))):
                    (receipts / (label + suffix)).write_text(content)
            actions.append({"step": label, "cxInvocations": 1, "compilerInvocations": 0,
                            "nativeLinks": 0, "targetExecutions": 0, "elapsedSeconds": time.monotonic()-begin})
            assert not any(path.suffix in (".o",".obj",".exe",".a") for path in root.rglob("*") if path.is_file())
            return result

        def plan(label, dev=False, locked=False):
            argv = ["project", "plan", "-p", "app"]
            if dev:
                argv.append("--dev")
            if locked:
                argv.append("--locked")
            data = json.loads(call(label, argv).stdout)
            assert data["format"] == "cx-plan/1" and data["status"] == "planned", data
            return graph_observation(data, dev, locked)

        initial = plan("production-plan")
        development = plan("development-plan", dev=True)
        missing = call("missing-lock", ["project","plan","-p","app","--locked"], False)
        failures = {"missing-lock": error_report(missing, "locked", "missing lock")}
        assert not lock.exists()

        call("production-lock", ["lock","-p","app"])
        prod_key, _ = lock_observation(json.loads(lock.read_text()))
        call("development-lock", ["lock","-p","app","--dev"])
        exact_lock = lock.read_bytes()
        entries = json.loads(exact_lock)
        prod_key, prod_entry = lock_observation(entries)
        dev_key, dev_entry = lock_observation(entries, dev=True)
        assert prod_key != dev_key
        locked_prod = plan("locked-production-plan", locked=True)
        locked_dev = plan("locked-development-plan", dev=True, locked=True)
        assert locked_prod["request"] == prod_key and locked_dev["request"] == dev_key
        tree = json.loads(call("actual-tree", ["pkg","tree","-p","app","--locked"]).stdout)
        assert tree["format"] == "cx-dependencies/1" and tree["status"] == "resolved"
        tree_graph = graph_observation(tree, locked=True)
        why = json.loads(call("actual-why", ["pkg","why","core","-p","app","--locked"]).stdout)
        assert {tuple(path) for path in why["paths"]} == {("app","left","core"),("app","right","core")}
        assert not why["truncated"]
        graph_observation(why, locked=True)
        call("package-only-sync", ["sync","-p","app","--locked"])
        assert lock.read_bytes() == exact_lock

        app = root/"app/cx.toml"
        core = root/"local/core/cx.toml"
        original_app, original_core = app.read_bytes(), core.read_bytes()
        restore = {}
        # Locally supplied versions are real authored package declarations;
        # exact and caret constraints converge on only one actual node.
        core.write_bytes(original_core.replace(b'1.3.0', b'1.4.0'))
        failed = call("pin-conflict", ["project","plan","-p","app"], False)
        failures["pin-conflict"] = error_report(failed,"version","1.3.0")
        assert lock.read_bytes() == exact_lock
        core.write_bytes(original_core)
        restore["pin-conflict"] = plan("pin-restored", locked=True)

        core.write_bytes(original_core + b'\n[dependencies]\nleft = "workspace"\n')
        failed = call("dependency-cycle", ["project","plan","-p","app"], False)
        failures["dependency-cycle"] = error_report(failed,"cycle","dependency cycle")
        assert lock.read_bytes() == exact_lock
        core.write_bytes(original_core)
        restore["dependency-cycle"] = plan("cycle-restored", locked=True)

        app.write_bytes(original_app.replace(b'left = "workspace"', b'absent = "workspace"'))
        failed = call("unknown-member", ["project","plan","-p","app"], False)
        failures["unknown-member"] = error_report(failed,"member","absent")
        assert lock.read_bytes() == exact_lock
        app.write_bytes(original_app)
        restore["unknown-member"] = plan("member-restored", locked=True)

        # A task-owned genuinely empty offline index is an actual unavailable
        # release source, not a fabricated selected remote/cache package.
        app.write_bytes(original_app.replace(b'left = "workspace"',
                        b'left = "workspace"\nmissing-release = "^1.0.0"'))
        failed = call("offline-missing-release", ["project","plan","-p","app"], False)
        blocked = json.loads(failed.stdout)
        failures["offline-missing-release"] = blocked_graph(blocked)
        assert "missing-release" in json.dumps(blocked["blockers"])
        assert blocked["resolverWork"]["indexReads"] == 1 and blocked["resolverWork"]["candidateChecks"] == 0
        assert lock.read_bytes() == exact_lock
        app.write_bytes(original_app)
        restore["offline-missing-release"] = plan("offline-restored", locked=True)

        app.write_bytes(original_app.replace(b'0.1.0', b'0.1.1'))
        failed = call("stale-lock-context", ["project","plan","-p","app","--locked"], False)
        failures["stale-lock-context"] = error_report(failed,"locked","stale")
        assert lock.read_bytes() == exact_lock
        app.write_bytes(original_app)
        restore["stale-lock-context"] = plan("lock-restored", locked=True)

        # Mutate a real lock only as a controlled rejection, retain it until
        # the producer rejects, then restore the exact accepted original.
        corrupt = json.loads(exact_lock)
        corrupt["requests"][prod_key]["packages"]["app"]["edges"]["dependencies"].append("nonexistent")
        lock.write_text(json.dumps(corrupt))
        invalid = lock.read_bytes()
        failed = call("invalid-lock-edge", ["project","plan","-p","app","--locked"], False)
        failures["invalid-lock-edge"] = error_report(failed,"lock","edge")
        assert lock.read_bytes() == invalid
        lock.write_bytes(exact_lock)
        restore["invalid-lock-edge"] = plan("lock-edge-restored", locked=True)
        assert lock.read_bytes() == exact_lock

        result = {"production":initial,"development":development,"lockedProduction":locked_prod,
                  "lockedDevelopment":locked_dev,"tree":tree_graph,"whyPaths":why["paths"],
                  "lockContexts":{"production":prod_key,"development":dev_key,"packageOnly":True},
                  "refusals":failures,"restored":restore,"elapsedSeconds":time.monotonic()-started,
                  "observedWork":{"steps":actions,**{k:sum(row[k] for row in actions)
                    for k in ("cxInvocations","compilerInvocations","nativeLinks","targetExecutions")}}}
        if receipts:
            (receipts/"observation.json").write_text(json.dumps(result,indent=2))
        print(json.dumps(result,ensure_ascii=False))


if __name__ == "__main__":
    main()
