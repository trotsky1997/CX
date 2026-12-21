# SPDX-License-Identifier: Apache-2.0
"""Closed, source-only Lean 4.19 proof profile.

The trusted process reads freshly elaborated declarations as data and replays
them. It never imports project oleans or executes Lake code, native modules,
or commands from the manifest. No generated object survives a check.
"""
from __future__ import annotations

import json
import os
from pathlib import Path
import re
import subprocess
from tempfile import TemporaryDirectory

import runner

CHECKER = Path(__file__).resolve().with_name("Checker.lean")
NAME = re.compile(r"[A-Za-z_][A-Za-z0-9_']*(?:\.[A-Za-z_][A-Za-z0-9_']*)*")
STANDARD = {"Init", "Std"}
RESERVED = STANDARD | {"Lean", "Lake", "CXGenerated"}
NEVER = {"sorryAx", "Lean.ofReduceNat", "Lean.ofReduceBool", "Lean.trustCompiler"}
CODES = {"failed": "CXF101", "blocked": "CXF102", "unsupported": "CXF104",
         "timeout": "CXF105", "error": "CXF106"}


def _result(status, message="", axioms=()):
    errors = [] if status == "passed" else [{"code": CODES[status], "message": message[:4000]}]
    return {"status": status, "axioms": sorted(set(axioms)), "diagnostics": errors}


def _order(modules, imports):
    """A local source always owns exactly one module. Never search Lake caches."""
    visiting, done = set(), []

    def visit(name):
        if name in visiting:
            raise ValueError(f"cyclic Lean import: {name}")
        if name in done:
            return
        if name not in modules:
            raise ValueError(f"missing Lean module: {name}")
        visiting.add(name)
        for dep in imports[name]:
            if not NAME.fullmatch(dep):
                raise ValueError(f"{name}: invalid import")
            if dep.split(".")[0] in STANDARD:
                continue
            if dep == "Proofs" or dep == "CXGenerated":
                raise ValueError(f"{name}: cannot import candidate or generated module {dep}")
            visit(dep)
        visiting.remove(name)
        done.append(name)

    if "CXGenerated" in modules:
        visit("CXGenerated")
    visit("Spec")
    visit("Proofs")
    return done


def _check(root, stage, row, tools, policy, expected, untrusted):
    lean = Path(tools["lean"])
    if not lean.is_absolute() or not lean.is_file():
        return _result("error", "expected an absolute installed Lean executable")
    claim, proof = row["statement"], row["theorem"]
    if not all(NAME.fullmatch(n) for n in [claim, proof]):
        return _result("failed", "invalid Lean declaration name")
    modules = {}
    for file in sorted(stage.rglob("*.lean")):
        rel = file.relative_to(stage)
        name = ".".join(rel.with_suffix("").parts)
        if (not NAME.fullmatch(name) or len(name.split(".")) != len(rel.parts)
                or name.split(".")[0] in RESERVED or name in modules
                or file.is_symlink() or not file.is_file() or not file.resolve().is_relative_to(stage)):
            return _result("blocked", f"invalid or reserved Lean source: {rel}")
        modules[name] = file.read_bytes()
    if expected is not None:
        # Independent module, compiled before any project definitions.
        modules["CXGenerated"] = ("import Std\ndef CXGenerated.claim : Prop :=\n  "
                                  + expected + "\n").encode()
    if not {"Spec", "Proofs"} <= modules.keys():
        return _result("failed", "Spec.lean and Proofs.lean are required")

    paths = {n: n.replace(".", "/") for n in modules}
    sources = root / "sources"
    objects = root / "objects"
    objects.mkdir()
    for name, data in modules.items():
        path = sources / (paths[name] + ".lean")
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(data)
    # No ambient LEAN_PATH, ELAN_HOME, project plugins, or loader overrides.
    env = {"LEAN_NUM_THREADS": "1", "LEAN_SYSROOT": str(lean.parent.parent)}
    if os.name == "nt":
        env["SystemRoot"] = os.environ["SystemRoot"]
    limits = dict(timeout=policy.get("timeout_seconds", 120),
                  memory_mb=policy.get("memory_mb", 4096),
                  output_limit=policy.get("output_bytes", 1 << 20))

    def checker(cwd, *args):
        # No candidate search path or extension loading during replay.
        proc = runner.run([lean, "--run", CHECKER, *args], cwd, env=env, **limits)
        if proc.returncode:
            raise RuntimeError((proc.stderr or proc.stdout or "Lean verifier failed")[-2000:])
        return json.loads(proc.stdout)

    scan = checker(sources, "scan", *(p + ".lean" for p in paths.values()))
    if "imports" not in scan:
        return _result(scan["status"], scan["message"])
    imports = dict(zip(modules, scan["imports"], strict=True))
    order = _order(modules, imports)
    objects_read = []
    options = ["-DmaxHeartbeats=" + str(policy["max_heartbeats"])] if "max_heartbeats" in policy else []
    for index, name in enumerate(order):
        # The candidate may write only to a disposable directory when run
        # isolated. Previously produced imports are available read-only.
        folder = root / str(index)
        rel = paths[name]
        source = folder / (rel + ".lean")
        source.parent.mkdir(parents=True)
        source.write_bytes(modules[name])
        obj = rel + ".olean"
        proc = runner.run([lean, *options, "-o", obj, rel + ".lean"], folder,
                          env={**env, "LEAN_PATH": str(objects)}, untrusted=untrusted,
                          readonly=(objects,), **limits)
        if proc.returncode:
            log = (proc.stdout + proc.stderr).replace(str(folder), ".").strip()
            status = "timeout" if "(deterministic) timeout" in log else "failed"
            return _result(status, log or f"Lean failed on {name} ({proc.returncode})")
        generated = folder / obj
        if (not generated.is_file() or generated.is_symlink()
                or generated.resolve() != generated or generated.stat().st_size > 256 << 20):
            return _result("unsupported", f"{name}: missing or invalid elaboration output")
        target = objects / obj
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_bytes(generated.read_bytes())
        objects_read.append(obj)

    audit = checker(objects, "audit", claim, proof, "yes" if expected is not None else "no",
                    *objects_read)
    if audit["status"] != "passed":
        return _result(audit["status"], audit["message"])
    axioms = audit["axioms"]
    allowed = set(policy.get("allowed_axioms", ("propext", "Classical.choice", "Quot.sound")))
    denied = set(axioms) - (allowed - NEVER)
    if denied:
        return _result("blocked", "unapproved axioms: " + ", ".join(sorted(denied)), axioms)
    return _result("passed", axioms=axioms)


def check(stage, row, tools, policy, *, expected=None, untrusted=False):
    """Replay one obligation. expected is an independent, generated Lean Prop."""
    try:
        with runner.budget(policy.get("timeout_seconds", 120)), TemporaryDirectory() as tmp:
            return _check(Path(tmp).resolve(), Path(stage).resolve(), row, tools, policy,
                          expected, untrusted)
    except (subprocess.TimeoutExpired, runner.OutputLimitError):
        return _result("timeout", "Lean time or output budget exhausted")
    except runner.IsolationError as exc:
        return _result("blocked", str(exc))
    except (ValueError, RecursionError) as exc:
        return _result("unsupported", str(exc))
    except (OSError, RuntimeError, KeyError, TypeError) as exc:
        return _result("error", str(exc))


def check_source(spec, proof, row, tools, policy, *, expected=None, untrusted=False):
    with TemporaryDirectory() as tmp:
        stage = Path(tmp)
        (stage / "Spec.lean").write_text(spec, encoding="utf-8")
        (stage / "Proofs.lean").write_text(proof, encoding="utf-8")
        return check(stage, row, tools, policy, expected=expected, untrusted=untrusted)
