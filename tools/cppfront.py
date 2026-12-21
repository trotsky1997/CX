#!/usr/bin/env python3
"""Build a relocatable, optional cppfront extension from a local upstream tree.

Never fetches, executes an upstream build script, or changes an installed CX SDK.
Only the allowlisted, verified bytes are staged for compilation and distribution.
"""
import argparse
import gzip
import hashlib
import json
import os
import shutil
import subprocess
import sys
import tarfile
import tempfile
import zipfile
from pathlib import Path

LOCK = json.loads(Path(__file__).with_name("cppfront-lock.json").read_text(encoding="utf-8"))
WINDOWS = os.name == "nt"
EXE = "cppfront.exe" if WINDOWS else "cppfront"


def digest(data):
    return hashlib.sha256(data).hexdigest()


def checked_sources(origin, dest):
    origin = origin.resolve(strict=True)
    for name, wanted in LOCK["files"].items():
        src = origin / name
        if (src.resolve(strict=True) != src or not src.is_file()
                or src.stat().st_size > 2 * 1024 * 1024):
            raise ValueError("expected a regular upstream file: " + name)
        data = src.read_bytes().replace(b"\r\n", b"\n")
        if digest(data) != wanted:
            raise ValueError(f"{name} differs from cppfront {LOCK['commit']}")
        target = dest / name
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_bytes(data)


def archive_tree(package, archive):
    # Keep install paths, mtimes and host account names out of the archive.
    names = sorted(p.relative_to(package).as_posix() for p in package.rglob("*") if p.is_file())
    archive.parent.mkdir(parents=True, exist_ok=True)
    if archive.name.endswith(".zip"):
        with zipfile.ZipFile(archive, "x", compression=zipfile.ZIP_DEFLATED) as out:
            for name in names:
                info = zipfile.ZipInfo("cppfront/" + name)
                info.create_system = 3
                info.external_attr = (0o100755 if name.startswith("bin/") else 0o100644) << 16
                out.writestr(info, (package / name).read_bytes(), compress_type=zipfile.ZIP_DEFLATED)
    else:
        with archive.open("xb") as stream, gzip.GzipFile(
            filename="", mode="wb", fileobj=stream, mtime=0
        ) as zipped, tarfile.open(fileobj=zipped, mode="w|") as out:
            for name in names:
                src = package / name
                info = tarfile.TarInfo("cppfront/" + name)
                info.mode = 0o755 if name.startswith("bin/") else 0o644
                info.size = src.stat().st_size
                with src.open("rb") as content:
                    out.addfile(info, content)


def build(args):
    cxc = args.cxc.resolve(strict=True)
    dest = args.out.absolute()
    if not cxc.is_file() or not os.access(cxc, os.X_OK):
        raise ValueError("provide a host CXC executable with --cxc")
    if dest.exists() or dest.is_symlink():
        raise ValueError(f"choose an unused --out directory, {dest} already exists")
    if args.archive and (args.archive.exists() or args.archive.is_symlink()
                         or not args.archive.name.endswith((".tar.gz", ".zip"))
                         or args.archive.resolve().is_relative_to(dest.resolve())):
        raise ValueError("choose a new .tar.gz or .zip outside the output directory")
    dest.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=dest.parent, prefix="cx-cppfront-") as temp:
        tmp = Path(temp)
        src, package = tmp / "upstream", tmp / "package"
        checked_sources(args.source, src)
        (package / "bin").mkdir(parents=True)
        exe = package / "bin" / EXE
        flags = ["-std=c++23", "-Os", "-g0", "-DNDEBUG", "-s", "-frandom-seed=cppfront",
                 "-ffile-prefix-map=" + src.as_posix() + "=/cppfront"]
        if WINDOWS:
            flags += ["-static", "-Wa,-mbig-obj", "-Wl,--no-insert-timestamp", "-Wl,--stack,16777216"]
        else:
            flags += ["-static-libstdc++", "-static-libgcc"]
        environment = dict(os.environ, SOURCE_DATE_EPOCH="1793216652")
        for variable in ("CPATH", "C_INCLUDE_PATH", "CPLUS_INCLUDE_PATH", "GCC_EXEC_PREFIX",
                         "COMPILER_PATH", "LIBRARY_PATH"):
            environment.pop(variable, None)
        subprocess.run([cxc, *flags, "source/cppfront.cpp", "-o", "../package/bin/" + EXE],
                       cwd=src, check=True, env=environment)
        version = subprocess.check_output([exe, "-version"], cwd=tmp, text=True,
                                          encoding="utf-8").strip().splitlines()[0]
        if not version.startswith("cppfront compiler " + LOCK["version"] + " "):
            raise ValueError(f"unexpected frontend version: {version}")
        shutil.copytree(src / "include", package / "include")
        shutil.copyfile(src / "LICENSE", package / "LICENSE")
        # Smoke test exactly what the archive will use. Ignore all auxiliary
        # outputs from cppfront and never execute generated post-build scripts.
        (tmp / "answer.h2").write_text("answer: () -> int = 42;\n", encoding="utf-8")
        (tmp / "main.cpp2").write_text(
            '#include "answer.h2"\nmain: () -> int = answer() - 42;\n', encoding="utf-8")
        subprocess.run([exe, "-quiet", "answer.h2", "main.cpp2"], cwd=tmp, check=True)
        smoke = "smoke.exe" if WINDOWS else "smoke"
        subprocess.run([cxc, "-std=c++23", "-isystem", "package/include", "main.cpp", "-o", smoke],
                       cwd=tmp, check=True, env=environment)
        subprocess.run([tmp / smoke], cwd=tmp, check=True)
        files = {p.relative_to(package).as_posix(): digest(p.read_bytes())
                 for p in sorted(package.rglob("*")) if p.is_file()}
        data = {"format": "cx-cppfront-extension/1", "upstream": LOCK["repository"],
                "revision": LOCK["commit"], "license": LOCK["license"], "version": version,
                "host": "windows-x64-gnu" if WINDOWS else "linux-x64",
                "compilerSha256": digest(cxc.read_bytes()), "files": files}
        (package / "extension.json").write_bytes((json.dumps(data, indent=2) + "\n").encode())
        package.rename(dest)
    result = {"root": str(dest), "extension": data}
    if args.archive:
        archive_tree(dest, args.archive)
        result["archive"] = str(args.archive)
        result["sha256"] = digest(args.archive.read_bytes())
    print(json.dumps(result, indent=2))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source", required=True, type=Path,
                        help="offline cppfront checkout at " + LOCK["commit"])
    parser.add_argument("--cxc", required=True, type=Path, help="native CX compiler")
    parser.add_argument("--out", required=True, type=Path, help="new extension directory")
    parser.add_argument("--archive", type=Path, help="new .zip or .tar.gz for offline use")
    try:
        build(parser.parse_args())
    except (OSError, ValueError, subprocess.SubprocessError) as e:
        sys.exit("cppfront: " + str(e))


if __name__ == "__main__":
    main()
