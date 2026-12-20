# SPDX-License-Identifier: Apache-2.0
"""Select the tools used by CX from a prepared, pinned Windows development tree.

Only the packaging step calls this module. The SDK keeps its target headers,
developer import libraries, bootstrap inputs, Python and CMake runtime modules.
"""
import hashlib
import json
import os
from pathlib import Path
import shutil
import stat

# Keep the GCC aliases used by the relocatable drivers, CXC and CMake, plus
# subprocesses spawned by the SDK's Git, Clang and debugger support.
PROGRAMS = frozenset(name + ".exe" for name in """
cx cx-clang-worker gcc g++ cc c++ cpp gcc-ar gcc-nm gcc-ranlib gcov gcov-tool gcov-dump
x86_64-w64-mingw32-g++ x86_64-w64-mingw32-gcc x86_64-w64-mingw32-gcc-ar
x86_64-w64-mingw32-gcc-nm x86_64-w64-mingw32-gcc-ranlib
as ar addr2line c++filt dlltool dllwrap ld nm objcopy objdump ranlib readelf size strings strip
windres windmc gdb gdbserver gprof clang clang++ clang-cl clang-format clang-repl clang-scan-deps
clang-tidy clang-apply-replacements clangd clang-cpp clang-resource-headers
llvm-ar llvm-nm llvm-ranlib llvm-config llvm-objcopy llvm-readobj llvm-cov llvm-profdata
llvm-symbolizer llvm-strip ld.lld lld-link
ast-grep cmake ctest ninja pkg-config pkgconf python python3 python3.14
git git-upload-pack git-receive-pack curl bsdtar zstd xz bzip2 unzip
""".split())
OMIT_DIRS = ("share/man/", "share/info/", "share/doc/", "share/locale/", "share/gtk-doc/",
             "share/cmake/Help/", "share/opt-viewer/", "share/clang-doc/", "share/sqlite/",
             "share/emacs/", "share/zsh/", "share/bash-completion/", "share/vim/",
             "lib/sqlite3.55.0/", "lib/terminfo/")
OMIT_STATIC = frozenset(("libarchive.a", "libcrypto.a", "libssl.a", "libgnutls.a", "libisl.a",
                         "libunistring.a", "libuv.a", "libsqlite3.a", "libyaml.a"))


def selected(name):
    filename = name.rsplit("/", 1)[-1]
    lower = filename.lower()
    if lower.startswith(("copyright", "copying", "license", "licence", "notice")) or "/licenses/" in name:
        return True
    if name.startswith(OMIT_DIRS):
        return False
    if name.startswith("bin/") and name.count("/") == 1:
        if lower.endswith(".exe"):
            return lower in PROGRAMS
        # CX links the C++ Clang API through libclang-cpp. Its C interface is optional.
        if lower == "libclang.dll":
            return False
    if name.startswith("lib/") and name.count("/") == 1:
        if lower.startswith("liblld") and lower.endswith(".a"):
            return False
        if lower in OMIT_STATIC:
            return False
    if name.startswith("libexec/git-core/") and lower.endswith(".exe"):
        return lower in ("git.exe", "git-remote-http.exe", "git-remote-https.exe",
                         "git-http-fetch.exe", "git-sh-i18n--envsubst.exe", "git-upload-pack.exe")
    return True


def stage(source, destination, *, manifest_sha256=None):
    """Copy only selected files to a new directory. Never prune the producer's tree."""
    source = source.resolve(strict=True)
    destination = destination.resolve()
    if destination.exists() or destination.is_relative_to(source):
        raise ValueError("expected a new Windows SDK staging path outside the input tree")
    inventory = None
    if manifest_sha256 is not None:
        path = source / "toolchain.json"
        if path.is_symlink() or not path.is_file() or path.stat().st_size > 64 << 20:
            raise ValueError("missing Windows SDK manifest")
        data = path.read_bytes()
        if hashlib.sha256(data).hexdigest() != manifest_sha256:
            raise ValueError("unexpected Windows SDK digest")
        doc = json.loads(data)
        if (doc["platform"] != "windows-x64-gnu" or doc.get("profile", "full") != "full" or
                doc["format"] != "cx-sdk/1"):
            raise ValueError("expected a complete Windows SDK")
        inventory = doc["files"]
    destination.mkdir(parents=True)
    copied = set()
    # Never carry CX project files from a previous generation into the next build.
    def producer_file(name):
        if name in ("toolchain.json", "self-host.json", "README.md", "bin/cx.exe", "bin/cx-clang-worker.exe"):
            return False
        return not name.startswith(("lib/cxc/", "examples/", "support/", "schema/", "cx-index/", "third_party/"))

    def visit(directory):
        with os.scandir(directory) as entries:
            for item in entries:
                p = Path(item.path)
                name = p.relative_to(source).as_posix()
                data = item.stat(follow_symlinks=False)
                if stat.S_ISLNK(data.st_mode) or getattr(data, "st_file_attributes", 0) & stat.FILE_ATTRIBUTE_REPARSE_POINT:
                    raise ValueError("linked Windows SDK input " + name)
                if stat.S_ISDIR(data.st_mode):
                    if producer_file(name + "/"):
                        visit(p)
                    continue
                if not stat.S_ISREG(data.st_mode):
                    raise ValueError("invalid Windows SDK input " + name)
                if not producer_file(name) or not selected(name):
                    continue
                out = destination / name
                out.parent.mkdir(parents=True, exist_ok=True)
                shutil.copyfile(p, out)
                if inventory is not None:
                    entry = inventory.get(name)
                    with out.open("rb") as stream:
                        if (not entry or entry.get("size") != data.st_size or
                                hashlib.file_digest(stream, "sha256").hexdigest() != entry.get("sha256")):
                            raise ValueError("unverified Windows SDK input " + name)
                copied.add(name)

    visit(source)
    if inventory is not None:
        missing = {key for key in inventory if producer_file(key) and selected(key)} - copied
        if missing:
            raise ValueError("missing Windows SDK input " + min(missing))
    for required in ("windows-lock.json", "bin/x86_64-w64-mingw32-g++.exe", "bin/llvm-config.exe",
                     "bin/cmake.exe", "bin/clang++.exe", "bin/git.exe", "bin/clang-scan-deps.exe",
                     "msys/usr/bin/sh.exe", "lib/libstdc++.modules.json"):
        if required not in copied:
            raise ValueError("missing Windows SDK component " + required)
    return len(copied)
