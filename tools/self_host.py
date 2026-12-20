#!/usr/bin/env python3
"""Compile CX with CX twice, in one clean temporary source checkout, without CMake."""

import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

SOURCE = Path(__file__).resolve().parents[1]
WIN = os.name == "nt"
EXE = ".exe" if WIN else ""
CX = "cx" + EXE


def sha(file):
    return hashlib.sha256(file.read_bytes()).hexdigest()


def copy_inputs(dest, groups):
    for name in groups:
        source = SOURCE / name
        output = dest / name
        if source.is_file():
            output.parent.mkdir(exist_ok=True, parents=True)
            shutil.copyfile(source, output)
        else:
            shutil.copytree(
                source,
                output,
                ignore=shutil.ignore_patterns(
                    ".cx", "cx.lock", "__pycache__", ".cx-index.lock", "*.pyc", ".git"
                ),
            )


def stage(compiler, work, dest, options, rebuild):
    dest.mkdir()
    copy_inputs(
        dest,
        [
            "support",
            "schema",
            "cx-index",
            "examples",
            "third_party/licenses",
            "third_party/include/nlohmann/json.hpp",
        ],
    )
    (dest / "bin").mkdir()
    summary = {}
    producer = sha(compiler)
    for alias, artifact, driver in (("cx", "cx", options.compiler),
                                    ("worker", "cx-clang-worker", options.worker_compiler or options.compiler)):
        print(f"{dest.name} building {alias} with {driver} via {compiler}", flush=True)
        args = [
            compiler,
            "build",
            "--release",
            "--offline",
            "-p",
            alias,
            "--compiler",
            driver,
            "--json",
            "-j",
            str(options.jobs),
        ]
        if alias == "cx":
            args.append("--allow-tools")
        if rebuild:
            args.extend(["--locked", "--rebuild"])
        result = subprocess.run(args, cwd=work, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        if sha(compiler) != producer:
            raise RuntimeError(f"CX producer changed during the {alias} build")
        if result.returncode:
            detail = (result.stdout + result.stderr).decode(errors="replace")
            raise RuntimeError(f"CX exited {result.returncode}\n" + detail[-9000:])
        info = json.loads(result.stdout)
        if info["compiler"]["family"] != driver:
            raise RuntimeError(f"wrong compiler for {alias}: {info['compiler']!r}")
        program = Path(info["outputs"][alias])
        target = dest / "bin" / (artifact + EXE)
        shutil.copy2(program, target)
        if info["compiled"] != len(info["units"]) or info["cached"] != 0:
            raise RuntimeError("a clean generation reused an object unexpectedly")
        summary[alias] = dict(
            sha256=sha(target), units=info["compiled"], cached=info["cached"],
            timings=info["timings"], compiler=info["compiler"], producer=producer
        )
        print(f"{dest.name} {alias} {summary[alias]['sha256']}", flush=True)
    binary = dest / "bin" / CX
    subprocess.run([binary, "--version"], cwd=work, check=True)
    return binary, summary


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cx", type=Path, default=SOURCE / "bin" / CX)
    parser.add_argument("--out", type=Path, required=True, help="new output directory")
    parser.add_argument("-j", "--jobs", type=int, default=4)
    parser.add_argument("--test", action="store_true", help="run the entire integration suite with stage 2")
    parser.add_argument("--compiler", choices=["cxc", "gcc", "clang"], default="cxc")
    parser.add_argument("--worker-compiler", choices=["cxc", "gcc", "clang"])
    parser.add_argument("--cxc", type=Path, help="hosted CXC executable for both generations")
    parser.add_argument("--windows-sdk", type=Path, help="UCRT64 root with host dependencies and LLVM 23")
    options = parser.parse_args()
    if not 1 <= options.jobs <= 256:
        parser.error("job count must be in the range 1..256")
    for key in ("CX_CXX", "COMPILER_PATH", "GCC_EXEC_PREFIX", "CPATH", "C_INCLUDE_PATH",
                "CPLUS_INCLUDE_PATH", "LIBRARY_PATH", "DEPENDENCIES_OUTPUT"):
        os.environ.pop(key, None)
    os.environ.update(SOURCE_DATE_EPOCH="1797120000", TZ="UTC", PYTHONDONTWRITEBYTECODE="1",
                      PYTHONUTF8="1", NO_COLOR="1")
    if options.cxc:
        os.environ["CX_CXC"] = str(options.cxc.resolve(strict=True))
    if options.windows_sdk:
        if not WIN:
            parser.error("--windows-sdk needs a Windows host")
        prefix = options.windows_sdk.resolve(strict=True)
        os.environ["PATH"] = str(prefix / "bin") + os.pathsep + os.environ["PATH"]
        os.environ["CPLUS_INCLUDE_PATH"] = str(prefix / "include")
        os.environ["LIBRARY_PATH"] = str(prefix / "lib")
    compiler = options.cx.resolve(strict=True)
    seed = sha(compiler)
    dest = options.out.absolute()
    if dest.exists():
        parser.error("choose a new destination")
    dest.parent.mkdir(exist_ok=True, parents=True)
    with tempfile.TemporaryDirectory(prefix="cx-self-host-", dir=dest.parent) as scratch:
        root = Path(scratch)
        work = root / "workspace"
        work.mkdir()
        copy_inputs(
            work,
            ["cx.toml", "packages", "src", "tools/embed_schema.py", "schema", "support", "third_party"],
        )
        first, a = stage(compiler, work, root / "stage1", options, False)
        # Stage 2 cannot possibly reuse stage 1's generated headers, PCH or link output.
        if (work / ".cx").is_dir():
            (work / ".cx").rename(root / "first-cache")
        second, b = stage(first, work, root / "stage2", options, True)
        equal = {key: a[key]["sha256"] == b[key]["sha256"] for key in a}
        if not all(equal.values()):
            raise RuntimeError(f"stage 1/2 executable comparison failed {equal}")
        if any(output["producer"] != seed for output in a.values()):
            raise RuntimeError("seed CX changed before the first generation")
        if any(output["producer"] != a["cx"]["sha256"] for output in b.values()):
            raise RuntimeError("second generation did not run the rebuilt CX")
        if options.test:
            if options.cxc:
                # The suite resets CX_* before each test. The isolated remote
                # worker must find its compiler relative to stage 2 as well.
                subprocess.run([sys.executable, "-I", SOURCE / "tools/cxc_sdk.py",
                                options.cxc.resolve().parent.parent, second.parents[1] / "lib/cxc",
                                "windows" if WIN else "linux"], check=True)
            suite = "windows.py" if WIN else "e2e.py"
            subprocess.run([sys.executable, SOURCE / "tests" / suite, second, root / "tests"], check=True)
        record = dict(
            format="cx-self-host/1", host=sys.platform, seed=seed,
            stage1=a,
            stage2=b,
            identical=equal,
            lockSha256=sha(work / "cx.lock"),
            tested=options.test,
        )
        (second.parents[1] / "self-host.json").write_text(json.dumps(record, indent=2) + "\n")
        shutil.copyfile(work / "cx.lock", second.parents[1] / "cx.lock")
        second.parents[1].rename(dest)
        print(f"Rebuilt with CX. Both generations match. See {dest / 'self-host.json'}")


if __name__ == "__main__":
    main()
