#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""End-to-end runtime profile, module, link, cache and SDK integrity checks."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile

WIN = os.name == "nt"
EXE = ".exe" if WIN else ""


def require(ok, why):
    if not ok:
        raise RuntimeError(why)


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--cx", type=Path, required=True)
    ap.add_argument("--cxc", type=Path, required=True)
    ap.add_argument("--work", type=Path, required=True)
    ap.add_argument("--json", type=Path)
    options = ap.parse_args()
    options.work.mkdir(exist_ok=True, parents=True)
    cx = options.cx.resolve(strict=True)
    sdk = options.cxc.resolve(strict=True).parents[1]
    env = {k: v for k, v in os.environ.items() if not k.startswith("CX_")}
    records = []
    with tempfile.TemporaryDirectory(dir=options.work, prefix="runtime check ") as temp:
        root = Path(temp).resolve()
        # Always alter a private copy, including when the input is an installed SDK.
        private = root / "private"
        shutil.copytree(sdk, private, symlinks=not WIN)
        env.update(CX_CXC=str(private / "bin" / ("cxc" + EXE)), NO_COLOR="1",
                   CX_SDK_STORE=str(root / "store"), CX_TARGET_STORE=str(root / "targets"))
        project = root / "app"
        project.mkdir()

        def call(*args, error=None, cwd=project):
            p = subprocess.run([cx, "--json", *args], cwd=cwd, env=env, capture_output=True, timeout=360)
            try:
                data = json.loads(p.stdout)
            except ValueError as exc:
                raise RuntimeError((args, p.returncode, p.stdout[:500], p.stderr[-900:])) from exc
            if error:
                require(p.returncode and data.get("error", {}).get("code") == error,
                        (args, error, str(data)[:900]))
            else:
                require(p.returncode == 0, (args, str(data)[:900], p.stderr[-600:]))
            records.append({"args": args, "status": p.returncode, "expectedError": error})
            return data

        def check_program(data):
            require(data["stdout"].strip() == "cx-runtime" and data["exitCode"] == 0, "unexpected output")
            program = data["executable"]
            inspect = private / "bin" / ("objdump" + EXE)
            out = subprocess.check_output([str(inspect) if inspect.is_file() else "objdump", "-p", program],
                                          text=True, errors="replace")
            if WIN:
                require(re.findall(r"DLL Name:\s*(\S+)", out.lower(), re.I) == ["kernel32.dll"], out[:800])
            else:
                require("NEEDED" not in out and "INTERP" not in out, out[:800])
            return Path(program).stat().st_size

        manifest = '[package]\nname = "hello"\nversion = "1.0.0"\ncpp = 23\n'
        project_file = project / "cx.toml"
        project_file.write_text(manifest + '\n[toolchain]\nruntime = "freestanding"\n')
        main_file = project / "src/main.cpp"
        main_file.parent.mkdir()
        source = ('import cx.runtime;\n'
                  'int main() { int n{}; cx::rt::buffer b(1024); '
                  'return b && cx::rt::checked_add(5, 6, n) && n == 11 && '
                  'cx::rt::println("cx-runtime") ? 0 : 1; }\n')
        main_file.write_text(source)
        tools = call("toolchain")
        require("freestanding" in tools["runtimeModes"] and len(tools["bundledModules"]) == 7, "incomplete SDK")
        call("new", "starter", "--runtime", "freestanding", cwd=root)
        pinned = call("pin", "cxc", cwd=root / "starter")
        require(pinned["compiler"]["runtime"] == "freestanding" and
                len(pinned["compiler"]["runtimeSha256"]) == 64, "pin lost the runtime")
        sample = call("run", "--locked", "--offline", cwd=root / "starter")
        require(sample["stdout"].strip() == "Hello, starter!", "unexpected starter output")
        call("new", "duo", "--workspace", "--runtime", "freestanding", cwd=root)
        require(call("run", "--release", "--offline", cwd=root / "duo")["stdout"].strip()
                == "Hello, duo!", "unexpected workspace output")
        call("lock", "--offline")
        first = call("build", "--locked", "--offline", "--release")
        require(first["compiler"]["runtime"] == "freestanding" and first["compiled"] == 2, str(first)[:500])
        digest = first["compiler"]["runtimeSha256"]
        require(len(digest) == 64 and digest in (project / "cx.lock").read_text(), "missing runtime pin")
        warm = call("build", "--locked", "--offline", "--release")
        require(warm["compiled"] == 0 and warm["cached"] == 2, "expected a module and object cache hit")
        size = check_program(call("run", "--locked", "--offline", "--release"))
        call("check", "--locked", "--offline")
        call("build", "--runtime", "shared", error="runtime")
        if shutil.which("g++"):
            call("check", "--compiler", "gcc", error="runtime")
        main_file.write_text("import std;\nint main() { return 0; }\n")
        call("build", "--release", error="runtime")
        main_file.write_text(source)
        loose = root / "entry.cpp"
        loose.write_text(source)
        check_program(call("run", "entry.cpp", "--runtime", "freestanding", "--release", cwd=root))
        project_file.write_text(manifest)
        main_file.write_text("int main() { return 0; }\n")
        hosted = call("pin", "cxc")
        require(len(hosted["compiler"]["extensionsSha256"]) == 64, "pin lost installed modules")
        call("lock", "--runtime", "freestanding")
        call("build", "--locked", "--runtime", "freestanding")
        call("lock", "--runtime", "static")
        run = call("run", "--locked", "--runtime", "static")
        require(run["compiler"]["runtime"] == "static", "wrong hosted runtime")
        require("runtime/static" in (project / "cx.lock").read_text() and
                "runtime/freestanding" in (project / "cx.lock").read_text(), "selection keys collapsed")
        project_file.write_text(manifest + '\n[toolchain]\nruntime = "freestanding"\n'
                                '\n[native]\nkind = "app"\nsources = ["src/main.cpp"]\n')
        main_file.write_text(source.replace("import cx.runtime;", "#include <cx/freestanding.hpp>"))
        native = call("build", "--release")
        require("--runtime=freestanding" in native["units"][0]["arguments"] and
                "--runtime=freestanding" in next(iter(native["links"].values())), "native runtime missing")
        check_program(call("run", "--release", "--locked"))
        index_path = private / "share/cxc/sdk.json"
        index = json.loads(index_path.read_bytes())
        archive = next(n for n in index["files"] if n.endswith("/libcxrt.a"))
        path = private / archive
        path.write_bytes(path.read_bytes() + b"\n")
        call("build", "--release", "--locked", error="runtime")
        index["files"][archive] = hashlib.sha256(path.read_bytes()).hexdigest()
        index_path.write_text(json.dumps(index))
        call("build", "--release", "--locked", error="locked")
        result = {"format": "cx-runtime-tests/1", "host": os.name, "passed": len(records),
                  "executableBytes": size, "runtimeSha256": digest, "tests": records}
        if options.json:
            options.json.write_text(json.dumps(result, indent=2) + "\n")
        print("Runtime checks:", len(records), "passed, standalone executable:", size, "bytes")


if __name__ == "__main__":
    main()
