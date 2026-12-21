"""Validate CXC's builtin Cpp2 frontend without executing input programs."""
import hashlib
import json
import os
from pathlib import Path, PurePosixPath
import re

MANIFEST = "share/cxc/cpp2.json"
INCLUDE = "include/cxc/cpp2"
LICENSE = "share/cxc/licenses/cppfront-LICENSE"
HEADERS = ("cpp2util.h", "cpp2regex.h", "cpp2taylor.h", "cpp2ad_stack.h",
           "cpp2regex.h2", "cpp2taylor.h2")


def sha(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def required(host):
    return {MANIFEST, LICENSE, "libexec/cxc/cppfront" + (".exe" if host == "windows" else ""),
            *(INCLUDE + "/" + name for name in HEADERS)}


def local(root, name):
    part = PurePosixPath(name)
    if (not name or len(name) > 4096 or part.is_absolute() or part.as_posix() != name or
            ".." in part.parts or "." == name or any(c in name for c in "\\:\0\r\n")):
        raise ValueError("invalid CXC Cpp2 path " + repr(name))
    path = root / name
    if path.is_symlink() or not path.is_file() or path.resolve(strict=True) != path:
        raise ValueError("missing or indirect CXC Cpp2 input " + name)
    return path


def inspect(root, host, sdk):
    root = Path(root).resolve(strict=True)
    file = local(root, MANIFEST)
    if file.stat().st_size > 1048576:
        raise ValueError("oversized CXC Cpp2 inventory")
    data = json.loads(file.read_bytes())
    executable = "libexec/cxc/cppfront" + (".exe" if host == "windows" else "")
    if (not isinstance(data, dict) or host not in ("linux", "windows") or
            sdk.get("host") != host or data.get("schema") != "cxc.cpp2.v1" or
            data.get("version") != sdk.get("version") or data.get("language") != "cx.cpp2/1" or
            not isinstance(data.get("revision"), str) or not re.fullmatch("[a-f0-9]{40}", data["revision"]) or
            data.get("executable") != executable or data.get("include") != INCLUDE or
            not isinstance(data.get("files"), dict) or not 8 <= len(data["files"]) <= 256 or
            not required(host).difference({MANIFEST}) <= data["files"].keys()):
        raise ValueError("incompatible CXC Cpp2 inventory")
    digest = sha(file)
    if sdk.get("files", {}).get(MANIFEST) != digest:
        raise ValueError("CXC Cpp2 inventory differs from the CXC SDK")
    for name, expected in data["files"].items():
        if (not isinstance(name, str) or not isinstance(expected, str) or
                not re.fullmatch("[a-f0-9]{64}", expected) or
                sdk["files"].get(name) != expected or sha(local(root, name)) != expected):
            raise ValueError("CXC Cpp2 input has changed: " + str(name))
    if host == "linux" and not os.access(root / executable, os.X_OK):
        raise ValueError("CXC Cpp2 frontend is not executable")
    return dict(cxcCpp2ManifestSha256=digest, cxcCpp2Sha256=data["files"][executable],
                cxcCpp2Language=data["language"], cxcCpp2Revision=data["revision"])
