#!/usr/bin/env python3
# SPDX-License-Identifier: Apache-2.0
"""Stage an explicit Linux x86-64 GPUI ABI from unpacked providers, offline.

Pass --x11-prefix the extracted usr directory from x11proto-dev, libx11-dev,
libx11-6, libxcb1, libxau6 and libxdmcp6. --include is repeatable for existing
CX dependency headers. Set CX_NATIVE_ABI_FILE to the path printed on success.
No package manager, display server, compiler search path or host loader is used.

Use the same libc and its paired ld-linux in the isolated test image. A libc
path in the descriptor selects a link input. It does not replace the image's
ELF interpreter or C runtime. The private runtime directory contains libm,
X11 and its transitive providers, which the Native linker binds via DT_RPATH.
"""
import argparse
import json
import os
from pathlib import Path
import re
import shutil
import struct
import subprocess


X11 = ("libX11.so.6", "libxcb.so.1", "libXau.so.6", "libXdmcp.so.6")
HEADERS = ("X.h", "Xlib.h", "Xatom.h", "Xresource.h", "Xutil.h", "keysym.h", "keysymdef.h")


def inside(prefix, relative):
    target = (prefix / relative).resolve(strict=True)
    if not target.is_relative_to(prefix) or not target.is_file():
        raise ValueError(f"provider outside its prefix or not a regular file: {target}")
    return target


def dependencies(file, name):
    with file.open("rb") as stream:
        header = stream.read(20)
    if (len(header) != 20 or header[:7] != bytes.fromhex("7f454c46020101")
            or struct.unpack_from("<HH", header, 16) != (3, 62)):
        raise ValueError(f"not an x86-64 Linux shared object: {file}")
    dynamic = subprocess.check_output(["readelf", "-dW", file], text=True,
                                      env=dict(os.environ, LC_ALL="C"))
    if re.findall(r"\(SONAME\).*?\[([^]]+)\]", dynamic) != [name]:
        raise ValueError(f"wrong SONAME for {name}: {file}")
    if re.search(r"\((?:RUNPATH|RPATH)\)", dynamic):
        raise ValueError(f"unexpected embedded library search path: {file}")
    return set(re.findall(r"\(NEEDED\).*?\[([^]]+)\]", dynamic))


def stage(directory, prefix, libc, libm, includes):
    prefix = prefix.resolve(strict=True)
    include = (prefix / "include").resolve(strict=True)
    for name in HEADERS:
        inside(prefix, f"include/X11/{name}")
    roots = [p.resolve(strict=True) for p in includes] + [include]
    if len(set(roots)) != len(roots) or any(not p.is_dir() for p in roots):
        raise ValueError("invalid or duplicate include directory")
    if any((p / "X11").exists() for p in roots[:-1]):
        raise ValueError("conflicting X11 header providers")
    libraries = {name: inside(prefix, f"lib/x86_64-linux-gnu/{name}") for name in X11}
    libraries["libm.so.6"] = libm.resolve(strict=True)
    libraries["libc.so.6"] = libc.resolve(strict=True)
    needed = {name: dependencies(path, name) for name, path in libraries.items()}
    pending = ["libX11.so.6", "libm.so.6", "libc.so.6"]
    seen = set()
    while pending:
        name = pending.pop()
        if name in seen or name == "ld-linux-x86-64.so.2":
            continue
        if name not in needed:
            raise ValueError(f"missing transitive provider: {name}")
        seen.add(name)
        pending.extend(needed[name])
    if seen != set(libraries):
        raise ValueError(f"unselected providers: {set(libraries) - seen}")
    directory = directory.resolve()
    directory.mkdir(parents=True, exist_ok=False)
    runtime = directory / "runtime"
    runtime.mkdir()
    for name, path in libraries.items():
        if name != "libc.so.6":
            shutil.copyfile(path, runtime / name)
    descriptor = {"schema": "cx.native-linux-abi.v1", "target": "linux-x64",
                  "includeDirectories": list(map(str, roots)), "runtimeDirectory": str(runtime),
                  "libraries": {"c": str(libraries["libc.so.6"]), "X11": str(runtime / X11[0]),
                                "m": str(runtime / "libm.so.6")}}
    output = directory / "abi.json"
    output.write_text(json.dumps(descriptor, indent=2) + "\n")
    return output


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for option in ("directory", "x11-prefix", "libc", "libm"):
        parser.add_argument("--" + option, required=True, type=Path)
    parser.add_argument("--include", action="append", default=[], type=Path)
    args = parser.parse_args()
    print(stage(args.directory, args.x11_prefix, args.libc, args.libm, args.include))


if __name__ == "__main__":
    main()
