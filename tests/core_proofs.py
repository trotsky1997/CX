# SPDX-License-Identifier: Apache-2.0
"""Replay Core's model theorems for the report consumer. No source bindings."""
import hashlib
import os
from pathlib import Path
import re

ALLOWED = {"propext", "Classical.choice", "Quot.sound"}


def fingerprint(paths, root):
    digest = hashlib.sha256()
    for path in sorted(paths):
        with path.open("rb") as stream:
            digest.update(path.relative_to(root).as_posix().encode() + b"\0")
            digest.update(hashlib.file_digest(stream, "sha256").digest())
    return digest.hexdigest()


def replay(run, lean, source, names, work):
    # Only the bundled Std is imported. Fingerprint the whole installed module
    # tree to include all transitive imports without relying on version strings.
    env = os.environ.copy()
    env.pop("LEAN_PATH", None)
    env.pop("LEAN_SRC_PATH", None)
    root = Path(run(lean, "--print-prefix", env=env).strip())
    modules = list((root / "lib/lean").rglob("*.olean"))
    assert modules and re.findall(r"^import (.+)$", source.read_text(encoding="utf-8"), re.M) == ["Std"]
    exe = root / "bin/lean"
    tool = fingerprint([exe if exe.exists() else exe.with_suffix(".exe"), *modules], root)
    policy = hashlib.sha256("\n".join(sorted(ALLOWED)).encode()).hexdigest()
    script = work / "CoreAudit.lean"
    statements = {n: "CX.Core.Claims." + n.rsplit(".", 1)[1] for n in sorted(names)}
    commands = []
    for name, statement in statements.items():
        commands += [f"example : {statement} := @{name}", f"#print axioms {name}"]
    commands.append('#eval IO.FS.writeBinFile "lean-arithmetic.bin" CX.Core.arithmetic8')
    script.write_text(source.read_text(encoding="utf-8") + "\n" + "\n".join(commands) + "\n",
                      encoding="utf-8")
    output = run(lean, script, env=env)
    seed = hashlib.sha256(script.read_bytes() + Path(__file__).read_bytes()
                          + tool.encode() + policy.encode()).digest()
    rows = []
    for name in sorted(names):
        pattern = rf"^'{re.escape(name)}' (?:does not depend on any axioms|depends on axioms:\s*\[([^\]]*)\])\s*$"
        matches = re.findall(pattern, output, re.M)
        assert len(matches) == 1, (name, output)
        axioms = sorted(a.strip() for a in matches[0].split(",") if a.strip())
        assert set(axioms) <= ALLOWED, (name, axioms)
        rows.append(dict(package="core", id=name, instance="model", theorem=name, statement=statements[name],
                         minimum="model", achieved="model", status="passed", axioms=axioms,
                         proofDigest=hashlib.sha256(seed + name.encode()).hexdigest(),
                         bindingDigest=None, diagnostics=[]))
    return dict(format="cx-formal-check/1", command="formal check", selection="subset",
                toolchainDigest=tool, policyDigest=policy, ok=True, exitCode=0, results=rows,
                producer="tests/core_proofs.py")
