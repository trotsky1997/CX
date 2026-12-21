#!/usr/bin/env python3
"""Build the relocatable CX Cpp2 frontend from the pinned fork.

The local --source build is offline. Only --fetch contacts GitHub.
Both paths stage only allowlisted, verified files. No upstream build script
or installed CX SDK is modified.
"""
import argparse
import gzip
import hashlib
import json
import os
import re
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


def fetch_sources(temp):
    """Fetch one locked object. Never check out a worktree or run repository files."""
    if (LOCK["repository"] != "https://github.com/trotsky1997/cppfront"
            or not re.fullmatch(r"[a-f0-9]{40}", LOCK["commit"])):
        raise ValueError("expected a pinned CX cppfront revision")
    environment = dict(os.environ, GIT_TERMINAL_PROMPT="0", GIT_ALLOW_PROTOCOL="https")
    for key in ("GIT_DIR", "GIT_WORK_TREE", "GIT_INDEX_FILE", "GIT_OBJECT_DIRECTORY",
                "GIT_ALTERNATE_OBJECT_DIRECTORIES", "GIT_COMMON_DIR"):
        environment.pop(key, None)

    def git(*args):
        return subprocess.check_output(
            ["git", "-c", "credential.helper=", "-c", "core.hooksPath=" + str(temp / "no-hooks"),
             *args], cwd=temp, env=environment,
            stdin=subprocess.DEVNULL)

    git("init", "--bare", "--template=", "-q", "objects")
    git("-C", "objects", "fetch", "-q", "--no-tags", "--no-recurse-submodules", "--depth=1",
        LOCK["repository"] + ".git", LOCK["commit"])
    revision = git("-C", "objects", "rev-parse", "--verify", "FETCH_HEAD^{commit}").decode().strip()
    if revision != LOCK["commit"]:
        raise ValueError("Git returned a different revision")
    origin = temp / "download"
    entries = git("-C", "objects", "ls-tree", "-rz", revision, "--", *LOCK["files"])
    for record in entries.split(b"\0"):
        if not record:
            continue
        metadata, filename = record.split(b"\t", 1)
        mode, kind, oid = metadata.split()
        name = filename.decode("utf-8")
        if name not in LOCK["files"] or mode not in (b"100644", b"100755") or kind != b"blob":
            raise ValueError("unexpected file in pinned source set")
        data = git("-C", "objects", "cat-file", "blob", oid.decode("ascii"))
        if len(data) > 2 * 1024 * 1024:
            raise ValueError("unexpected source size for " + name)
        target = origin / name
        target.parent.mkdir(parents=True, exist_ok=True)
        target.write_bytes(data)
    return origin


def build_with_cx(cx, cxc, src, exe, env):
    """Build the staged C++ frontend without a previously installed Cpp2 frontend."""
    recipe = Path(__file__).with_name("cppfront.cx.toml")
    (src / "cx.toml").write_bytes(recipe.read_bytes().replace(b"\r\n", b"\n"))
    env = {name: value for name, value in env.items() if not name.startswith("CX_")}
    env["CX_CXC"] = str(cxc)
    result = subprocess.run([cx, "build", "--offline", "--release", "-j1", "--json"],
                            cwd=src, env=env, stdout=subprocess.PIPE)
    if result.returncode:
        sys.stderr.buffer.write(result.stdout)
        result.check_returncode()
    data = json.loads(result.stdout)
    compiler = data.get("compiler", {})
    if (compiler.get("family") != "cxc"
            or compiler.get("driverSha256") != digest(cxc.read_bytes())):
        raise ValueError("CX must use the specified native CXC driver")
    products = data.get("outputs", {})
    if set(products) != {"cppfront"}:
        raise ValueError("expected exactly one CX cppfront application")
    output = Path(products["cppfront"])
    if not output.is_absolute():
        output = src / output
    if (output.name != EXE or output.is_symlink() or not output.is_file()
            or not output.resolve().is_relative_to(src.resolve())):
        raise ValueError("expected the CX application under the staging directory")
    shutil.copyfile(output, exe)
    exe.chmod(0o755)


def checked_sources(origin, dest):
    origin = origin.resolve(strict=True)
    for name, wanted in LOCK["files"].items():
        src = origin / name
        if (src.resolve(strict=True) != src or not src.is_file()
                or src.stat().st_size > 2 * 1024 * 1024):
            raise ValueError("expected a regular frontend file: " + name)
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


def select_cxc(args):
    if args.cxc:
        return args.cxc.resolve(strict=True)
    driver = "cxc.exe" if WINDOWS else "cxc"
    directory = args.cx.resolve(strict=True).parent
    for candidate in (directory.parent / "lib/cxc/bin" / driver, directory / driver):
        if candidate.is_file():
            return candidate.resolve(strict=True)
    raise ValueError("could not locate the CXC driver next to CX. Supply --cxc explicitly")


def build(args):
    cxc = select_cxc(args)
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
        src, package = tmp / "fork", tmp / "package"
        origin = fetch_sources(tmp) if args.fetch else args.source
        checked_sources(origin, src)
        (package / "bin").mkdir(parents=True)
        exe = package / "bin" / EXE
        flags = ["-std=c++29", "-Os", "-g0", "-DNDEBUG", "-s", "-frandom-seed=cppfront",
                 "-ffile-prefix-map=" + src.as_posix() + "=/cppfront"]
        if WINDOWS:
            flags += ["-static", "-Wa,-mbig-obj", "-Wl,--no-insert-timestamp", "-Wl,--stack,16777216"]
        else:
            flags += ["-static-libstdc++", "-static-libgcc"]
        environment = dict(os.environ, SOURCE_DATE_EPOCH="1793216652")
        for variable in ("CPATH", "C_INCLUDE_PATH", "CPLUS_INCLUDE_PATH", "GCC_EXEC_PREFIX",
                         "COMPILER_PATH", "LIBRARY_PATH"):
            environment.pop(variable, None)
        if args.cx:
            build_with_cx(args.cx.resolve(strict=True), cxc, src, exe, environment)
        else:
            subprocess.run([cxc, *flags, "source/cppfront.cpp", "-o", "../package/bin/" + EXE],
                           cwd=src, check=True, env=environment)
        version = subprocess.check_output([exe, "-version"], cwd=tmp, text=True,
                                          encoding="utf-8").strip().splitlines()[0]
        if not version.startswith("cppfront compiler " + LOCK["version"] + " "):
            raise ValueError(f"unexpected frontend version: {version}")
        language = subprocess.check_output([exe, "-cx-version"], cwd=tmp, text=True,
                                           encoding="utf-8").strip()
        if language != LOCK["language"]:
            raise ValueError(f"unexpected CX Cpp2 dialect: {language}")
        shutil.copytree(src / "include", package / "include")
        shutil.copyfile(src / "LICENSE", package / "LICENSE")
        # Smoke test exactly what the archive will use. Ignore all auxiliary
        # outputs from cppfront and never execute generated post-build scripts.
        (tmp / "answer.h2").write_text("answer: () -> int = 42;\n", encoding="utf-8")
        (tmp / "main.cpp2").write_text(
            '#include "answer.h2"\nmain: () -> int = answer() - 42;\n', encoding="utf-8")
        subprocess.run([exe, "-quiet", "-cx-map", "answer.h2", "main.cpp2"], cwd=tmp, check=True)
        for generated in ("answer.h", "main.cpp"):
            if not (tmp / (generated + ".cxmap")).read_bytes():
                raise ValueError("missing Cpp2 source map for " + generated)
        (tmp / "bad.cpp2").write_text(
            "main: () -> int = {\n    n: int;\n    n = n + 1;\n    return n;\n}\n", encoding="utf-8")
        denied = subprocess.run([exe, "-quiet", "-cx-map", "bad.cpp2"], cwd=tmp, capture_output=True)
        if denied.returncode <= 0 or b"[CX2007]" not in denied.stdout + denied.stderr:
            raise ValueError("CX Cpp2 accepted an uninitialized read")
        smoke = "smoke.exe" if WINDOWS else "smoke"
        subprocess.run([cxc, "-std=c++29", "--strict", "-isystem", "package/include", "main.cpp", "-o", smoke],
                       cwd=tmp, check=True, env=environment)
        subprocess.run([tmp / smoke], cwd=tmp, check=True)
        files = {p.relative_to(package).as_posix(): digest(p.read_bytes())
                 for p in sorted(package.rglob("*")) if p.is_file()}
        data = {"format": "cx-cppfront-extension/2", "repository": LOCK["repository"],
                "language": language, "upstream": LOCK["upstream"],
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
    source = parser.add_mutually_exclusive_group(required=True)
    source.add_argument("--source", type=Path, help="offline CX fork checkout at " + LOCK["commit"])
    source.add_argument("--fetch", action="store_true",
                        help="use Git to fetch the exact locked revision from the CX fork")
    parser.add_argument("--cx", type=Path, help="build with CX's native source-set driver")
    parser.add_argument("--cxc", type=Path, help="host CXC driver (defaults to the CX SDK's driver)")
    parser.add_argument("--out", required=True, type=Path, help="new extension directory")
    parser.add_argument("--archive", type=Path, help="new .zip or .tar.gz for offline use")
    args = parser.parse_args()
    if not args.cx and not args.cxc:
        parser.error("provide --cx or --cxc")
    try:
        build(args)
    except (OSError, ValueError, subprocess.SubprocessError) as e:
        sys.exit("cppfront: " + str(e))


if __name__ == "__main__":
    main()
