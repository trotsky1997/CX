#!/usr/bin/env python3
"""Create a relocatable GCC cross toolchain and QEMU user runner. No dpkg scripts are run."""

import argparse
import concurrent.futures
import hashlib
import io
import json
import os
from pathlib import Path
import posixpath
import shutil
import stat
import subprocess
import tarfile

HERE = Path(__file__).resolve().parent
PINS = HERE / "linux-arm64.json"


def digest(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def safe_extract(item, dest):
    if item.issym() and item.linkname.startswith("/"):
        target = posixpath.relpath(item.linkname.lstrip("/"), posixpath.dirname(item.name))
        item = item.replace(linkname=target)
    return tarfile.data_filter(item, dest)


def package(args):
    pins = json.loads(PINS.read_text())
    destination = args.destination.absolute()
    destination.mkdir(parents=True, exist_ok=False)
    archive = args.debs.absolute()
    archive.mkdir(parents=True, exist_ok=True)

    def acquire(name):
        entry = pins[name]
        path = archive / (name + ".deb")
        if not path.is_file() and args.fetch:
            part = path.with_suffix(".download")
            subprocess.run(
                [
                    "curl",
                    "--proto",
                    "=https",
                    "-LfsS",
                    "--retry",
                    "2",
                    "https://deb.debian.org/debian/" + entry["Filename"],
                    "-o",
                    str(part),
                ],
                check=True,
            )
            if digest(part) != entry["SHA256"]:
                raise ValueError("download digest mismatch for " + name)
            part.replace(path)
        if not path.is_file() or digest(path) != entry["SHA256"]:
            raise ValueError(f"missing or invalid package {path}. See {PINS}")
        return path

    with concurrent.futures.ThreadPoolExecutor(5) as pool:
        packages = list(pool.map(acquire, pins))
    for path in packages:
        members = subprocess.check_output(["ar", "t", path], text=True).splitlines()
        data = next(s for s in members if s.startswith("data.tar"))
        with tarfile.open(fileobj=io.BytesIO(subprocess.check_output(["ar", "p", path, data]))) as tar:
            tar.extractall(destination, filter=safe_extract)
    # The driver interprets a relative source-path relative to the manifest.
    # Keep all ARM headers independent of the host libstdc++ installation.
    modules = destination / "usr/lib/gcc-cross/aarch64-linux-gnu/16/libstdc++.modules.json"
    spec = json.loads(modules.read_text())
    for mod in spec["modules"]:
        source = destination / "usr/aarch64-linux-gnu/include/c++/16/bits" / Path(mod["source-path"]).name
        if not source.is_file():
            raise FileNotFoundError(source)
        mod["source-path"] = os.path.relpath(source, modules.parent)
    modules.write_text(json.dumps(spec, indent=2) + "\n")
    bin_dir = destination / "bin"
    bin_dir.mkdir()
    qemu = args.qemu.resolve(strict=True)
    if "INTERP" in subprocess.check_output(["readelf", "-l", qemu], text=True):
        raise RuntimeError("a statically linked qemu-aarch64 is required")
    shutil.copy2(qemu, bin_dir / "qemu-aarch64-static")
    shutil.copy2(PINS, destination / "packages.json")
    for name in ("qemu-common", "qemu-user-static", "qemu-user-static-binfmt"):
        folder = Path("/usr/share/licenses") / name
        if folder.is_dir():
            shutil.copytree(folder, destination / "licenses" / name)
    for name in (
        "GPL-2.0-only",
        "GPL-2.0-or-later",
        "GPL-3.0-only",
        "GPL-3.0-or-later",
        "GCC-exception-3.1",
    ):
        notice = Path("/usr/share/licenses/spdx") / (name + ".txt")
        if notice.is_file():
            (destination / "licenses").mkdir(exist_ok=True)
            shutil.copy2(notice, destination / "licenses")
    # Optional manuals, libcc1 and doc references may point into uninstalled packages.
    for p in destination.rglob("*"):
        if p.is_symlink() and not p.exists():
            p.unlink()
    for tool in ("g++-16", "gcov-16", "ar", "nm", "gprof", "objdump", "strip"):
        name = "aarch64-linux-gnu-" + tool
        driver = bin_dir / name
        driver.write_text(
            '#!/bin/sh\nset -eu\nroot=$(CDPATH= cd -P -- "${0%/*}/.." && pwd)\n'
            'export LD_LIBRARY_PATH="$root/usr/lib/x86_64-linux-gnu"\n'
            'exec "$root/usr/bin/'
            + name
            + '" '
            + ('--sysroot="$root" ' if tool == "g++-16" else "")
            + '"$@"\n'
        )
        driver.chmod(0o755)
    files = {}
    for p in sorted(destination.rglob("*")):
        key = p.relative_to(destination).as_posix()
        if p.is_symlink():
            if p.readlink().is_absolute() or not p.resolve(strict=True).is_relative_to(destination):
                raise ValueError("unsafe symbolic link " + key)
            files[key] = {"link": str(p.readlink())}
        elif p.is_file():
            executable = bool(p.stat().st_mode & stat.S_IXUSR)
            p.chmod(0o755 if executable else 0o644)
            files[key] = {"sha256": digest(p), "size": p.stat().st_size, "executable": executable}
    manifest = destination / "toolchain.json"
    driver = "bin/aarch64-linux-gnu-g++-16"
    version = subprocess.check_output([destination / driver, "-dumpfullversion"], text=True).strip()
    data = {
        "format": "cx-target/1",
        "platform": "linux-x64",
        "target": "linux-arm64",
        "entry": driver,
        "compiler": "gcc " + version,
        "runner": "bin/qemu-aarch64-static",
        "runnerVersion": subprocess.check_output([qemu, "--version"], text=True).splitlines()[0],
        "files": files,
    }
    manifest.write_text(json.dumps(data, separators=(",", ":"), sort_keys=True) + "\n")
    print(digest(manifest), str(manifest))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("destination", type=Path)
    parser.add_argument(
        "--debs", type=Path, required=True, help="Local directory of pinned Debian archives"
    )
    parser.add_argument(
        "--fetch", action="store_true", help="Download missing pinned Debian archives via HTTPS"
    )
    parser.add_argument("--qemu", type=Path, default=Path("/usr/bin/qemu-aarch64-static"))
    package(parser.parse_args())
