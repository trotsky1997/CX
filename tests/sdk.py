#!/usr/bin/env python3
"""Exercise the unpacked Linux SDK without exposing the host compilers or network."""

from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import tempfile


def digest(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()


def require(condition, message):
    if not condition:
        raise RuntimeError(message)


def smoke(args, root):
    sdk = args.sdk.resolve(strict=True)
    target = args.target.resolve(strict=True) if args.target else None
    sid = digest(sdk / "toolchain.json")
    if args.sha256:
        require(args.sha256 == sid, "SDK manifest digest mismatch")
    for folder in ("home", "smoke", "sender", "receiver"):
        (root / folder).mkdir()
    launcher = shutil.which("bwrap")
    require(launcher, "the isolated test needs bubblewrap on the outer host")
    seen = []

    def run(folder, *cmd, failure=False, machine="source", include_target=False, timeout=420):
        mounts = []
        if include_target:
            mounts = ["--ro-bind", str(target), "/pack"]
        tool_root = "/work/store-" + machine
        args = [
            launcher,
            "--unshare-all",
            "--die-with-parent",
            "--clearenv",
            "--tmpfs",
            "/tmp",
            "--proc",
            "/proc",
            "--dev",
            "/dev",
            "--dir",
            "/usr",
            "--dir",
            "/etc",
            "--symlink",
            "usr/bin",
            "/bin",
            "--symlink",
            "usr/lib",
            "/lib",
            "--symlink",
            "usr/lib",
            "/lib64",
            "--ro-bind",
            str(sdk),
            "/cx",
            *mounts,
            "--bind",
            str(root),
            "/work",
            "--chdir",
            "/work/" + folder,
            "--setenv",
            "HOME",
            "/work/home",
            "--setenv",
            "CX_SDK_STORE",
            tool_root,
            "--setenv",
            "CX_TARGET_STORE",
            tool_root + "-cross",
            "--",
            "/cx/bin/cx",
            *cmd,
        ]
        result = subprocess.run(args, text=True, capture_output=True, timeout=timeout)
        if (result.returncode != 0) != failure:
            raise RuntimeError("cx " + " ".join(cmd) + "\n" + result.stdout[-900:] + result.stderr[-2500:])
        seen.append(dict(args=list(cmd), status=result.returncode, expectedFailure=failure))
        print("rejected" if failure else "ok", "cx", *cmd[:3], flush=True)
        return result.stdout

    (root / "smoke/std.cpp").write_text('import std;\nint main(){std::println("result {}", 42);}\n')
    doctor=json.loads(run("smoke", "doctor", "--json"))
    require(doctor["compiler"]["family"]=="cxc","unexpected default compiler")
    require(len(doctor["compiler"]["driverSha256"])==64,"missing CXC driver identity")
    run("smoke", "toolchain", "verify", "/cx", "--sha256", sid)
    for compiler in ("cxc", "gcc", "clang"):
        result = run("smoke", "run", "std.cpp", "--compiler", compiler, "--sandbox")
        require("result 42" in result, "wrong output from import std")
    run("smoke", "init", "--lib", "sample")
    run("smoke", "fmt", "--check")
    run("smoke", "lint")
    run("smoke", "test", "--sandbox")
    run("smoke", "inspect", "--json")
    run("smoke", "ast", "answer()", "src")
    run("smoke", "doc", "--test")
    run("sender", "init", "--lib", "offlineapp")
    run("sender", "pin", "gcc" if target else "cxc", "--sdk")
    run("sender", "add", "vcpkg:fmt")
    selection = []
    if target:
        arm_id = digest(target / "toolchain.json")
        if args.target_sha256:
            require(arm_id == args.target_sha256, "target manifest digest mismatch")
        run(
            "sender",
            "target",
            "add",
            "linux-arm64",
            "--from",
            "/pack",
            "--sha256",
            arm_id,
            include_target=True,
        )
        selection = ["--target", "linux-arm64"]
        run("sender", "pin", "gcc", "--sdk", *selection)
        run("sender", "target", "verify", "linux-arm64")
    run("sender", "lock", "--dev", *selection)
    run("sender", "test", "--locked", "--offline", "--sandbox", *selection)
    run("sender", "fetch", "--locked", "--dev", "--with-sdk", "--out", "/work/kit", *selection)
    for name in ("cx.toml", "cx.toolchain.toml", "cx.lock", "src", "tests"):
        src, dest = root / "sender" / name, root / "receiver" / name
        if src.is_dir():
            shutil.copytree(src, dest)
        else:
            shutil.copyfile(src, dest)
    committed = digest(root / "receiver/cx.lock")
    manifest = root / "kit/bundle.json"
    bundle = digest(manifest)
    require(json.loads(manifest.read_text())["sources"], "missing package sources")
    restore = ["fetch", "--from", "/work/kit", "--install-sdk", "--sha256"]
    # Hide the source-side project and stores before checking the receiver.
    for name in ("sender", "store-source", "store-source-cross"):
        path = root / name
        if path.exists():
            shutil.rmtree(path)
    run("receiver", *restore, "0" * 64, machine="receiver", failure=True)
    require(not (root / "store-receiver").exists(), "unexpected installation on mismatch")
    response = json.loads(run("receiver", *restore, bundle, "--json", machine="receiver"))
    require(response["format"] == "cx-restore/1" and response["bundleSha256"] == bundle and
            response["tools"]["sdk"] == sid and response["status"] == "restored", "bad JSON restore")
    shutil.rmtree(root / "kit")
    report = json.loads(
        run(
            "receiver",
            "+" + sid,
            "test",
            "--locked",
            "--offline",
            "--sandbox",
            *selection,
            "--json",
            machine="receiver",
        )
    )
    require(report["passed"] == 1 and not report["failed"], "restored tests did not pass")
    require(report["execution"] == ("qemu-aarch64" if target else "native"), "wrong execution role")
    require(digest(root / "receiver/cx.lock") == committed, "lock changed")
    evidence = dict(sdk=sid, target=arm_id if target else None, execution=report["execution"], checks=seen)
    if args.self_host:
        # Only sources and the embedded schema enter the workspace, never bin/
        # or a pre-existing object, module cache, compiler or lock.
        src = Path(__file__).resolve().parents[1]
        here = root / "source"
        here.mkdir()
        for folder in ("packages", "src", "schema", "support", "third_party"):
            shutil.copytree(
                src / folder,
                here / folder,
                ignore=shutil.ignore_patterns(".cx", "cx.lock", "__pycache__", "*.pyc"),
            )
        shutil.copyfile(src / "cx.toml", here / "cx.toml")
        evidence["selfHost"] = {}
        for alias, compiler in (("worker", "cxc"), ("cx", "cxc"), ("launcher", "cxc")):
            info = json.loads(
                run(
                    "source",
                    "build",
                    "--release",
                    "--offline",
                    "-p",
                    alias,
                    "--compiler",
                    compiler,
                    "-j",
                    str(args.jobs),
                    "--json",
                    timeout=1800,
                )
            )
            output = Path(info["outputs"][alias]).relative_to("/work/source")
            program = (here / output).resolve(strict=True)
            require(program.is_relative_to(here), "unexpected self-host output path")
            require(
                info["compiled"] == len(info["units"]) > 0 and info["cached"] == 0,
                "self-host reused prior objects",
            )
            for unit in info["units"]:
                require({"-std=c++29", "-fmodules", "-freflection", "-fcontracts",
                         "-fcontract-evaluation-semantic=enforce", "-fpattern-matching"}.issubset(unit["arguments"]),
                        "incorrect self-host language profile")
            evidence["selfHost"][alias] = dict(sha256=digest(program), compiled=info["compiled"])
    return evidence


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("sdk", type=Path, help="locally built or previously verified SDK root")
    parser.add_argument("--sha256")
    parser.add_argument("--target", type=Path, help="also test an ARM64 bundle")
    parser.add_argument("--target-sha256")
    parser.add_argument("--tmp", type=Path)
    parser.add_argument("--report", type=Path)
    parser.add_argument(
        "--self-host", action="store_true", help="build the CX source tree offline with no host /usr"
    )
    parser.add_argument(
        "-j", "--jobs", type=int, default=4, help="parallel compilation jobs for --self-host"
    )
    opts = parser.parse_args()
    if opts.jobs < 1:
        parser.error("--jobs must be positive")
    with tempfile.TemporaryDirectory(dir=opts.tmp, prefix="cx-sdk-") as work:
        result = smoke(opts, Path(work).resolve())
    if opts.report:
        with opts.report.open("x") as f:
            json.dump(result, f, indent=2)
            f.write("\n")
    print(result["execution"], len(result["checks"]), "checks passed")
