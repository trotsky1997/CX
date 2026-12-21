#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Prepare pinned local installer metadata for an existing complete host SDK."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import stat

ROOT = Path(__file__).resolve().parents[1]


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def safe(name):
    if not re.fullmatch(r"[A-Za-z0-9_+.,@%=/~-]+", name) or name.startswith("/") or any(x in ("", ".", "..") for x in name.split("/")):
        raise ValueError("unsupported SDK member name: " + repr(name))
    return name


def require_builtin_cpp2(source, data, host):
    prefix = "sdk/usr/lib/cx/lib/cxc/" if host == "linux-x64" else "lib/cxc/"
    compiler = source / prefix
    required = ["libexec/cxc/cppfront" + (".exe" if host == "windows-x64-gnu" else ""),
                "share/cxc/cpp2.json", "share/cxc/licenses/cppfront-LICENSE"]
    required += ["include/cxc/cpp2/" + name for name in (
        "cpp2ad_stack.h", "cpp2regex.h", "cpp2regex.h2", "cpp2taylor.h", "cpp2taylor.h2", "cpp2util.h")]
    if any(not (compiler / name).is_file() for name in required):
        raise ValueError("complete host SDK must include CXC's built-in Cpp2 frontend and all support files")
    sdk = json.loads((compiler / "share/cxc/sdk.json").read_bytes())
    component = json.loads((compiler / "share/cxc/cpp2.json").read_bytes())
    if component.get("schema") != "cxc.cpp2.v1" or component.get("language") != "cx.cpp2/1" or component.get("executable") != required[0] or component.get("include") != "include/cxc/cpp2":
        raise ValueError("CXC built-in Cpp2 component identity is invalid")
    for name in required:
        digest = sha(compiler / name)
        if sdk.get("files", {}).get(name) != digest or data["files"].get(prefix + name, {}).get("sha256") != digest:
            raise ValueError("CXC built-in Cpp2 file is not pinned by both SDK inventories: " + name)
        if name != "share/cxc/cpp2.json" and component.get("files", {}).get(name) != digest:
            raise ValueError("CXC built-in Cpp2 file is not pinned by its component: " + name)


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--sdk", type=Path, required=True)
    p.add_argument("--sdk-sha256", required=True)
    p.add_argument("--version", required=True)
    p.add_argument("--channel", choices=("stable", "preview"), default="preview")
    p.add_argument("--out", type=Path, required=True)
    p.add_argument("--selector", type=Path, help="precompiled static Windows selector for the asset")
    args = p.parse_args()
    if not re.fullmatch(r"[0-9a-f]{64}", args.sdk_sha256) or not re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9.+_-]{0,100}", args.version):
        p.error("provide a lowercase SDK digest and a bounded release version")
    source = args.sdk.resolve(strict=True)
    if args.out.exists() or args.out.is_symlink():
        p.error("output must be a new directory")
    if sha(source / "toolchain.json") != args.sdk_sha256:
        p.error("SDK manifest digest mismatch")
    data = json.loads((source / "toolchain.json").read_bytes())
    host = data["platform"]
    if host not in ("linux-x64", "windows-x64-gnu") or data.get("profile") != "core" or not data.get("cxc"):
        p.error("a complete CXC core application SDK is required")
    require_builtin_cpp2(source, data, host)
    files, links, names = [], [], ["toolchain.json"]
    files.append(sha(source / "toolchain.json") + "\t0\ttoolchain.json\n")
    for name, item in sorted(data["files"].items()):
        safe(name)
        path = source / name
        mode = path.lstat().st_mode
        if "link" in item:
            target = item["link"]
            if not re.fullmatch(r"[A-Za-z0-9_+.,@%=/~-]+", target) or target.startswith("/"):
                raise ValueError("unsupported link target " + repr(target))
            if not stat.S_ISLNK(mode) or os.readlink(path) != target or not path.resolve(strict=True).is_relative_to(source):
                raise ValueError("changed or external SDK link " + name)
            links.append(name + "\t" + target + "\n")
        else:
            if not stat.S_ISREG(mode) or path.parent.resolve() != path.parent or path.stat().st_size != item["size"] or sha(path) != item["sha256"]:
                raise ValueError("changed SDK file " + name)
            if host == "linux-x64" and os.access(path, os.X_OK) != item["executable"]:
                raise ValueError("changed executable mode " + name)
            files.append(item["sha256"] + "\t" + str(int(item["executable"])) + "\t" + name + "\n")
        names.append(name)
    actual = {path.relative_to(source).as_posix() for path in source.rglob("*") if path.is_symlink() or not path.is_dir()}
    if actual != set(names):
        raise ValueError("untracked or missing SDK members")
    script = ROOT / "install" / ("install.sh" if host == "linux-x64" else "install.ps1")
    args.out.mkdir(parents=True)
    sdk = args.out / "sdk"
    shutil.copytree(source, sdk, symlinks=True)
    sdk_digest = args.sdk_sha256
    if host == "windows-x64-gnu":
        if not args.selector or args.selector.read_bytes()[:2] != b"MZ":
            raise ValueError("a precompiled Windows PE selector is required")
        name = "bin/cx-select.exe"
        if name in data["files"]:
            raise ValueError("selector input already exists in the original SDK")
        shutil.copy2(args.selector, sdk / name)
        item = {"size": args.selector.stat().st_size, "sha256": sha(args.selector), "executable": True}
        data["files"][name] = item
        (sdk / "toolchain.json").write_bytes(json.dumps(data, sort_keys=True, separators=(",", ":")).encode("utf-8"))
        sdk_digest = sha(sdk / "toolchain.json")
        files[0] = sdk_digest + "\t0\ttoolchain.json\n"
        files.append(item["sha256"] + "\t1\t" + name + "\n")
        names.append(name)
    # Publisher host must not change the strict LF-delimited wire format.
    (args.out / "files.tsv").write_bytes("".join(files).encode("utf-8"))
    (args.out / "links.tsv").write_bytes("".join(links).encode("utf-8"))
    (args.out / "paths.bin").write_bytes(b"".join(name.encode() + b"\0" for name in sorted(names)))
    shutil.copy2(script, args.out / "installer")
    record = {"format": "cx-install-asset/1", "host": host, "version": args.version,
              "channel": args.channel, "sdk_sha256": sdk_digest,
              "files_sha256": sha(args.out / "files.tsv"), "links_sha256": sha(args.out / "links.tsv"),
              "paths_sha256": sha(args.out / "paths.bin"), "script_sha256": sha(args.out / "installer")}
    payload = "".join(key + " " + value + "\n" for key, value in record.items())
    (args.out / "install.cx").write_bytes(payload.encode("utf-8"))
    print(json.dumps({"format": "cx-install-asset-result/1", "assetFormat": record["format"],
                      "ok": True, "path": str(args.out.resolve()), "inputSdkSha256": args.sdk_sha256,
                      "recordSha256": sha(args.out / "install.cx"),
                      **{key: value for key, value in record.items() if key != "format"}}, sort_keys=True))


if __name__ == "__main__":
    main()
