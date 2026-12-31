#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Build and actually run every native test product using one CX/CXC pair.

Requires Linux, strace, and a runner exposing the selected SDK, tool, ABI and
the per-lane directory in a private execution environment. No build directories
are shared, including between two tests in the same lane.
"""
import argparse
import concurrent.futures
from pathlib import Path
import json
import os
import queue
import shutil
import subprocess
import sys
import tarfile
import time

from s40_native_cx_bootstrap_attempt import trace_summary
from s40_native_cx_g6_products import project_command
from native_bootstrap_evidence import digest
from s40blood_baseline import package_list, parse, read, require, outcome

GUI = {"cx-native-gpui-scene-tests", "cx-native-gpui-state-tests",
       "cx-tensor-gpui-workbench-tests"}


def write(path, data):
    path.write_text(json.dumps(data, indent=2, sort_keys=True) + "\n")


def source_files(root):
    result = {}
    for p in sorted(root.rglob("*")):
        key = p.relative_to(root)
        if key.parts[0] in (".git", ".cx") or "__pycache__" in key.parts:
            continue
        if p.is_file():
            result[str(key)] = digest(p)
    return result


def capture(cmd, root, abi, opts, folder):
    driver = opts.cxc
    env = {"CX_CXC": str(driver), "CX_NATIVE_ABI_FILE": str(abi), "NO_COLOR": "1",
           "LC_ALL": "C", "PATH": str(driver.parent)}
    for k in ("HOME", "B0_CANDIDATE", "XDG_RUNTIME_DIR", "CONTAINERD_ADDRESS"):
        if k in os.environ:
            env[k] = os.environ[k]
    trace = folder / "exec.trace"
    args = [str(opts.runner), str(opts.strace), "--seccomp-bpf", "-f", "-s", "262144",
            "-e", "trace=execve,execveat,connect,chdir", "-o", str(trace), *cmd]
    start = time.monotonic_ns()
    timed = False
    try:
        result = subprocess.run(args, cwd=root, env=env, timeout=opts.timeout, capture_output=True)
    except subprocess.TimeoutExpired as error:
        timed = True
        result = subprocess.CompletedProcess(args, 124, error.stdout or b"", error.stderr or b"")
    receipt = {"argv": cmd, "cwd": str(root), "elapsedNs": time.monotonic_ns()-start,
               "exitCode": result.returncode, "timedOut": timed, "abiSha256": digest(abi),
               "cxSha256": digest(opts.cx), "cxcSha256": digest(driver)}
    for key in ("stdout", "stderr"):
        (folder/key).write_bytes(getattr(result, key))
        receipt[key+"Sha256"] = digest(folder/key)
    if trace.exists():
        receipt["traceSha256"] = digest(trace)
    write(folder/"command.json", receipt)
    try:
        details, _, _ = trace_summary(trace, cmd, root, driver)
        receipt["processes"] = details
    except (OSError, ValueError, RuntimeError) as e:
        # Retain the raw trace and return code even when strace encountered
        # an interrupted command. Never convert an undecodable exec to success.
        receipt["traceError"] = str(e)
    write(folder/"command.json", receipt)
    return receipt


def save_products(report, name, root, folder):
    build = report["build"]
    items = {}
    def local_file(path):
        path = Path(path)
        require(path.is_absolute() and path.resolve(strict=True).is_relative_to(root/".cx/native-dag")
                and path.is_file() and not path.is_symlink(), "nonlocal product")
        return path
    image = local_file(build["outputs"][name])
    items["image"] = {"sha256": digest(image), "bytes": image.stat().st_size}
    items["objects"] = []
    with tarfile.open(folder/"proofs.tar.gz", "w:gz", compresslevel=1) as tar:
        for i, unit in enumerate(build["units"]):
            obj = local_file(unit["object"])
            item = {"sha256": digest(obj), "bytes": obj.stat().st_size, "reports": {}}
            for kind in ("dependencyReport", "diagnosticReport", "impactReport", "moduleReport"):
                if kind not in unit:
                    continue
                path = local_file(unit[kind])
                item["reports"][kind] = digest(path)
                tar.add(path, f"{i}/{kind}", recursive=False)
            items["objects"].append(item)
    items["proofsSha256"] = digest(folder/"proofs.tar.gz")
    write(folder/"material.json", items)


def run(opts):
    projects = package_list(opts.source)
    require(projects and (not opts.only or set(opts.only) <= projects.keys()), "unknown products")
    names = sorted(opts.only or projects)
    require(len(set(names)) == len(names), "repeated project")
    out = opts.output
    out.mkdir(parents=True, exist_ok=False)
    write(out/"source.json", source_files(opts.source))
    meta = {"schema": "cx.s40blood-products.v1", "cx": str(opts.cx), "cxc": str(opts.cxc),
            "cxSha256": digest(opts.cx), "cxcSha256": digest(opts.cxc), "jobs": opts.jobs,
            "runnerSha256": digest(opts.runner), "sourceSha256": digest(out/"source.json"),
            "selected": names, "projects": projects, "timeout": opts.timeout}
    for key, path in [("gui", opts.gui or opts.abi), ("standard", opts.abi)]:
        shutil.copyfile(path, out/(key+".json"))
        meta[key+"Sha256"] = digest(path)
    shutil.copyfile(opts.runner, out/"runner.sh")
    write(out/"settings.json", meta)
    work = queue.Queue()
    for name in sorted(names, key=lambda n: (n not in GUI, -len(projects[n]), n)):
        work.put(name)

    def worker(num):
        lane = out/f"lane{num}"
        lane.mkdir()
        root = lane/"workspace"
        # The runner mounts only this lane and the read-only runtime roots.
        for key in ("gui.json", "standard.json"):
            shutil.copyfile(out/key, lane/key)
        failures = []
        while True:
            try:
                name = work.get_nowait()
            except queue.Empty:
                return failures
            if root.exists():
                shutil.rmtree(root)
            shutil.copytree(opts.source, root, symlinks=True,
                            ignore=shutil.ignore_patterns(".git", ".cx", "__pycache__"))
            abi = lane/("gui.json" if name in GUI else "standard.json")
            folder = lane/name
            folder.mkdir()
            cmd = project_command(opts.cx, name)+["--impact"]
            try:
                rec = capture(cmd, root, abi, opts, folder)
                require(rec["exitCode"] == 0 and not rec["timedOut"], "command failed")
                data = parse(read(folder/"stdout"))
                save_products(data, name, root, folder)
                check = outcome(data, name, projects[name])
                require(check["passed"], "test failed")
                require(rec["cxSha256"] == meta["cxSha256"] and
                        check["driverSha256"] == rec["cxcSha256"] == meta["cxcSha256"],
                        "tool identity changed")
                print(num, name, check["cases"][0], check["translationUnits"],
                      "trace" if "processes" in rec else "inspect-trace", flush=True)
            except Exception as exc:
                (folder/"error").write_text(repr(exc)+"\n")
                failures.append(name)
                print(num, name, "failed", repr(exc)[:240], flush=True)
            finally:
                if root.exists():
                    shutil.rmtree(root)

    with concurrent.futures.ThreadPoolExecutor(max_workers=opts.jobs) as pool:
        failures = [name for group in pool.map(worker, range(opts.jobs)) for name in group]
    require(digest(opts.cx) == meta["cxSha256"] and digest(opts.cxc) == meta["cxcSha256"] and
            source_files(opts.source) == parse(read(out/"source.json")), "input changed during census")
    write(out/"collection.json", {"selected": len(names), "failed": sorted(failures)})
    print("collected", len(names), "failed", len(failures), flush=True)
    return int(bool(failures))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("cx", "cxc", "source", "abi", "runner", "output"):
        parser.add_argument("--"+key, type=Path, required=True)
    parser.add_argument("--gui", type=Path, help="ABI descriptor for projects that need X11")
    parser.add_argument("--only", nargs="+", help="diagnostic subset, never a full census")
    parser.add_argument("--strace", type=Path, default=Path("/usr/bin/strace"))
    parser.add_argument("--jobs", type=int, default=3, choices=range(1, 65))
    parser.add_argument("--timeout", type=int, default=600)
    args = parser.parse_args()
    require(args.timeout > 0, "invalid timeout")
    for k, v in vars(args).items():
        if isinstance(v, Path):
            setattr(args, k, v.resolve(strict=k!="output"))
    require(not args.output.is_relative_to(args.source), "choose a separate output directory")
    return run(args)


if __name__ == "__main__":
    sys.exit(main())
