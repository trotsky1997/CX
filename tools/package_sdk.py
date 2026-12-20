#!/usr/bin/env python3
"""Assemble an offline, relocatable CX workstation from an Arch Linux installation.

The host package database determines the files and versions. Only installed
toolchain components and CX inputs are considered. No downloads or package
installation occur while assembling the SDK.
"""

from __future__ import annotations
import argparse
import hashlib
import json
import os
import runpy
from pathlib import Path
import re
import shutil
import stat
import subprocess
import sys
import tempfile

source = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("prefix", type=Path, help="new staging directory on a native Linux filesystem")
parser.add_argument("--host", type=Path, required=True, help="joint CX and CXC stage 2 prefix")
parser.add_argument("--refresh-cx", action="store_true", help="refresh just CX in a previous staging tree")
parser.add_argument("--archive-source", type=Path,
                    help="use a hash-pinned, reduced libarchive source release in a new SDK")
parser.add_argument("--legacy-perl", action="store_true",
                    help="include Perl for historical project-specific generation scripts")
args = parser.parse_args()
if args.refresh_cx and (args.archive_source or args.legacy_perl):
    parser.error("select archive and optional tool inputs when assembling a fresh SDK")
args.host = args.host.resolve(strict=True)
proof = runpy.run_path(str(source / "tools/verify_host.py"))["verify"](args.host, "linux")
args.bin = args.host / "bin"
args.cxc = args.host / "lib/cxc"
prefix = args.prefix.absolute()
tree = prefix / "sdk"
catalog = prefix / "toolchain.json"
if os.uname().machine != "x86_64" or sys.platform != "linux":
    sys.exit("building this SDK requires Linux x86_64")
if args.refresh_cx:
    if not catalog.is_file() or json.loads(catalog.read_text()).get("format") != "cx-sdk/1":
        sys.exit("no existing CX SDK at this prefix")
elif prefix.exists():
    sys.exit(f"choose an unused SDK destination, {prefix} exists")
prefix.mkdir(parents=True, exist_ok=True)
packages = set()
seen = set()
pending: list[Path] = []


def command(*argv):
    return subprocess.check_output(argv, text=True, env={**os.environ, "LC_ALL": "C"}).strip()


def digest(path):
    with path.open("rb") as handle:
        return hashlib.file_digest(handle, "sha256").hexdigest()


def install(src: Path, dst=None):
    if dst is None:
        dst = tree / src.relative_to("/")
    if dst in seen:
        return
    if not src.exists() and not src.is_symlink():
        raise FileNotFoundError(src)
    seen.add(dst)
    dst.parent.mkdir(parents=True, exist_ok=True)
    if dst.is_symlink() or dst.is_file():
        dst.unlink()
    if src.is_symlink():
        target = src.resolve(strict=True)
        if not target.is_relative_to("/usr"):
            raise ValueError(f"link outside /usr: {src}")
        target_dest = tree / target.relative_to("/")
        if target.is_dir():
            if not target_dest.exists():
                return
        else:
            install(target)
        dst.symlink_to(os.path.relpath(target_dest, dst.parent))
        return
    if not src.is_file():
        raise ValueError(f"expected regular file {src}")
    shutil.copyfile(src, dst)
    dst.chmod(0o755 if src.stat().st_mode & stat.S_IXUSR else 0o644)
    if os.access(src, os.X_OK) or ".so" in src.name:
        with src.open("rb") as handle:
            if handle.read(4) == b"\x7fELF":
                pending.append(src)


def packaged(name, allowed):
    for raw in command("pacman", "-Qlq", name).splitlines():
        if (
            not raw.startswith("/usr/")
            or raw.endswith("/")
            or "/32/" in raw
            or "/lib32/" in raw
            or "/x32/" in raw
            or "/__pycache__/" in raw
            or "/site-packages/" in raw
            or raw.endswith(".pyc")
            or not allowed(raw)
        ):
            continue
        p = Path(raw)
        if not p.is_dir() and p.exists():
            install(p)
    packages.add(name)


def own(p):
    result = subprocess.run(
        ["pacman", "-Qoq", str(p)], stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True
    )
    if not result.returncode:
        packages.update(result.stdout.strip().splitlines())


def shared_dependencies():
    scanned = set()
    while pending:
        elf = pending.pop()
        if elf in scanned:
            continue
        scanned.add(elf)
        output = command("readelf", "-dW", str(elf))
        for lib in re.findall(r"\(NEEDED\).*?\[(.*?)\]", output):
            candidate = Path("/usr/lib") / lib
            if not candidate.is_file():
                # Some packaged executables carry a private library directory.
                found = re.search(re.escape(lib) + r" => (/\S+)", command("ldd", str(elf)))
                if not found or not Path(found[1]).resolve().is_relative_to("/usr"):
                    raise SystemExit(f"missing dependency {lib} for {elf}")
                candidate = Path(found[1])
            dst = tree / candidate.relative_to("/")
            if dst not in seen:
                own(candidate)
                install(candidate)


def copy_cx():
    local_input = runpy.run_path(str(source / "tools/release_inputs.py"))["local_input"]
    home = tree / "usr/lib/cx"
    home.mkdir(parents=True, exist_ok=True)
    # Mount targets for the opt-in external CUDA toolkit and driver.
    for name in ("cx-host", "cx-nvidia", "wsl"):
        folder = tree / "usr/lib" / name
        folder.mkdir(exist_ok=True)
        if folder.is_symlink() or any(p.name != ".mount" or p.is_symlink() for p in folder.iterdir()):
            raise SystemExit(f"unexpected files at SDK mount target {folder}")
        (folder / ".mount").write_text("Reserved for CX_CUDA_SDK=1.\n")
    for tool in ("cx", "cx-clang-worker"):
        src = args.bin / tool
        install(src.resolve(), home / "bin" / tool)
        (home / "bin" / tool).chmod(0o755)
    for folder in ["support", "schema", "cx-index", "examples", "third_party/licenses"]:
        dest = home / folder
        if dest.exists():
            if dest.is_symlink() or not dest.resolve().is_relative_to(home.resolve()):
                raise SystemExit(f"invalid SDK layout at {dest}")
            shutil.rmtree(dest)
        for f in sorted((source / folder).rglob("*")):
            if (not f.is_file() or ".cx" in f.parts or f.name in ("cx.lock", ".cx-index.lock")
                    or local_input(f)):
                continue
            if f.is_symlink():
                raise ValueError(f"unexpected symlink in CX inputs: {f}")
            target = dest / f.relative_to(source / folder)
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(f, target)
            target.chmod(0o644)
    inc = home / "third_party/include/nlohmann/json.hpp"
    inc.parent.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(source / "third_party/include/nlohmann/json.hpp", inc)
    (prefix / "bin").mkdir(exist_ok=True)
    shutil.copyfile(args.host / "self-host.json", home / "self-host.json")
    launcher = prefix / "bin/cx"
    if launcher.is_symlink() or launcher.is_file():
        launcher.unlink()
    shutil.copy2(args.bin / "cx-launcher", launcher)


if not args.refresh_cx:
    tools = (
        "gcc g++ cc c++ gcc-ar gcc-nm gcc-ranlib gcov as ld ar nm objcopy "
        "objdump readelf strip ranlib gprof c++filt size gdb clang clang++ clang-scan-deps "
        "clangd clang-format clang-repl clang-tidy bwrap tar timeout env curl sh bash python3 "
        "gzip zstd git git-upload-pack dirname basename mkdir rm uname cat cp find sed grep "
        "diff time llvm-cov llvm-profdata llvm-symbolizer"
    ).split()
    if args.legacy_perl:
        tools.append("perl")
    for name in tools:
        f = Path("/usr/bin") / name
        if not f.is_file():
            raise SystemExit(f"install {name} before packaging")
        install(f)
        own(f)
    for name in ("git", "git-upload-pack", "git-remote-http", "git-remote-https"):
        install(Path("/usr/lib/git-core") / name)
    # The launcher binds the SDK at /usr. HTTPS uses the host /etc/ssl trust policy.
    ast = Path(shutil.which("ast-grep") or "/usr/bin/ast-grep").resolve(strict=True)
    install(ast, tree / "usr/bin/ast-grep")
    packaged(
        "gcc",
        lambda p: p.startswith(("/usr/include/c++/", "/usr/lib/gcc/", "/usr/lib/lib", "/usr/share/gcc/")),
    )
    for package in [
        "glibc",
        "linux-api-headers",
        "libgcc",
        "libstdc++",
        "libatomic",
        "libasan",
        "liblsan",
        "libtsan",
        "libubsan",
        "libgomp",
        "libquadmath",
    ]:
        packaged(
            package,
            lambda p: p.startswith(("/usr/include/", "/usr/lib/"))
            and "/locale/" not in p
            and "/gconv/" not in p,
        )
    packaged(
        "clang",
        lambda p: p.startswith(
            ("/usr/lib/clang/", "/usr/share/clang/", "/usr/include/clang/", "/usr/include/clang-c/")
        ),
    )
    # Headers and linker names used by the native cx.toml bootstrap.
    for package in ("llvm", "libyaml", "openssl", "sqlite") + (() if args.archive_source else ("libarchive",)):
        packaged(package, lambda p: p.startswith("/usr/include/"))
    for linker_name in ("libclang-cpp", "libLLVM", "libyaml", "libcrypto", "libsqlite3", "libarchive"):
        if linker_name == "libarchive" and args.archive_source:
            continue
        lib = Path("/usr/lib") / (linker_name + ".so")
        own(lib)
        install(lib)
    packaged(
        "python",
        lambda p: p.startswith("/usr/lib/python")
        and not any(q in p for q in ("/test/", "/idlelib/", "/tkinter/", "/turtledemo/"))
        and not Path(p).name.startswith("_tkinter.") and not p.endswith(".a"),
    )
    packaged("gdb", lambda p: p.startswith("/usr/share/gdb/") and "/system-gdbinit/" not in p)
    if args.legacy_perl:
        packaged(
            "perl", lambda p: p.startswith(("/usr/share/perl5/", "/usr/lib/perl5/")) and "/core_perl/" in p
        )
    packaged("binutils", lambda p: p.startswith("/usr/lib/ldscripts/"))
    (tree / "usr/lib64").symlink_to("lib")
    (tree / "usr/bin/cx").symlink_to("../lib/cx/bin/cx")
else:
    packages.update(json.loads(catalog.read_text())["packages"])
copy_cx()
# The optional WASI driver loads libedit. Its terminfo dependency uses
# the compatibility SONAME even when GDB already pulled in ncursesw.
terminfo = Path("/usr/lib/libtinfo.so.6")
install(terminfo)
own(terminfo)
cxc = tree / "usr/lib/cx/lib/cxc"
compiler = runpy.run_path(str(source / "tools/cxc_sdk.py"))["stage"](args.cxc, cxc, "linux", workstation=True)
if compiler:
    for app in [cxc / "bin/cxc",cxc / "bin/cxc-native",
                cxc / "libexec/gcc/x86_64-pc-linux-gnu/17.0.0/cc1plus"]:
        pending.append(app)
    driver = prefix / "bin/cxc"
    if driver.is_symlink() or driver.is_file():
        driver.unlink()
    shutil.copy2(prefix / "bin/cx",driver)
archive_record = {}
if args.archive_source:
    recipe = runpy.run_path(str(source / "tools/archive_runtime.py"))
    name = recipe["SONAME"]
    with tempfile.TemporaryDirectory(dir=prefix.parent) as temp:
        part = Path(temp)
        archive_record = recipe["build"](args.archive_source, part)
        lib = tree / "usr/lib" / name
        shutil.copy2(part / name, lib)
        seen.add(lib)
        pending.append(lib)
        (tree / "usr/lib/libarchive.so").symlink_to(name)
        for header in ("archive.h", "archive_entry.h"):
            install(part / header, tree / "usr/include" / header)
        for document in ("COPYING", "archive.json"):
            install(part / document, tree / "usr/share/licenses/libarchive" / document)
elif args.refresh_cx:
    archive_record = json.loads(catalog.read_bytes()).get("archiveRuntime", {})
    if archive_record:
        lib = tree / "usr/lib/libarchive.so.13"
        if lib.is_symlink() or digest(lib) != archive_record["librarySha256"]:
            raise ValueError("changed archive runtime")
        seen.add(lib)
        pending.append(lib)
shared_dependencies()
license_root = tree / "usr/share/licenses"
license_root.mkdir(exist_ok=True, parents=True)
for pkg in sorted(packages | {"spdx"}):
    src = Path("/usr/share/licenses") / pkg
    if not src.is_dir():
        continue
    for f in src.rglob("*"):
        if f.is_file():
            out = license_root / pkg / f.relative_to(src)
            out.parent.mkdir(exist_ok=True, parents=True)
            shutil.copyfile(f, out)
info = {}
for name in sorted(packages):
    package = command("pacman", "-Qi", name)
    fields = {
        k.strip(): v.strip()
        for k, v in [
            line.split(":", 1) for line in package.splitlines() if ":" in line and not line[0].isspace()
        ]
    }
    info[name] = {
        "version": fields["Version"],
        "license": fields.get("Licenses"),
        "upstream": fields.get("URL"),
        "packaging": "https://gitlab.archlinux.org/archlinux/packaging/packages/" + name,
    }
files = {}
for f in sorted(prefix.rglob("*")):
    if f == catalog:
        continue
    key = f.relative_to(prefix).as_posix()
    if f.is_symlink():
        if not f.resolve(strict=True).is_relative_to(prefix):
            raise SystemExit("invalid link " + key)
        files[key] = {"link": os.readlink(f)}
    elif f.is_file():
        files[key] = {
            "sha256": digest(f),
            "size": f.stat().st_size,
            "executable": bool(f.stat().st_mode & stat.S_IXUSR),
        }
record = {
    "format": "cx-sdk/1",
    "platform": "linux-x64",
    "entry": "bin/cx",
    "compiler": command("g++", "-dumpfullversion"),
    "clang": command("clang++", "--version").splitlines()[0],
    "cx": command(args.bin / "cx", "--version"),
    "astGrep": command("ast-grep", "--version"),
    "packages": info,
    "selfHost": proof,
    "files": files,
}
if archive_record:
    record["archiveRuntime"] = archive_record
record.update(compiler)
catalog.write_text(json.dumps(record, indent=2, sort_keys=True) + "\n")
print(f"Packaged {len(files)} files from {len(info)} system packages")
print("Manifest SHA-256", digest(catalog))
