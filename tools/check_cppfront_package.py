#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Rehearse offline extension installation and per-project selection with a real CX."""
import argparse
import hashlib
import io
import json
import os
import stat
import subprocess
import tarfile
import tempfile
import zipfile
from pathlib import Path

LOCK = json.loads(Path(__file__).with_name("cppfront-lock.json").read_text(encoding="utf-8"))
WINDOWS = os.name == "nt"
EXE = "cppfront.exe" if WINDOWS else "cppfront"


def require(ok, detail):
    if not ok:
        raise ValueError(detail)


def digest(data):
    return hashlib.sha256(data).hexdigest()


def install(archive, expected, output):
    """Only stage regular files in the known layout, from the bytes just checked."""
    data = archive.read_bytes()
    require(digest(data) == expected, "archive SHA-256 mismatch")
    required = {"cppfront/" + name: sha for name, sha in LOCK["files"].items()
                if name == "LICENSE" or name.startswith("include/")}
    program = "cppfront/bin/" + EXE
    required.update({program: None, "cppfront/extension.json": None})

    def stage(name, mode, content):
        require(name in required, "unexpected or duplicate archive member " + name)
        require(stat.S_IMODE(mode) == (0o755 if name == program else 0o644),
                "unexpected permissions for " + name)
        sha = required.pop(name)
        require(sha is None or digest(content) == sha, "source lock mismatch for " + name)
        file = output / name
        file.parent.mkdir(parents=True, exist_ok=True)
        file.write_bytes(content)
        if name == program:
            file.chmod(0o755)

    if archive.name.endswith(".zip"):
        with zipfile.ZipFile(io.BytesIO(data)) as src:
            for member in src.infolist():
                require(stat.S_ISREG(member.external_attr >> 16), "expected regular ZIP member")
                stage(member.filename, member.external_attr >> 16, src.read(member))
    else:
        with tarfile.open(fileobj=io.BytesIO(data), mode="r:gz") as src:
            for member in src:
                require(member.isreg(), "expected regular tar member")
                with src.extractfile(member) as stream:
                    stage(member.name, member.mode, stream.read())
    require(not required, "missing members " + ", ".join(required))
    root = output / "cppfront"
    metadata = json.loads((root / "extension.json").read_bytes())
    require(metadata["repository"] == LOCK["repository"] and metadata["license"] == LOCK["license"],
            "extension metadata does not match the locked fork")
    return root


def verify(args, work):
    cx = args.cx.resolve(strict=True)
    root = install(args.archive, args.sha256, work / "test installation")
    env = {k: v for k, v in os.environ.items()
           if not k.startswith("CX_CPPFRONT") and k != "CPPFRONT_INCLUDE"}
    env["PATH"] = str(root / "bin") + os.pathsep + os.environ.get("PATH", "")
    results = []

    def run(project, *cmd, variables=None, reject=None):
        request = [cx, *cmd, "--json"]
        child = subprocess.run(request, cwd=project, env={**env, **(variables or {})},
                               capture_output=True, timeout=300)
        data = json.loads(child.stdout)
        if reject is not None:
            require(child.returncode > 0 and data.get("error", {}).get("code") == reject,
                    (cmd, reject, data))
        else:
            require(child.returncode == 0, (cmd, child.stderr[-1800:], data))
        return data

    def project(name, variables, forbidden):
        directory = work / name
        src = directory / "src"
        src.mkdir(parents=True)
        tool = run(directory, "cppfront", "info", variables=variables)
        pin = tool["sha256"]
        require(tool["language"] == LOCK["language"] and tool["minimumSafety"] == "strict", tool)
        if not variables:
            require(Path(tool["path"]).samefile(root / "bin" / EXE),
                    "an existing bundled frontend took priority over the PATH test installation")
            require(tool["revision"] == LOCK["commit"], "unexpected packaged source revision")
        else:
            require(pin != results[0]["sha256"], "--other-root must point to a different build")
        (directory / "cx.toml").write_text(
            f'[package]\nname = "{name}"\ncpp = 23\n\n[cppfront]\ndialect = "cx"\n'
            f'language = "{LOCK["language"]}"\nsha256 = "{pin}"\n', encoding="utf-8")
        (src / "answer.h2").write_text("answer: () -> int = 42;\n", encoding="utf-8")
        (src / "main.cpp2").write_text(
            '#include "answer.h2"\nmain: () -> int = answer() - 42;\n', encoding="utf-8")
        build = run(directory, "build", "--offline", "-j1", variables=variables)
        unit, = build["units"]
        require(unit["frontend"]["sha256"] == pin and len(unit["frontend"]["inputs"]) == 2,
                "build used an unexpected frontend or skipped the header")
        require("-fcx-safety=strict" in unit["arguments"], "expected CXC Strict")
        lock = (directory / "cx.lock").read_bytes()
        entry, = json.loads(lock)["requests"].values()
        require(entry["packages"][name]["config"]["cppfront"]["sha256"] == pin,
                "project lock is missing the frontend digest")
        app = run(directory, "run", "--offline", "--locked", "-j1", variables=variables)
        require(app["exitCode"] == 0, "unexpected program result")
        run(directory, "build", "--offline", "--locked", "-j1", variables=forbidden, reject="pin")
        require((directory / "cx.lock").read_bytes() == lock, "locked build changed cx.lock")
        results.append({"selection": name, "sha256": pin, "strict": True, "lockedExit": 0,
                        "mismatch": "pin"})

    override = {"CX_CPPFRONT_ROOT": str(args.other_root.resolve(strict=True))} if args.other_root else {}
    project("defaultpath", {}, override or {"CX_CPPFRONT_SHA256": "0" * 64})
    if override:
        project("explicitroot", override, {})
    return {"archiveSha256": args.sha256, "revision": LOCK["commit"], "projects": results}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cx", type=Path, required=True, help="CX with no bundled cppfront")
    parser.add_argument("--archive", type=Path, required=True)
    parser.add_argument("--sha256", required=True, help="expected trusted archive digest")
    parser.add_argument("--other-root", type=Path, help="trusted compatible build with a different digest")
    parser.add_argument("--work", type=Path, help="parent for a private temporary directory")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(dir=args.work, prefix="cppfront-package-") as directory:
        print(json.dumps(verify(args, Path(directory).resolve()), indent=2))


if __name__ == "__main__":
    main()
