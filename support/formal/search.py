# SPDX-License-Identifier: Apache-2.0
"""Local, bounded CX Formal proof proposals and deterministic witness replay.

The caller owns the pinned stage and persistence. No proposal is installed,
inserted into a check cache, or treated as evidence about the C++ implementation.
"""
from __future__ import annotations

import hashlib
import json
from pathlib import Path
import re
import subprocess
from tempfile import TemporaryDirectory

import extract
import kernel
import runner

CODES = {"unknown": "CXF101", "blocked": "CXF102", "stale": "CXF103",
         "unsupported": "CXF104", "timeout": "CXF105", "error": "CXF106"}


def _failure(status, message, attempts=0):
    return dict(ok=False, status=status, attempts=attempts,
                diagnostics=[{"code": CODES[status], "message": message[:2000]}])


def _snapshot(stage):
    files = {}
    for path in sorted(stage.rglob("*")):
        runner.check_deadline()
        if path.is_symlink() or not (path.is_file() or path.is_dir()):
            raise ValueError("expected a stage of ordinary files")
        if path.is_file():
            files[path.relative_to(stage).as_posix()] = path.read_bytes()
    if not {"Spec.lean", "Proofs.lean"} <= files.keys():
        raise ValueError("missing staged proof or specification")
    return files


def _digest(files, row, policy):
    # Bind the record to the logical obligation, independent of the path of
    # the private workspace and of transient invocation options like --timeout.
    frozen = {
        "files": {key: hashlib.sha256(data).hexdigest() for key, data in files.items()},
        "obligation": {k: row.get(k) for k in ("id", "statement", "theorem", "minimum", "binding")},
        "allowed_axioms": policy.get("allowed_axioms"),
    }
    return hashlib.sha256(json.dumps(frozen, sort_keys=True, separators=(",", ":")).encode()).hexdigest()


def _templates(statement):
    # No pasted source, candidate tactic, or guessed lemma enters these strings.
    # These are proposals. Only the independent kernel replay can accept one.
    start = f"unfold {statement}\n"
    return [
        ("introduction", start + "intros\nfirst | rfl | assumption | exact True.intro "
         "| exact Nat.min_le_right _ _ | exact Nat.min_le_left _ _"),
        ("linear-arithmetic", start + "intros\nomega"),
        ("simplification", f"simp [{statement}]"),
        ("decision", start + "decide"),
    ]


def _parts(text, row):
    """Locate one explicit, top-level proof. Never drop another declaration."""
    theorem, statement = row["theorem"], row["statement"]
    if not all(kernel.NAME.fullmatch(s) for s in (theorem, statement)):
        raise ValueError("invalid Lean declaration name")
    if re.search(r"(?m)^[ \t]+(?:@\[|private\b|protected\b|theorem\b|lemma\b|def\b|"
                 r"axiom\b|opaque\b|namespace\b|end\b|section\b)", text):
        raise ValueError("indented declarations outside the proof editing profile")
    namespace, _, name = theorem.rpartition(".")
    heads = [(theorem, "import Spec\n", "")]
    if namespace:
        heads.append((name, f"import Spec\nnamespace {namespace}\n", f"end {namespace}\n"))
    hits = []
    for target, before, after in heads:
        # Indented lines belong to the proof. A new command at the left margin
        # belongs to the suffix and must survive the proposed edit unchanged.
        header = f"theorem {target} : {statement} :="
        for match in re.finditer(r"(?m)^" + re.escape(header) + r"[^\n]*(?:\n[ \t]+[^\n]*)*", text):
            prefix, suffix = text[:match.start()], text[match.end():].lstrip("\n")
            # An arbitrary surrounding module still needs isolation. Only
            # scaffold-shaped inputs are reconstructed entirely from constants.
            generated = prefix == before and suffix.rstrip("\n") == after.rstrip("\n")
            hits.append((prefix + header, suffix, generated))
    if len(hits) != 1:
        raise ValueError("expected one explicit theorem header in Proofs.lean")
    return hits[0]


def _proposal(parts, body, statement, mode):
    prefix, suffix, _ = parts
    if mode == "search":
        # A local lemma is reviewable without adding a global declaration.
        body = f"have candidate : {statement} := by\n  " + body.replace("\n", "\n  ") + "\nexact candidate"
    return prefix + " by\n  " + body.replace("\n", "\n  ") + "\n" + suffix


def _prove(stage, files, row, tools, policy, mode):
    parts = _parts(files["Proofs.lean"].decode("utf-8").replace("\r\n", "\n"), row)
    external = "candidate_text" in policy
    if external:
        source = policy["candidate_text"]
        if not isinstance(source, str) or _parts(source, row) != parts:
            return _failure("blocked", "the proposal must preserve imports and other declarations")
        proposals = [("supplied", source)]
    else:
        proposals = [(strategy, _proposal(parts, body, row["statement"], mode))
                     for strategy, body in _templates(row["statement"])]
    attempts = policy.get("max_attempts", len(proposals))
    if type(attempts) is not int or attempts < 0:
        raise ValueError("invalid proof attempt budget")
    isolated = bool(policy.get("untrusted")) or external or not parts[2]
    history = []
    for strategy, source in proposals[:attempts]:
        runner.check_deadline()
        data = source.encode("utf-8")
        if len(data) > policy.get("output_bytes", 1 << 20):
            return _failure("timeout", "proof proposal exceeds output budget", len(history))
        proposed = {**files, "Proofs.lean": data}
        with TemporaryDirectory(prefix="cx-proof-") as tmp:
            copy = Path(tmp)
            for key, content in proposed.items():
                path = copy / key
                path.parent.mkdir(exist_ok=True, parents=True)
                path.write_bytes(content)
            checked = kernel.check(copy, row, tools, policy, untrusted=isolated)
            history.append({"strategy": strategy, "status": checked["status"]})
            if _snapshot(copy) != proposed or _snapshot(stage) != files:
                return _failure("stale", "candidate or frozen inputs changed during replay", len(history))
        if checked["status"] == "passed":
            return dict(ok=True, status="candidate", attempts=len(history), history=history,
                        diagnostics=[], candidate=dict(
                            path="Proofs.lean", content=source, strategy=strategy,
                            scope="model", axioms=checked["axioms"],
                            baselineDigest=_digest(files, row, policy),
                            sha256=hashlib.sha256(data).hexdigest(),
                            isolation="sandbox" if isolated else "generated-template"))
        if checked["status"] != "failed":
            return dict(ok=False, status=checked["status"], attempts=len(history),
                        history=history, diagnostics=checked["diagnostics"])
    result = _failure("unknown", "no checked proof within the attempt budget", len(history))
    result["history"] = history
    if history:
        result["diagnostics"].extend(checked["diagnostics"])
    return result


def _witness(stage, files, row, tools, policy):
    if policy.get("untrusted"):
        return _failure("blocked", "untrusted C++ requires a separate build sandbox")
    binding = row.get("binding")
    if not binding or not tools.get("cxc") or not row.get("_root"):
        return _failure("unsupported", "counterexample search needs a CXC source binding")
    if binding.get("defines") or binding.get("includes"):
        return _failure("unsupported", "counterexample extraction requires isolated C++23 -O2")
    with TemporaryDirectory(prefix="cx-witness-") as tmp:
        ir = extract.extract(Path(row["_root"]), binding, Path(tools["cxc"]), Path(tmp))
    runner.check_deadline()
    if _snapshot(stage) != files:
        return _failure("stale", "proof inputs changed during extraction", 1)
    problem = ir["counterexample"]
    if problem is None:
        if not ir["ok"]:
            return _failure("error", "the extractor could not compare this program", 1)
        return _failure("unknown", "no counterexample found in the checked domain", 1)
    # The finite evaluator checks the guard before visiting the access. A
    # domain/bounds failure is never executed as C++.
    high = ir["bound"] if ir["kind"] == "index" else 256
    assumptions = {p["name"]: {"minimum": 0, "exclusiveMaximum": high}
                   for p in ir["parameters"]}
    inputs = problem["inputs"]
    if (inputs.keys() != assumptions.keys() or
            any(type(value) is not int or not 0 <= value < high for value in inputs.values())):
        return _failure("error", "counterexample violates the input preconditions", 1)
    kind = problem["kind"]
    differential = ir.get("differential", {})
    if kind in ("spec", "differential"):
        expected_status = "passed" if kind == "spec" else "failed"
        if differential.get("status") != expected_status or not differential.get("compared"):
            return _failure("error", "missing C++ differential evidence", 1)
    elif kind not in ("bounds", "domain"):
        return _failure("error", "unknown counterexample category", 1)
    command = ["cx", "formal", "counterexample", "--id", row["id"],
               "--seed", str(policy.get("seed", 0)), "--replay",
               f".cx/formal/counterexamples/{row['id']}.json"]
    witness = dict(problem, id=row["id"], assumptions=assumptions,
                   target=binding.get("target", ir["signature"]), symbol=ir["signature"],
                   spec=ir["spec"], statement=row["statement"], seed=policy.get("seed", 0),
                   enumeration="lexicographic", irDigest=ir["digest"],
                   baselineDigest=_digest(files, row, policy),
                   sourceDigest=ir["sourceSha256"], compilerDigest=ir["compilerSha256"],
                   cpp=differential or {"status": "blocked", "compared": 0}, replay=command)
    return dict(ok=True, status="counterexample", attempts=1,
                diagnostics=[], counterexample=witness)


def suggest(stage: Path, row: dict, tools: dict, policy: dict, mode: str) -> dict:
    """Propose one checked model proof or a concrete failing input, without edits."""
    try:
        with runner.budget(policy.get("timeout_seconds", 120),
                           memory_mb=policy.get("memory_mb"),
                           output_limit=policy.get("output_bytes")):
            files = _snapshot(stage)
            if mode == "counterexample":
                return _witness(stage, files, row, tools, policy)
            if mode in ("search", "prove"):
                return _prove(stage, files, row, tools, policy, mode)
            raise ValueError("unknown search mode")
    except (subprocess.TimeoutExpired, runner.OutputLimitError):
        return _failure("timeout", "search exhausted its resource budget")
    except runner.IsolationError as exc:
        return _failure("blocked", str(exc))
    except ValueError as exc:
        return _failure("unsupported", str(exc))
    except (OSError, RuntimeError, KeyError, TypeError) as exc:
        return _failure("error", str(exc))


def replay(stage, row, tools, policy, record):
    """Recompute the finite search. A saved replay command is data, never executed."""
    if not isinstance(record, dict) or record.get("id") != row["id"]:
        return _failure("stale", "counterexample belongs to a different obligation")
    result = suggest(stage, row, tools, policy, "counterexample")
    if not result["ok"]:
        return result
    # JSON comparison distinguishes true from 1 and rejects extra or missing fields.
    if json.dumps(result["counterexample"], sort_keys=True) != json.dumps(record, sort_keys=True):
        return _failure("stale", "counterexample or its frozen inputs no longer match", 1)
    return dict(result, replayed=True)
