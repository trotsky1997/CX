#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Native snapshots must select both metadata and source, including transitive deps."""
from pathlib import Path
import argparse
import json
import os
import subprocess
import tempfile

parser = argparse.ArgumentParser()
parser.add_argument("--cx", type=Path, required=True)
parser.add_argument("--tmp", type=Path, required=True)
parser.add_argument("--out", type=Path)
args = parser.parse_args()
cx = args.cx.resolve(strict=True)
args.tmp.mkdir(exist_ok=True, parents=True)
checks = []


def run(cwd, *arguments, ok=True):
    p = subprocess.run([cx, *arguments, "--json"], cwd=cwd, env=env, capture_output=True)
    assert (p.returncode == 0) == ok, (arguments, p.returncode, p.stderr[-1300:], p.stdout[:1300])
    data = json.loads(p.stdout)
    if not ok:
        assert data["ok"] is False, data
    checks.append(dict(command=arguments[0], expected=ok, status=p.returncode))
    return data


def release(index, name, version, value, dependency=""):
    checkout = index / "sources" / name
    (checkout / "src").mkdir(parents=True, exist_ok=True)
    (checkout / "cx.toml").write_text(
        f'[package]\nname = "{name}"\nversion = "{version}"\nexports = ["{name}"]\n'
        + ('[dependencies]\nbasepkg = "^2.0.0"\n' if dependency else ""), encoding="utf-8")
    (checkout / "src/pkg.cppm").write_text(
        f"export module {name};\n" + ("import basepkg;\n" if dependency else "") +
        f"export int {name}_value() {{ return {value}; }}\n", encoding="utf-8")
    env.update(CX_INDEX=str(index), CX_SOURCE_ROOT=str(index / "sources"))
    run(checkout, "registry", "index", "add", "--owner", "examples", "--project", name, "--index-dir", index)


def project(root, name):
    here = root / name
    (here / "src").mkdir(parents=True)
    (here / "src/main.cpp").write_text(
        "import demo;\nint main() { return demo_value() != 42; }\n", encoding="utf-8")
    (here / "cx.toml").write_text('[package]\nname = "client"\nversion = "0.1.0"\n',
                                  encoding="utf-8")
    return here


def add(here, index, requested="demo", success=True):
    return run(here, "add", requested, "--index-dir", index, "--offline", ok=success)


with tempfile.TemporaryDirectory(prefix="native index ", dir=args.tmp.resolve()) as name:
    root = Path(name)
    env = {k: v for k, v in os.environ.items() if k not in {"CX_INDEX", "CX_SOURCE_ROOT"}}
    wrong = root / "other"
    mirror = root / "mirrors" / "cx-index"
    release(wrong, "demo", "9.0.0", "99")
    release(mirror, "basepkg", "2.0.0", "40")
    release(mirror, "demo", "1.4.1", "basepkg_value() + 2", "basepkg")
    env.update(CX_INDEX=str(wrong), CX_SOURCE_ROOT=str(wrong / "sources"))
    projects = []
    for i, (index, spec) in enumerate(((mirror, "demo"), (mirror.parent, "demo@^1.4.0"),
                                       (mirror, "demo@1.4.1"))):
        here = project(root, f"app{i}")
        arg = os.path.relpath(index, here) if i == 0 else index
        add(here, arg, spec)
        saved = (here / "cx.toml").read_text(encoding="utf-8")
        lock = (here / "cx.lock").read_bytes()
        assert "9.0.0" not in saved and b'"version": "1.4.1"' in lock
        assert b'"version": "2.0.0"' in lock and str(root).encode() not in lock
        projects.append(here)

    missing = root / "empty"
    missing.mkdir()
    failed = project(root, "failed")
    original = (failed / "cx.toml").read_bytes()
    add(failed, missing, success=False)
    add(failed, mirror, "demo@9.0.0", False)
    (mirror / "sources/basepkg/src/pkg.cppm").write_text("// stale\n", encoding="utf-8")
    bad = add(failed, mirror, success=False)
    assert bad["error"]["code"] == "integrity", bad
    assert not (failed / "cx.lock").exists() and (failed / "cx.toml").read_bytes() == original

    # The lock and local store suffice even when the supplied snapshot disappears.
    mirror.rename(root / "retired")
    for here in projects:
        lock = (here / "cx.lock").read_bytes()
        result = run(here, "run", "--offline", "--locked")
        assert result["exitCode"] == 0 and lock == (here / "cx.lock").read_bytes()

report = {"format": "cx.native-snapshot-tests/1", "passed": len(checks), "checks": checks}
if args.out:
    args.out.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
print(f"Native snapshot checks passed on {os.name}: {len(checks)}")
