#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Build independent CX and installed CXC header probes. Capture ordinary Native evidence on Linux."""

import argparse
import gzip
import hashlib
import json
import re
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

MANIFEST = "18e58e914c56f34c6aa2016ab166a72427e2f253c128e61e5ec6ae51767fa43a"
CX_HEADERS = "4a713ebdd1803bf478a8cd53bb9a5a4e479bd707bc6e130ae42f37fefd79e961"
# Same set as tests/s34_native_core_headers_cli.py. The umbrella intentionally
# excludes the Strict and separately linked named-module interfaces.
CORE = {"cx/core.hpp"} | {
    "cx/core/" + name + ".hpp"
    for name in [
        "bounded_buffer",
        "bounded_regex",
        "bounded_utf8",
        "byte_buffer",
        "byte_storage",
        "byte_text",
        "core_scalar_api",
        "regex_match",
        "regex_storage",
        "resource",
        "resource_slot",
        "scalar_buffer_storage",
        "scalar_collection_storage",
        "scalar_csv",
        "scalar_matrix",
        "scalar_matrix_storage",
        "scalar_numeric",
        "scalar_numeric_bounds",
        "scalar_regex",
        "scalar_result",
        "scalar_result_storage",
        "scalar_ring",
        "scalar_static_vec",
        "strict",
    ]
}
PACKED = ("probe.o", "deps.json", "trace.json")
OUTPUTS = (*PACKED, "diag.json", "stdout", "stderr")
FLAGS = (
    "-std=c++29",
    "--backend=native",
    "--compile-device=cpu",
    "--target=linux",
    "-ffreestanding",
    "-nostdinc",
    "-nostdinc++",
    "-O0",
    "-fdiagnostics-color=never",
    "--sdk-component=freestanding-runtime",
    "-D__CX_NATIVE_SYSTEM_ABI__=1",
    "-fno-strict-aliasing",
    "-fpattern-matching",
    "-freflection",
    "-fcontracts",
    "-fcontract-evaluation-semantic=enforce",
)


def require(check, message):
    if not check:
        raise ValueError(message)


def digest(data):
    return hashlib.sha256(data).hexdigest()


def field_list(pairs):
    fields = dict(pairs)
    require(len(fields) == len(pairs), "duplicate JSON key")
    return fields


def doc(data):
    return json.loads(data, object_pairs_hook=field_list)


def encode(data):
    return json.dumps(data, sort_keys=True, separators=(",", ":")).encode()


def save(path, data):
    path.write_bytes(encode(data) + b"\n")


def read(path):
    require(path.is_file() and not path.is_symlink() and path.resolve() == path, f"missing or linked source {path}")
    return path.read_bytes()


def inventory(cx, sdk):
    raw = read(sdk / "share/cxc/sdk.json")
    manifest = doc(raw)
    require(digest(encode(manifest)) == MANIFEST, "unexpected SDK manifest, review the profile")
    usr = sdk / "sysroot/usr"
    for name in manifest["files"]:
        p = sdk / name
        require(p.is_file() and p.resolve() == p, f"absent SDK entry {name}")
    installed = {p.relative_to(sdk).as_posix() for p in usr.rglob("*") if not p.is_dir() or p.is_symlink()}
    require(installed == set(manifest["files"]) - {"bin/cxc"}, "SDK omits or exposes unlisted files")
    files = {}
    roots = {}

    def register(name, kind, role, root, path):
        require(name not in files and re.fullmatch(r"[A-Za-z0-9_./+-]+", name), f"duplicate name {name}")
        data = read(path)
        files[name] = {
            "root": root,
            "path": path.relative_to(sdk if root == "sdk" else cx).as_posix(),
            "bytes": len(data),
            "sha256": digest(data),
            "component": kind,
            "role": role,
        }

    for rel, info in sorted(manifest["files"].items()):
        if "/include/" in rel:
            path = sdk / rel
            root, name = rel.split("/include/")
            component = "base" if root == "sysroot/usr" else Path(root).name
            role = "sdk-helper" if name.startswith("cx/") else "sdk-entry"
            require(info["kind"].endswith("header"), "unexpected header type")
            register(name, component, role, "sdk", path)
            roots[component] = root + "/include"
    headers = cx / "support/cx"
    names = sorted(p.relative_to(cx / "support").as_posix() for p in headers.rglob("*.hpp"))
    require(CORE <= set(names) and digest(encode(names)) == CX_HEADERS, "CX public/auxiliary set drift")
    for name in names:
        role = "cx-core" if name in CORE else ("cx-entry" if name.count("/") == 1 else "cx-support")
        register(name, name.split("/")[1].split(".")[0], role, "cx", cx / "support" / name)
    for path in sorted(headers.rglob("*")):
        if path.suffix in (".ipp", ".inc"):
            name = path.relative_to(cx / "support").as_posix()
            register(name, name.split("/")[1], "fragment", "cx", path)
    register("cx/json.hpp", "compat", "adapter", "cx", cx / "examples/core-next/compat/cx/json.hpp")
    register("nlohmann/json.hpp", "nlohmann", "vendor", "cx", cx / "third_party/include/nlohmann/json.hpp")
    return {
        "driverSha256": digest(read(sdk / "bin/cxc")),
        "manifestSha256": digest(raw),
        "roots": roots,
        "files": files,
    }


def select(files, only):
    names = sorted(n for n, r in files.items() if r["role"] in ("cx-core", "cx-entry", "sdk-entry"))
    if only:
        require(len(only) == len(set(only)) and set(only) <= set(names), "unknown or duplicate selection")
        return sorted(only)
    return names


def source(name):
    return f"#include <{name}>\nint cx_header_probe() {{return 42;}}\n".encode()


def command(cx, sdk, d, owner):
    args = [str(sdk / "bin/cxc"), *FLAGS, "--sysroot=" + str(sdk / "sysroot")]
    if owner == "cx":
        for root in ("support", "examples/core-next/compat", "third_party/include"):
            args.extend(("-I", str(cx / root)))
    return args + [
        f"--native-include-trace={d}/trace.json",
        f"--dependency-facts={d}/deps.json",
        f"--diagnostic-facts={d}/diag.json",
        "-c",
        str(d / "probe.cpp"),
        "-o",
        str(d / "probe.o"),
    ]


def describe(cx, sdk, out, catalog, only):
    names = select(catalog["files"], only)
    return {
        "schema": "cx.s40header-public-probes.v1",
        "partial": bool(only),
        "reusable": False,
        "cx": str(cx),
        "sdk": str(sdk),
        "out": str(out),
        "inventory": catalog,
        "actions": [
            {
                "name": n,
                "sourceSha256": digest(source(n)),
                "argv": command(cx, sdk, out / f"p{i:04d}", catalog["files"][n]["root"]),
            }
            for i, n in enumerate(names)
        ],
    }


def build(task):
    d, a = task
    with (d / "stdout").open("xb") as out, (d / "stderr").open("xb") as err:
        run = subprocess.run(
            a["argv"],
            cwd=d,
            env={"LC_ALL": "C", "NO_COLOR": "1", "PATH": str(Path(a["argv"][0]).parent)},
            timeout=240,
            check=False,
            stdout=out,
            stderr=err,
            stdin=subprocess.DEVNULL,
        )
    outputs = {}
    for name in OUTPUTS:
        path = d / name
        if path.is_file():
            data = read(path)
            outputs[name] = digest(data)
            if name in PACKED:
                path.with_suffix(path.suffix + ".gz").write_bytes(gzip.compress(data, compresslevel=1, mtime=0))
                path.unlink()
    result = {"action": a, "returncode": run.returncode, "sha256": outputs}
    save(d / "run.json", result)
    if run.returncode:
        print(d.name, a["name"], run.returncode, read(d / "stderr").decode(errors="replace")[:250], flush=True)
    return {"name": a["name"], "runSha256": digest(read(d / "run.json")), "returncode": run.returncode}


def run(args):
    cx = args.cx.resolve(strict=True)
    sdk = args.sdk.resolve(strict=True)
    out = args.output.resolve()
    require(not (out.is_relative_to(sdk) or out.is_relative_to(cx)), "output overlaps source")
    catalog = inventory(cx, sdk)
    plan = describe(cx, sdk, out, catalog, args.only)
    out.mkdir(parents=True)
    save(out / "plan.json", plan)
    tasks = []
    for i, a in enumerate(plan["actions"]):
        d = out / f"p{i:04d}"
        d.mkdir()
        (d / "probe.cpp").write_bytes(source(a["name"]))
        tasks.append((d, a))
    print(len(tasks), "probes", catalog["driverSha256"], flush=True)
    if args.plan:
        return 0
    actions = []
    with ThreadPoolExecutor(max_workers=args.jobs) as pool:
        for item in pool.map(build, tasks):
            actions.append(item)
            if len(actions) % 25 == 0:
                print(len(actions), len(tasks), flush=True)
    require(catalog == inventory(cx, sdk), "source or SDK changed during capture")
    failures = sum(a["returncode"] != 0 for a in actions)
    save(
        out / "capture.json",
        {
            "schema": "cx.s40header-public-run.v1",
            "planSha256": digest(read(out / "plan.json")),
            "actions": actions,
            "failed": failures,
            "reusable": False,
        },
    )
    print(len(actions), "attempts", failures, "failed")
    return int(bool(failures))


def main():
    p = argparse.ArgumentParser(description=__doc__)
    for name in ("cx", "sdk", "output"):
        p.add_argument("--" + name, type=Path, required=True)
    p.add_argument("--only", action="append", help="probe a particular public spelling; repeatable, always partial")
    p.add_argument("--jobs", type=int, default=1, choices=range(1, 5))
    p.add_argument("--plan", action="store_true", help="generate but do not compile")
    try:
        return run(p.parse_args())
    except (OSError, ValueError, subprocess.TimeoutExpired) as e:
        p.error(str(e))


if __name__ == "__main__":
    sys.exit(main())
