#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Run a Linux consumer without nested namespaces, network or system build tools."""

import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile


def check(ok, reason):
    if not ok:
        raise AssertionError(reason)


def exercise(sdk, work, digest):
    prefix = "/opt/CX tools"
    libs = ("ld-linux-x86-64.so.2", "libc.so.6", "libm.so.6", "libmvec.so.1", "libpthread.so.0",
            "libdl.so.2", "librt.so.1", "libresolv.so.2", "libutil.so.1")
    dirs = ("/lib64", "/usr/lib/x86_64-linux-gnu", "/usr/lib", "/lib/x86_64-linux-gnu")
    bwrap = shutil.which("bwrap")
    check(bwrap, "test fixture needs bubblewrap with --disable-userns")
    args = [bwrap, "--die-with-parent", "--unshare-user", "--disable-userns",
            "--assert-userns-disabled", "--unshare-net", "--unshare-ipc", "--unshare-pid",
            "--unshare-uts", "--cap-drop", "ALL", "--clearenv", "--proc", "/proc", "--dev", "/dev",
            "--dir", "/usr/bin", "--dir", "/usr/include", "--dir", "/usr/lib", "--dir", "/etc",
            "--symlink", "usr/bin", "/bin", "--symlink", "usr/lib", "/lib", "--symlink", "usr/lib",
            "/lib64", "--tmpfs", "/tmp", "--ro-bind", sdk, prefix, "--bind", work, "/work",
            "--setenv", "PATH", "/absent", "--setenv", "HOME", "/work/home",
            "--setenv", "CX_SDK_STORE", "/work/tools", "--setenv", "CX_TARGET_STORE", "/work/targets"]
    for name in libs:
        source = next((Path(base) / name for base in dirs if (Path(base) / name).is_file()), None)
        check(source, "missing test host runtime " + name)
        args += ["--ro-bind", source.resolve(), "/usr/lib/" + name]

    records = []

    def run(*cmd, mode="host-glibc", driver=False, app=False, error=False, cwd=""):
        request = args + ["--chdir", "/work/" + cwd]
        if mode is not None:
            request += ["--setenv", "CX_LINUX_MODE", mode]
        program = "/work/test-program" if app else prefix + ("/bin/cxc" if driver else "/bin/cx")
        request += ["--", program, *cmd]
        result = subprocess.run(request, stdin=subprocess.DEVNULL, capture_output=True, timeout=720)
        check((result.returncode != 0) == error,
              (cmd, result.returncode, result.stdout[-900:], result.stderr[-900:]))
        records.append({"args": [program, *cmd], "mode": mode, "status": result.returncode,
                        "expectedFailure": error})
        print("rejected" if error else "ok", Path(program).name, *cmd[:3], flush=True)
        if "--json" in cmd:
            return json.loads(result.stdout)
        return result

    (work / "home").mkdir()
    # Both missing and mistyped launcher modes must fail here. They cannot
    # silently select another runtime when the OS denies user namespaces.
    result = run("--version", mode=None, error=True)
    check(b"bwrap" in result.stderr, result.stderr)
    failure = run("--version", mode="typo", error=True)
    check(failure.returncode == 126 and b"CX_LINUX_MODE" in failure.stderr, failure.stderr)
    run("--version")
    if digest:
        verified = run("toolchain", "verify", "--sha256", digest, "--json")
        check(verified[0]["id"] == digest and verified[0]["verification"] == "all files", verified)
    # A C++ exception, iostream and an allocation pull in the compiler runtimes.
    (work / "consumer.cpp").write_text(
        "#include <iostream>\n#include <memory>\n#include <stdexcept>\n"
        "int main(){auto i=std::make_unique<int>(42); try{throw std::runtime_error(\"ok\");}"
        "catch(const std::exception& e){std::cout<<*i<<e.what()<<'\\n';}}\n", encoding="utf8")
    plan = run("--print-plan", "--json", "consumer.cpp", driver=True)
    check("--sysroot=" + prefix + "/sdk" in plan["argv"], plan)
    own = run("--print-plan", "--json", "--sysroot=/custom", "consumer.cpp", driver=True)
    check([x for x in own["argv"] if x.startswith("--sysroot=")] == ["--sysroot=/custom"], own)
    run("consumer.cpp", "-static-libstdc++", "-static-libgcc", "-o", "test-program", driver=True)
    check(run(mode=None, app=True).stdout == b"42ok\n", "program requires libraries outside glibc")
    result = run("run", "consumer.cpp", "--offline", "--json")
    check(result.get("stdout") == "42ok\n", result)
    run("new", "app", "--json")
    app = run("run", "--offline", "-j", "1", "--json", cwd="app")
    check(app.get("stdout") == "Hello, app!\n", app)
    warm = run("build", "--locked", "--offline", "-j", "1", "--json", cwd="app")
    check(warm["compiled"] == 0, warm)
    # Do not count a rejected sandbox as a successful user run.
    blocked = run("run", "--sandbox", "--locked", "--offline", "--json", cwd="app", error=True)
    check(blocked.get("ok") is False or (blocked.get("sandbox") and blocked.get("exitCode", 0) != 0),
          blocked)
    check("Hello, app!" not in blocked.get("stdout", ""), "sandboxed request ran without isolation")
    run("new", "numbers", "--lib", "--json")
    unit = run("test", "--offline", "-j", "1", "--json", cwd="numbers")
    check(unit["passed"] and not unit["failed"], unit)
    return {"format": "cx.host-glibc-test/1", "glibc": os.confstr("CS_GNU_LIBC_VERSION"),
            "hostRuntime": list(libs), "nestedUserNamespaces": False, "hostTools": [],
            "network": False, "manifestSha256": digest, "commands": records}


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("--sdk", type=Path, required=True)
    cli.add_argument("--tmp", type=Path)
    cli.add_argument("--out", type=Path)
    cli.add_argument("--sha256", help="expected toolchain.json digest for a staged distribution")
    args = cli.parse_args()
    sdk = args.sdk.resolve(strict=True)
    if args.sha256:
        check(hashlib.sha256((sdk / "toolchain.json").read_bytes()).hexdigest() == args.sha256,
              "unexpected manifest digest")
    if args.tmp:
        args.tmp.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=args.tmp, prefix="host glibc ") as d:
        report = exercise(sdk, Path(d).resolve(), args.sha256)
    if args.out:
        with args.out.open("x", encoding="utf8") as stream:
            print(json.dumps(report, indent=2), file=stream)
    print("Passed", len(report["commands"]), "commands in a glibc-only root")


if __name__ == "__main__":
    main()
