#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Exercise SDK-only module sharing with real, independent, offline CXC builds."""
import argparse
import concurrent.futures
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import time


def require(condition, message):
    if not condition:
        raise RuntimeError(message)


def digest(file):
    with file.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--cx", type=Path, required=True)
    ap.add_argument("--cxc", type=Path, required=True)
    ap.add_argument("--work", type=Path, required=True)
    ap.add_argument("--json", type=Path)
    ap.add_argument("--installed", action="store_true",
                    help="Use the read-only SDK selected by the installed launcher")
    args = ap.parse_args()
    cx = args.cx.resolve(strict=True)
    source_cxc = args.cxc.resolve(strict=True)
    args.work.mkdir(parents=True, exist_ok=True)
    measurements = []
    with tempfile.TemporaryDirectory(dir=args.work, prefix="cx modules ") as temp:
        work = Path(temp).resolve()
        store = work / "store"
        cxc = source_cxc
        if not args.installed:
            # Keep the source SDK untouched when exercising a changed system header.
            private = work / "compiler"
            shutil.copytree(cxc.parents[1], private, symlinks=os.name != "nt")
            cxc = private / "bin" / cxc.name
        env = {k: v for k, v in os.environ.items() if not k.startswith("CX_")}
        env.update(CX_CXC=str(cxc), CX_MODULE_CACHE=str(store), CX_SDK_STORE=str(work / "tools"),
                   CX_TARGET_STORE=str(work / "targets"), NO_COLOR="1")
        if os.name == "nt":
            env["PATH"] = str(cxc.parent) + os.pathsep + env["PATH"]

        def call(project, *command, extra=None):
            start = time.monotonic_ns()
            p = subprocess.run([cx, "--json", *command], cwd=project, env=env | (extra or {}),
                               capture_output=True, timeout=480)
            us = (time.monotonic_ns() - start) // 1000
            require(p.returncode == 0, (command, p.returncode, p.stdout[:630], p.stderr[-520:]))
            return json.loads(p.stdout), us

        text = 'import std;\nint main(){std::println("Hello, shared!");return 0;}\n'

        def build(label, *switches, extra=None, source=text, free=False, module="std", version=23):
            project = work / label
            project.mkdir(exist_ok=True)
            if not (project / "src").exists():
                (project / "src").mkdir()
                (project / "src/main.cpp").write_text(source)
                (project / "cx.toml").write_text(
                    f'[package]\nname = "hello"\nversion = "0.1.0"\ncpp = {version}\n'
                    '[toolchain]\ncompiler = "cxc"\n[safety]\nmode = "legacy"\n')
            flags = ["--runtime", "freestanding"] if free else []
            result, us = call(project, "build", "--offline", *flags, *switches, extra=extra)
            units = result["units"]
            user = [u for u in units if u["module"] != module]
            require(len(user) == 1 and "moduleCache" not in user[0], "leaked user unit")
            sdk = next(u for u in units if u["module"] == module)
            entry = sdk["moduleCache"]
            require(entry["status"] not in ("built", "restored") or
                    sdk["cached"] == (entry["status"] == "restored"), "wrong hit accounting")
            program = Path(result["outputs"]["hello"])
            actual = subprocess.check_output([program], cwd=project, env=env, timeout=30)
            require(actual.strip() == b"Hello, shared!", (label, actual))
            data = dict(project=label, status=entry["status"], key=entry.get("key"), totalUs=us,
                        scanUs=entry["scanMicroseconds"], moduleUs=sdk["microseconds"],
                        compiled=result["compiled"], cached=result["cached"], program=digest(program))
            measurements.append(data)
            print(label, entry["status"], us, entry["scanMicroseconds"], sdk["microseconds"], flush=True)
            return data

        def info():
            return call(work / "one", "cache", "modules")[0]

        first = build("one")
        second = build("second project")
        require(first["status"] == "built" and second["status"] == "restored" and
                first["key"] == second["key"] and second["compiled"] == 1, measurements)
        warm = build("second project", "--locked")
        require(warm["compiled"] == 0 and warm["cached"] == 2, warm)
        status = info()
        require(status["actions"] == 1 and status["objects"] == 2 and status["bytes"] > 100,
                status)
        directory = Path(status["directory"]) / first["key"][:2] / first["key"]
        require(directory.resolve().is_relative_to(store), "unsafe test location")
        for artifact in ["module.o", "module.gcm", "receipt.json"]:
            file = directory / artifact
            require(not file.is_symlink() and file.is_file(), file)
            file.write_bytes(b"corrupt")
            result = build("repair-" + artifact)
            require(result["status"] == "built" and file.stat().st_size > 7, result)
        require(build("recovered")["status"] == "restored", "corruption recovery")
        require(build("bypass", extra={"CX_MODULE_CACHE": "off"})["status"] == "disabled", "off")
        require(build("forced", "--rebuild")["compiled"] == 2, "rebuild reused a global entry")
        version = build("next", version=26)
        require(version["status"] == "built" and version["key"] != first["key"], version)
        # Two processes race for one fresh release key, then both consume a complete pair.
        with concurrent.futures.ThreadPoolExecutor(max_workers=2) as pool:
            race = list(pool.map(lambda name: build(name, "--release"), ["race-one", "race-two"]))
        require(sorted(r["status"] for r in race) == ["built", "restored"] and
                race[0]["key"] == race[1]["key"] != first["key"], race)
        require(race[0]["program"] == race[1]["program"], "shared release binary changed")
        mini = build("small", free=True)
        repeat = build("small-again", free=True)
        require(mini["status"] == "built" and repeat["status"] == "restored" and
                mini["key"] != first["key"], mini)
        ext = 'import cx.runtime;\nint main(){cx::rt::println("Hello, shared!");return 0;}\n'
        for name, wanted in [("runtime", "built"), ("again", "restored")]:
            run = build(name, free=True, source=ext, module="cx.runtime")
            require(run["status"] == wanted, run)
        if not args.installed:
            shadow = work / "external"
            shadow.mkdir()
            result = build("external-app", extra={"CPATH": str(shadow)})
            require(result["status"] == "bypassed", result)
            include = private / "include/c++/17.0.0"
            header = include / "bits/std.cc"
            require(header.resolve().is_relative_to(private), "unsafe header")
            with header.open("ab") as stream:
                stream.write(b"\n// module cache test\n")
            newer = build("updated")
            require(newer["key"] != first["key"] and newer["status"] == "built", newer)
            require(build("updated-again")["status"] == "restored", "new entry was not reusable")
        report = {"schema": "cx.module-cache.test/1", "success": True, "projects": measurements,
                  "actions": info()["actions"], "host": os.name,
                  "moduleSpeedup": first["moduleUs"] / max(second["moduleUs"], 1),
                  "endToEndSpeedup": first["totalUs"] / max(second["totalUs"], 1)}
        if args.json:
            args.json.write_text(json.dumps(report, indent=2) + "\n")
        print(f"SDK modules: {len(measurements)} builds, {report['actions']} shared entries")


if __name__ == "__main__":
    main()
