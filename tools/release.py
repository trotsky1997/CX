#!/usr/bin/env python3
"""Create local CX archives from a tested host build and existing Linux toolchain roots."""

from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path
import runpy
import shutil
import subprocess
import tempfile

SOURCE = Path(__file__).resolve().parents[1]


def sha(file: Path) -> str:
    with file.open("rb") as handle:
        return hashlib.file_digest(handle, "sha256").hexdigest()


def pack(tree: Path, output: Path):
    tar = [
        "tar",
        "--sort=name",
        "--mtime=@0",
        "--owner=0",
        "--group=0",
        "--numeric-owner",
        "--format=gnu",
        "-cf",
        "-",
        "--",
        tree.name,
    ]
    compressor = ["gzip", "-n", "-6"] if output.suffix == ".gz" else ["zstd", "-q", "-T4", "-8", "-c"]
    with (
        output.open("xb") as target,
        subprocess.Popen(tar, cwd=tree.parent, stdout=subprocess.PIPE) as stream,
    ):
        try:
            subprocess.run(compressor, stdin=stream.stdout, stdout=target, check=True)
        finally:
            stream.stdout.close()
        if stream.wait():
            raise RuntimeError(f"tar failed for {tree.name}")
    print(f"{output.name}   {output.stat().st_size:,} bytes", flush=True)


def verify_mingw(tree: Path, host: Path, info: dict):
    """Bind the optional Windows cross driver to both released producers."""
    if (info.get("target") != "windows-x64-gnu" or info.get("triple") != "x86_64-w64-mingw32"
            or info.get("entry") != "bin/cxc" or info.get("runner") != "external"):
        raise ValueError("expected a Linux-hosted Windows x64 target pack")
    files = info["files"]
    seen = set()
    for p in tree.rglob("*"):
        name = p.relative_to(tree).as_posix()
        if name == "toolchain.json" and not p.is_symlink():
            continue
        if p.is_symlink():
            if p.readlink().is_absolute() or not p.resolve(strict=True).is_relative_to(tree):
                raise ValueError("unsafe cross link " + name)
            record = {"link": str(p.readlink())}
        elif p.is_dir():
            continue
        elif p.is_file():
            record = {"size": p.stat().st_size, "sha256": sha(p),
                      "executable": bool(p.stat().st_mode & 0o111)}
        else:
            raise ValueError("unexpected cross input " + name)
        if record != files.get(name):
            raise ValueError("changed cross input " + name)
        seen.add(name)
    if seen != set(files):
        raise ValueError("incomplete cross target inventory")
    report = json.loads((tree / "share/cxc/cross-driver.json").read_bytes())
    generation = report["first"]
    sdk = host / "lib/cxc"
    source = sha(sdk / "share/cxc/gcc-source.json")
    if (report["schema"] != "cxc.cross-driver.v1" or report["target"] != info["triple"]
            or generation != report["second"] or generation["cx"] != sha(host / "bin/cx")
            or generation["producer"] != sha(sdk / "bin/cxc")
            or generation["driver"] != sha(tree / "bin/cxc")
            or generation["hosted"]["frontendSha256"] != sha(sdk / "libexec/gcc/x86_64-pc-linux-gnu/17.0.0/cc1plus")
            or generation["hosted"]["librarySha256"] != sha(sdk / "share/cxc/library.json")
            or generation["hosted"]["gccSourceSha256"] != source
            or generation["crossInputs"]["gcc-source"] != source
            or sha(tree / "share/cxc/gcc-source.json") != source
            or generation["flags"] != runpy.run_path(str(SOURCE / "tools/verify_host.py"))["FLAGS"]):
        raise ValueError("cross driver was not built twice by these CX and CXC producers")


def release(args):
    destination = args.out.absolute()
    if destination.exists() or destination.is_symlink():
        raise ValueError("choose a new output directory")
    if destination.resolve().is_relative_to(SOURCE):
        raise ValueError("stage releases outside the source tree")
    destination.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=destination.parent, prefix="cx-release-") as work:
        work = Path(work)
        files = work / "delivery"
        files.mkdir()
        host = args.host.resolve(strict=True)
        proof = runpy.run_path(str(SOURCE / "tools/verify_host.py"))["verify"](host, "linux")
        if not any((args.sdk, args.target, args.mingw)):
            raise ValueError("choose an application toolchain or an optional target to publish")
        for origin, folder, filename, format_name in [
            (args.sdk, "cx", "cx-linux-x64", "cx-sdk/1"),
            (args.target, "linux-arm64", "cx-linux-arm64-target", "cx-target/1"),
            (args.mingw, "windows-x64-gnu", "cx-linux-x64-to-windows-x64-target", "cx-target/1"),
        ]:
            if origin is None:
                continue
            origin = origin.resolve(strict=True)
            info = json.loads((origin / "toolchain.json").read_text())
            if info["format"] != format_name or info["platform"] != "linux-x64":
                raise ValueError(f"unexpected toolchain type for {folder}")
            if folder == "cx":
                if info.get("selfHost") != proof or sha(origin / "bin/cx") != sha(host / "bin/cx-launcher"):
                    raise RuntimeError("SDK was not packaged from this bootstrap")
                if sha(origin / "sdk/usr/lib/cx/lib/cxc/bin/cxc") != sha(host / "lib/cxc/bin/cxc"):
                    raise RuntimeError("staged compiler does not match the second generation")
                for driver in ("cx", "cx-clang-worker"):
                    if sha(origin / "sdk/usr/lib/cx/bin" / driver) != sha(host / "bin" / driver):
                        raise RuntimeError(f"refresh the staged SDK, {driver} differs")
                publish = runpy.run_path(str(SOURCE / "tools/core_sdk.py"))["publish"]
                report = publish(origin, sha(origin / "toolchain.json"), files)
                print(f"{report['file']}   {report['bytes']:,} bytes", flush=True)
                continue
            elif folder == "windows-x64-gnu":
                verify_mingw(origin, host, info)
            elif info["target"] != "linux-arm64":
                raise ValueError("expected a Linux ARM64 target pack")
            # Release each unpacked staging tree after archiving. Peak
            # scratch space scales with the largest selected pack.
            with tempfile.TemporaryDirectory(dir=work) as scratch:
                tree = Path(scratch) / folder
                shutil.copytree(origin, tree, symlinks=True)
                manifest = f"{folder}/toolchain.json"
                pin = sha(tree / "toolchain.json")
                (files / (filename + ".toolchain.sha256")).write_text(f"{pin}  {manifest}\n")
                pack(tree, files / (filename + ".tar.zst"))
        sums = [f"{sha(item)}  {item.name}\n" for item in sorted(files.iterdir())]
        (files / "SHA256SUMS").write_text("".join(sums))
        subprocess.run(["sha256sum", "-c", "SHA256SUMS"], cwd=files, check=True)
        files.rename(destination)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--host", type=Path, required=True, help="joint CX and CXC stage 2 prefix")
    parser.add_argument("--sdk", type=Path, help="maintainer staging tree from which to select the app toolchain")
    parser.add_argument("--target", type=Path, help="Linux ARM64 pack root with toolchain.json")
    parser.add_argument("--mingw", type=Path, help="Windows x64 pack built by this Linux host pair")
    parser.add_argument("--out", type=Path, required=True, help="new staging directory on Linux")
    release(parser.parse_args())
